#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "Project.h"
#include "Session.h"
#include "modular/Supernode.h"
#include "modular/Workspace.h"

#include "MidiTestFiles.h"
#include "SoundFontTestFiles.h"

// The DAW's project file: save, open, linked soundfonts and unsaved changes,
// driven through the session's command text. Every soundfont and MIDI file is
// built here; the repository ships none.

using namespace modular;
using daw::Session;
using sf2test::set;
namespace gen = sf2test::gen;

namespace {

struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-file-" + std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count()));
  Folder() {
    if (!std::filesystem::create_directory(path))
      throw std::runtime_error("could not reserve test directory");
  }
  ~Folder() {
    std::error_code error;
    std::filesystem::remove_all(path, error);
  }
  // Writes the bytes, making folders on the way, and returns the file's path
  // quoted for a command.
  std::string write(const std::string& name,
                    const std::vector<std::uint8_t>& bytes) const {
    std::filesystem::create_directories((path / name).parent_path());
    std::ofstream out(path / name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    return quoted(name);
  }
  std::string quoted(const std::string& name) const {
    return '"' + (path / name).string() + '"';
  }
  std::string text(const std::string& name) const {
    std::ifstream in(path / name, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
  }
};

std::vector<std::int16_t> sine(double cyclesPerPoint, std::size_t points) {
  std::vector<std::int16_t> result(points);
  for (std::size_t i = 0; i < points; ++i)
    result[i] = static_cast<std::int16_t>(
        std::lround(12000 * std::sin(2 * 3.14159265358979 * cyclesPerPoint * i)));
  return result;
}

// A looping sine under a short release, on presets 0:0 and 0:33. `cycles`
// sets its pitch, so two fonts can sound apart.
sf2test::Bytes toneFont(double cycles = 0.01) {
  sf2test::File file;
  sf2test::Sample tone{"tone", sine(cycles, 4410), 44100, 57};
  tone.loop = sf2test::Loop{100, 4100};
  file.samples = {tone};
  file.instruments.push_back(
      {"tone", {sf2test::Zone{{set(gen::kReleaseVolEnv, -1200), set(gen::kSampleModes, 1),
                               set(gen::kSampleId, 0)}}}});
  file.presets.push_back({"piano", 0, 0, {{{set(gen::kInstrument, 0)}}}});
  file.presets.push_back({"bass", 33, 0, {{{set(gen::kInstrument, 0)}}}});
  return sf2test::build(file);
}

// 480 ticks to a beat: one note per beat for `beats` beats.
sf2test::Bytes notes(int beats, int key = 60) {
  std::vector<miditest::Event> events;
  for (int beat = 0; beat < beats; ++beat) {
    events.push_back(miditest::noteOn(480 * beat, key, 100));
    events.push_back(miditest::noteOff(480 * beat + 240, key));
  }
  return miditest::midiFile(events, 480 * beats);
}

bool failed(const std::string& reply) { return reply.rfind("error:", 0) == 0; }

std::string run(Session& session, const std::string& command) {
  const auto reply = session.run(command);
  REQUIRE_MESSAGE(!failed(reply), command << " -> " << reply);
  return reply;
}

// Bounces to `name` in the folder and returns the WAV's bytes.
std::string bounce(Session& session, const Folder& folder, const std::string& name) {
  run(session, "bounce " + folder.quoted(name));
  return folder.text(name);
}

std::size_t count(const std::string& text, const std::string& part) {
  std::size_t found = 0;
  for (auto at = text.find(part); at != std::string::npos; at = text.find(part, at + 1))
    ++found;
  return found;
}

// Every annotation at every depth, removed.
void stripAnnotations(Workspace& workspace, const Graph& graph, const GraphPath& path) {
  for (const auto id : graph.nodeIds()) {
    for (const auto& entry : workspace.annotations(path, id))
      workspace.removeAnnotation(path, id, entry.port, entry.key);
    if (const auto* supernode = dynamic_cast<const Supernode*>(&graph.node(id))) {
      auto inner = path;
      inner.push_back(id);
      stripAnnotations(workspace, supernode->inner(), inner);
    }
  }
}

std::size_t annotationCount(const Workspace& workspace, const Graph& graph,
                            const GraphPath& path) {
  std::size_t found = 0;
  for (const auto id : graph.nodeIds()) {
    found += workspace.annotations(path, id).size();
    if (const auto* supernode = dynamic_cast<const Supernode*>(&graph.node(id))) {
      auto inner = path;
      inner.push_back(id);
      found += annotationCount(workspace, supernode->inner(), inner);
    }
  }
  return found;
}

// Three tracks on fonts kept in a "sounds" folder beside the project, and
// clips on two of them.
struct Song {
  Folder folder;
  Session session;
  std::string tone = folder.write("sounds/tone.sf2", toneFont());
  std::string riff = folder.write("riff.mid", notes(16));
  std::string hook = folder.write("hook.mid", notes(6, 67));
  Song() {
    run(session, "tempo 128");
    run(session, "track add Bass " + tone + " 33");
    run(session, "track add Keys " + tone);
    run(session, "track add Pad " + tone);
    run(session, "clip import Bass " + riff);
    run(session, "clip import Bass " + riff + " 9");
    run(session, "clip import Keys " + hook + " 5:3 chorus");
  }
};

} // namespace

// --- save and reopen -------------------------------------------------------

TEST_CASE("a song saved and reopened prints the same views and bounces the same bytes") {
  Song song;
  const auto tracks = run(song.session, "tracks");
  const auto arrangement = run(song.session, "arrangement");
  const auto before = bounce(song.session, song.folder, "before.wav");

  CHECK(run(song.session, "save " + song.folder.quoted("song.modular")) ==
        "saved " + (song.folder.path / "song.modular").string() + '\n');

  Session reopened;
  CHECK(run(reopened, "open " + song.folder.quoted("song.modular")) ==
        "opened " + (song.folder.path / "song.modular").string() + '\n');
  CHECK(run(reopened, "tracks") == tracks);
  CHECK(run(reopened, "arrangement") == arrangement);
  CHECK(run(reopened, "tempo") == "tempo 128\n");
  const auto after = bounce(reopened, song.folder, "after.wav");
  CHECK(after.size() > 44);
  CHECK(after == before);
}

TEST_CASE("stripping every annotation leaves the bounce identical byte for byte") {
  Song song;
  run(song.session, "save " + song.folder.quoted("song.modular"));
  Session annotated, stripped;
  run(annotated, "open " + song.folder.quoted("song.modular"));
  run(stripped, "open " + song.folder.quoted("song.modular"));
  auto& workspace = stripped.workspace();
  REQUIRE(annotationCount(workspace, workspace.graph(), {}) > 0);
  stripAnnotations(workspace, workspace.graph(), {});
  REQUIRE(annotationCount(workspace, workspace.graph(), {}) == 0);
  // No track declares its role, so each shows as a generic line.
  const auto listed = run(stripped, "tracks");
  CHECK(listed.rfind("no tracks\nother: node ", 0) == 0);
  CHECK(count(listed, ", a supernode\n") == count(listed, "\n") - 1);

  const auto with = bounce(annotated, song.folder, "with.wav");
  const auto without = bounce(stripped, song.folder, "without.wav");
  CHECK(with.size() > 44);
  CHECK(without == with);
}

TEST_CASE("the saved file names each soundfont by a relative path and holds no bytes "
          "of it") {
  Song song;
  run(song.session, "save " + song.folder.quoted("song.modular"));
  const auto saved = song.folder.text("song.modular");
  CHECK(saved.rfind("MODULAR_GRAPH 3\n", 0) == 0);
  // Three tracks on one file name it three times.
  CHECK(count(saved, "sounds/tone.sf2") == 3);
  // Each node has control inputs: the link codec's second version.
  CHECK(count(saved, "modular.soundfont-link/2") == 3);
  CHECK(count(saved, "modular.soundfont-link/1") == 0);
  CHECK(count(saved, "modular.soundfont/") == 0);
  // No absolute path: neither the folder's own spelling nor its generic one.
  CHECK(saved.find(song.folder.path.string()) == std::string::npos);
  CHECK(saved.find(song.folder.path.generic_string()) == std::string::npos);
  // No soundfont bytes: the font's header, "RIFF", its size and "sfbk", is in
  // it neither as it is nor as hexadecimal content.
  const auto header = song.folder.text("sounds/tone.sf2").substr(0, 12);
  std::string hex;
  for (const unsigned char c : header) {
    constexpr char kDigits[] = "0123456789abcdef";
    hex += kDigits[c >> 4];
    hex += kDigits[c & 15];
  }
  CHECK(saved.find(header) == std::string::npos);
  CHECK(saved.find(hex) == std::string::npos);
  CHECK(saved.find("sfbk") == std::string::npos);
}

TEST_CASE("save alone writes to the file the project was opened from or last saved to") {
  Song song;
  CHECK(song.session.run("save") ==
        "error: save: the project has no file yet: save <file>\n");
  run(song.session, "save " + song.folder.quoted("first.modular"));
  run(song.session, "tempo 90");
  CHECK(run(song.session, "save") ==
        "saved " + (song.folder.path / "first.modular").string() + '\n');
  Session reopened;
  run(reopened, "open " + song.folder.quoted("first.modular"));
  CHECK(run(reopened, "tempo") == "tempo 90\n");
  run(reopened, "tempo 100");
  run(reopened, "save");
  Session again;
  run(again, "open " + song.folder.quoted("first.modular"));
  CHECK(run(again, "tempo") == "tempo 100\n");
  CHECK(song.session.run("save too many words") == "error: usage: save [file]\n");
}

TEST_CASE("a failed open prints one error line and keeps the project") {
  Song song;
  run(song.session, "save " + song.folder.quoted("song.modular"));
  run(song.session, "tempo 90"); // unsaved, so open answers with a notice first
  const auto arrangement = run(song.session, "arrangement");
  song.folder.write("broken.modular", {'M', 'O', 'D', 'U', 'L', 'A', 'R', '_', 'G', 'R',
                                       'A', 'P', 'H', ' ', '9', '9', '\n'});
  for (const std::string file : {"broken.modular", "missing.modular"}) {
    CAPTURE(file);
    song.session.run("open " + song.folder.quoted(file)); // the notice, or nothing
    const auto reply = song.session.run("open " + song.folder.quoted(file));
    CHECK(failed(reply));
    CHECK(count(reply, "\n") == 1);
    CHECK(run(song.session, "arrangement") == arrangement);
  }
  // The project still saves to its own file.
  CHECK(run(song.session, "save") ==
        "saved " + (song.folder.path / "song.modular").string() + '\n');
}

// --- unsaved changes --------------------------------------------------------

TEST_CASE("new, open and quit with unsaved changes answer once with a notice and act "
          "when repeated") {
  Song song;
  run(song.session, "save " + song.folder.quoted("song.modular"));
  const auto arrangement = run(song.session, "arrangement");

  // Saved: each acts at once.
  CHECK(run(song.session, "open " + song.folder.quoted("song.modular")) ==
        "opened " + (song.folder.path / "song.modular").string() + '\n');
  CHECK_FALSE(song.session.quitting());

  run(song.session, "tempo 90");
  CHECK(run(song.session, "new") ==
        "notice: unsaved changes; repeat new to discard them\n");
  CHECK(run(song.session, "tempo") == "tempo 90\n");
  // Another command between the two disarms the notice.
  CHECK(run(song.session, "new") ==
        "notice: unsaved changes; repeat new to discard them\n");
  // So does a line that fails before it is understood; a blank line does not.
  CHECK(failed(song.session.run("tempo \"90")));
  CHECK(run(song.session, "new").rfind("notice:", 0) == 0);
  CHECK(run(song.session, "") == "");
  CHECK(run(song.session, "new") == "new project\n");
  CHECK(run(song.session, "tracks") == "no tracks\n");

  // A new project is unchanged until edited.
  CHECK(run(song.session, "open " + song.folder.quoted("song.modular")).rfind("opened", 0)
        == 0);
  CHECK(run(song.session, "arrangement") == arrangement);
  run(song.session, "track add Lead " + song.tone);
  CHECK(run(song.session, "tracks").find("Lead") != std::string::npos);
  CHECK(run(song.session, "open " + song.folder.quoted("song.modular")) ==
        "notice: unsaved changes; repeat open to discard them\n");
  run(song.session, "open " + song.folder.quoted("song.modular"));
  CHECK(run(song.session, "arrangement") == arrangement);

  // Views, failed commands and a tempo set to what it is change nothing.
  run(song.session, "tracks");
  CHECK(failed(song.session.run("track add")));
  run(song.session, "tempo 128");
  CHECK(run(song.session, "quit") == "");
  CHECK(song.session.quitting());

  Session edited;
  run(edited, "tempo 77");
  CHECK(run(edited, "quit") ==
        "notice: unsaved changes; repeat quit to quit without saving\n");
  CHECK_FALSE(edited.quitting());
  CHECK(run(edited, "quit") == "");
  CHECK(edited.quitting());
}

TEST_CASE("an annotation alone counts as an unsaved change") {
  Session session;
  run(session, "tempo 120");
  CHECK(run(session, "new") == "new project\n");
  session.workspace().setAnnotation(session.workspace().graph().nodeIds().front(),
                                    "test.note", "changed");
  CHECK(run(session, "new").rfind("notice:", 0) == 0);
}

// --- linked files ----------------------------------------------------------

TEST_CASE("a project whose soundfont file is missing opens, warns by track, plays the "
          "others and keeps the link") {
  Folder folder;
  const auto lost = folder.write("sounds/lost.sf2", toneFont(0.013));
  const auto kept = folder.write("sounds/kept.sf2", toneFont());
  const auto riff = folder.write("riff.mid", notes(8));
  {
    Session session;
    run(session, "track add Lead " + lost);
    run(session, "track add Bass " + kept);
    run(session, "clip import Lead " + riff);
    run(session, "clip import Bass " + riff);
    run(session, "save " + folder.quoted("song.modular"));
  }
  // The same song with only the track whose file is kept.
  Session only;
  run(only, "track add Bass " + kept);
  run(only, "clip import Bass " + riff);
  const auto bassAlone = bounce(only, folder, "alone.wav");
  REQUIRE(bassAlone.size() > 44);

  std::filesystem::remove(folder.path / "sounds/lost.sf2");
  Session session;
  const auto opened = run(session, "open " + folder.quoted("song.modular"));
  CHECK(opened.rfind("opened ", 0) == 0);
  CHECK(count(opened, "warning: ") == 1);
  CHECK(opened.find("warning: Lead: soundfont: cannot find ") != std::string::npos);
  CHECK(opened.find("sounds/lost.sf2\n") != std::string::npos);
  CHECK(run(session, "tracks").find(" Lead: soundfont lost.sf2") != std::string::npos);
  // The lost track is silent and the other sounds as it does alone.
  CHECK(bounce(session, folder, "missing.wav") == bassAlone);

  // Saving keeps the link, and with the file back the track sounds again.
  run(session, "save " + folder.quoted("again.modular"));
  CHECK(count(folder.text("again.modular"), "sounds/lost.sf2") == 1);
  folder.write("sounds/lost.sf2", toneFont(0.013));
  Session restored;
  CHECK(count(run(restored, "open " + folder.quoted("again.modular")), "warning:") == 0);
  CHECK(bounce(restored, folder, "restored.wav") != bassAlone);
}

#ifdef _WIN32
TEST_CASE("saving where a soundfont has no relative path from the project file is "
          "refused, naming the file") {
  Folder folder;
  const auto bytes = toneFont();
  Session session;
  // A file on a network share has no relative path from a temporary folder.
  const std::filesystem::path elsewhere = "//elsewhere/share/tone.sf2";
  daw::makeTrack(session.workspace(), "Far",
                 daw::soundFontInstrument(elsewhere, bytes, 0, 0));
  const auto reply = session.run("save " + folder.quoted("song.modular"));
  CHECK(failed(reply));
  CHECK(count(reply, "\n") == 1);
  CHECK(reply.find("tone.sf2") != std::string::npos);
  CHECK_FALSE(std::filesystem::exists(folder.path / "song.modular"));
  // Nothing was saved, so the project has no file to save to.
  CHECK(session.run("save") == "error: save: the project has no file yet: save <file>\n");
}
#endif
