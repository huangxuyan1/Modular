#include "Session.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "Edits.h"
#include "LoopCommand.h"
#include "Project.h"
#include "ProjectFile.h"
#include "Rules.h"
#include "Transport.h"
#include "Views.h"
#include "modular/nodes/MidiFile.h"
#include "modular/nodes/TimelineNodes.h"
#include "modular/nodes/WavFile.h"

namespace modular::daw {
namespace {

using Words = std::vector<std::string>;
using nodes::TimerNode;

// The tempo a user may set. The timer takes any positive tempo; the DAW keeps
// to what a song can use, so a bounce's length always counts.
constexpr double kSlowestTempo = 1.0;
constexpr double kFastestTempo = 1000.0;

// Words separated by spaces and tabs; double quotes keep spaces in a word and
// are dropped. Nothing is escaped, so a Windows path reads as typed.
Words split(const std::string& line) {
  Words words;
  std::string word;
  bool inWord = false, quoted = false;
  for (const char c : line) {
    if (c == '"') {
      quoted = !quoted;
      inWord = true;
    } else if (!quoted && (c == ' ' || c == '\t' || c == '\r' || c == '\n')) {
      if (inWord) words.push_back(word);
      word.clear();
      inWord = false;
    } else {
      word += c;
      inWord = true;
    }
  }
  if (quoted) throw std::invalid_argument("command: a quote is not closed");
  if (inWord) words.push_back(word);
  return words;
}

std::filesystem::path pathOf(const std::string& word) {
  return std::filesystem::u8path(word);
}

std::vector<std::uint8_t> readFile(const std::string& word) {
  std::ifstream in(pathOf(word), std::ios::binary);
  if (!in || std::filesystem::is_directory(pathOf(word)))
    throw std::invalid_argument("file: cannot read " + word);
  std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
  if (in.bad()) throw std::invalid_argument("file: cannot read " + word);
  return bytes;
}

// How each command is used, said when it is not.
constexpr char kTrackAddUsage[] = "track add <name> <soundfont file> [preset]";
constexpr char kClipImportUsage[] = "clip import <track> <MIDI file> [position] [name]";
constexpr char kTrackRenameUsage[] = "track rename <track> <name>";
constexpr char kTrackMoveUsage[] = "track move <track> <place>";
constexpr char kTrackRemoveUsage[] = "track remove <track>";
constexpr char kTrackSoundUsage[] = "track sound <track> <soundfont file> [preset]";
constexpr char kClipMoveUsage[] = "clip move <track> <clip> <position>";
constexpr char kClipRemoveUsage[] = "clip remove <track> <clip>";
constexpr char kTrackUsage[] = "track add|rename|move|remove|sound ...";
constexpr char kClipUsage[] = "clip import|move|remove ...";

// What `help` prints: every command's usage and what it does, one line each.
struct HelpLine {
  const char* usage;
  const char* does;
};
constexpr HelpLine kHelp[] = {
    {"new", "replaces the project with a new one"},
    {"open <file>", "replaces the project with the one saved in the file"},
    {"save [file]", "writes the project to the file, or to its own"},
    {"quit", "ends the program"},
    {"play", "plays from the playhead and gives the prompt back"},
    {"stop", "stops playing; the playhead stays where it stopped"},
    {"seek <position>", "moves the playhead, stopped or playing"},
    {"status", "prints the playhead, the tempo, and playing or stopped"},
    {"tempo [beats per minute]", "prints the tempo, or sets it"},
    {kLoopUsage, "prints the loop, or sets its range and switches it on or off"},
    {kTrackAddUsage, "adds a track playing the soundfont"},
    {kTrackRenameUsage, "renames the track"},
    {kTrackMoveUsage, "puts the track at that place in the list"},
    {kTrackRemoveUsage, "removes the track and its clips"},
    {kTrackSoundUsage, "points the track at another soundfont or preset"},
    {kClipImportUsage, "puts the MIDI file's notes on the track"},
    {kClipMoveUsage, "starts the clip at the position"},
    {kClipRemoveUsage, "removes the clip"},
    {"tracks", "lists the tracks"},
    {"arrangement", "lists the tempo, the tracks and their clips"},
    {"problems", "lists every violation and node warning"},
    {"view", "prints every view's data in one stable form"},
    {"bounce <WAV file>", "writes the song to a WAV file"},
    {"undo", "takes back the last command that changed the project"},
    {"redo", "makes the last command undone again"},
    {"help", "lists the commands"},
};

// "33" is program 33 of bank 0; "5:9" is bank 5, program 9.
std::pair<std::uint16_t, std::uint16_t> parsePreset(const std::string& text) {
  const auto colon = text.find(':');
  const auto bank = colon == std::string::npos
                        ? std::optional<std::uint16_t>(0)
                        : wholeNumber<std::uint16_t>(text.substr(0, colon));
  const auto programText = colon == std::string::npos ? text : text.substr(colon + 1);
  const auto program = wholeNumber<std::uint16_t>(programText);
  if (!bank || !program)
    throw std::invalid_argument("preset: must be a program, or bank:program: " + text);
  return {*bank, *program};
}

double parseTempo(const std::string& text) {
  double tempo = 0;
  const auto end = text.data() + text.size();
  const bool number = !text.empty() && text[0] >= '0' && text[0] <= '9' &&
                      std::from_chars(text.data(), end, tempo).ptr == end;
  if (!number || !(tempo >= kSlowestTempo && tempo <= kFastestTempo))
    throw std::invalid_argument("tempo: must be from " + formatNumber(kSlowestTempo) +
                                " to " + formatNumber(kFastestTempo) +
                                " beats per minute: " + text);
  return tempo;
}

TransportPlace transport(const Workspace& project, const std::string& command) {
  const auto place = transportOf(project);
  if (!place)
    throw std::invalid_argument(command + ": the project needs exactly one transport");
  return *place;
}

TimerNode& timer(Workspace& project, const std::string& command = "tempo") {
  return timerAt(project, transport(project, command));
}

// How a lookup by name or number words its refusals: "track: no track 4",
// "clip: 2 clips on Bass are named riff: 1, 2".
struct Naming {
  std::string context;   // "track: "
  std::string shared;    // "tracks are named "
  std::string none;      // "no track "
  std::string noneNamed; // "no track named "
};

// Whether the word is in the id form, # and digits: "#12".
bool isIdForm(const std::string& word) {
  return word.size() > 1 && word[0] == '#' &&
         word.find_first_not_of("0123456789", 1) == std::string::npos;
}

// A name a user gives: one in the id form is refused, so an id always means an
// id. `what` is "track" or "clip".
const std::string& checkedName(const std::string& name, const char* what) {
  if (isIdForm(name))
    throw std::invalid_argument(std::string(what) + ": " + name +
                                " is an id, not a name");
  return name;
}

// The one of `ids` that `word` names: by its id written "#12", by its name,
// or else by its number, counted from 1. Only a word of the id form is read
// as an id. A name that more than one has is refused with their numbers.
NodeId pick(const std::vector<NodeId>& ids, const std::vector<std::string>& names,
            const std::string& word, const Naming& naming) {
  if (isIdForm(word)) {
    const auto id = wholeNumber<NodeId>(word.substr(1));
    if (id && std::find(ids.begin(), ids.end(), *id) != ids.end())
      return *id;
    throw std::invalid_argument(naming.context + naming.none + word);
  }
  std::string numbers;
  std::size_t count = 0, found = 0;
  for (std::size_t i = 0; i < names.size(); ++i)
    if (names[i] == word) {
      numbers += (count++ == 0 ? "" : ", ") + std::to_string(i + 1);
      found = i;
    }
  if (count == 1) return ids[found];
  if (count > 1)
    throw std::invalid_argument(naming.context + std::to_string(count) + ' ' +
                                naming.shared + word + ": " + numbers);
  if (const auto number = wholeNumber<std::size_t>(word)) {
    if (*number >= 1 && *number <= ids.size()) return ids[*number - 1];
    throw std::invalid_argument(naming.context + naming.none + word);
  }
  throw std::invalid_argument(naming.context + naming.noneNamed + word);
}

// A track by its id, its name, or the number the views print.
NodeId findTrack(const Workspace& project, const std::string& word) {
  const auto all = tracks(project);
  std::vector<std::string> names;
  for (const auto track : all) names.push_back(nameOf(project, {}, track));
  return pick(all, names, word,
              {"track: ", "tracks are named ", "no track ", "no track named "});
}

// A clip of the track by its id, its name, or the number the arrangement prints.
NodeId findClip(const Workspace& project, NodeId track, const std::string& word) {
  const auto all = clipsOf(project, track);
  std::vector<std::string> names;
  for (const auto clip : all) names.push_back(nameOf(project, {track}, clip));
  const auto trackName = nameOf(project, {}, track);
  return pick(all, names, word,
              {"clip: ", "clips on " + trackName + " are named ",
               trackName + " has no clip ", trackName + " has no clip named "});
}

void expect(const Words& words, std::size_t least, std::size_t most, const char* usage) {
  if (words.size() < least || words.size() > most)
    throw std::invalid_argument(std::string("usage: ") + usage);
}

std::string trackAdd(Workspace& project, const Words& words) {
  expect(words, 4, 5, kTrackAddUsage);
  const auto& name = checkedName(words[2], "track");
  const auto preset = words.size() == 5 ? parsePreset(words[4])
                                        : std::pair<std::uint16_t, std::uint16_t>{0, 0};
  const auto bytes = readFile(words[3]);
  const auto file = std::filesystem::absolute(pathOf(words[3])).lexically_normal();
  makeTrack(project, name, soundFontInstrument(file, bytes, preset.first, preset.second));
  return "added track " + name + '\n';
}

std::string clipImport(Workspace& project, const Words& words) {
  expect(words, 4, 6, kClipImportUsage);
  const auto track = findTrack(project, words[2]);
  const double start = words.size() >= 5 ? parsePosition(words[4]) : 0.0;
  const auto file = nodes::MidiFile::parse(readFile(words[3]));
  std::string name;
  if (words.size() == 6) {
    name = words[5];
  } else {
    const auto stem = pathOf(words[3]).stem().u8string();
    name.assign(stem.begin(), stem.end());
  }
  checkedName(name, "clip");
  importClip(project, track, start, file, name);
  return "imported " + name + " onto " + nameOf(project, {}, track) + " at " +
         formatPosition(start) + '\n';
}

std::string trackRename(Workspace& project, const Words& words) {
  expect(words, 4, 4, kTrackRenameUsage);
  const auto track = findTrack(project, words[2]);
  checkedName(words[3], "track");
  const auto old = nameOf(project, {}, track);
  project.setAnnotation(track, kNameKey, words[3]);
  return "renamed track " + old + " to " + words[3] + '\n';
}

std::string trackMove(Workspace& project, const Words& words) {
  expect(words, 4, 4, kTrackMoveUsage);
  const auto track = findTrack(project, words[2]);
  const auto count = tracks(project).size();
  const auto place = wholeNumber<std::size_t>(words[3]);
  if (!place || *place < 1 || *place > count)
    throw std::invalid_argument("track: a place must be from 1 to " +
                                std::to_string(count) + ": " + words[3]);
  moveTrack(project, track, *place);
  return "moved track " + nameOf(project, {}, track) + " to " + words[3] + '\n';
}

std::string trackRemove(Workspace& project, const Words& words) {
  expect(words, 3, 3, kTrackRemoveUsage);
  const auto track = findTrack(project, words[2]);
  const auto name = nameOf(project, {}, track);
  removeTrack(project, track);
  return "removed track " + name + '\n';
}

std::string trackSound(Workspace& project, const Words& words) {
  expect(words, 4, 5, kTrackSoundUsage);
  const auto track = findTrack(project, words[2]);
  const auto* font = soundFontOf(project, track);
  if (!font) throw std::invalid_argument("track: its instrument holds no soundfont node");
  // With no preset given, the track keeps the one it plays, or wanted.
  const auto preset = words.size() == 5
                          ? parsePreset(words[4])
                          : std::pair<std::uint16_t, std::uint16_t>{font->bank(),
                                                                    font->program()};
  const auto bytes = readFile(words[3]);
  const auto file = std::filesystem::absolute(pathOf(words[3])).lexically_normal();
  setTrackSound(project, track, file, bytes, preset.first, preset.second);
  const auto fileName = file.filename().u8string();
  return nameOf(project, {}, track) + " plays soundfont " +
         std::string(fileName.begin(), fileName.end()) + ", preset " +
         std::to_string(preset.first) + ':' + std::to_string(preset.second) + '\n';
}

std::string clipMove(Workspace& project, const Words& words) {
  expect(words, 5, 5, kClipMoveUsage);
  const auto track = findTrack(project, words[2]);
  const auto clip = findClip(project, track, words[3]);
  const auto start = parsePosition(words[4]);
  moveClip(project, track, clip, start);
  return "moved clip " + nameOf(project, {track}, clip) + " on " +
         nameOf(project, {}, track) + " to " + formatPosition(start) + '\n';
}

std::string clipRemove(Workspace& project, const Words& words) {
  expect(words, 4, 4, kClipRemoveUsage);
  const auto track = findTrack(project, words[2]);
  const auto clip = findClip(project, track, words[3]);
  const auto name = nameOf(project, {track}, clip);
  removeClip(project, track, clip);
  return "removed clip " + name + " from " + nameOf(project, {}, track) + '\n';
}

std::string help(const Words& words) {
  expect(words, 1, 1, "help");
  std::size_t width = 0;
  for (const auto& line : kHelp) width = std::max(width, std::string(line.usage).size());
  std::string text;
  for (const auto& line : kHelp) {
    const std::string usage = line.usage;
    text += usage + std::string(width + 2 - usage.size(), ' ') + line.does + '\n';
  }
  return text;
}

// The step that sets the timer's tempo, for the journal.
SettingStep setTempo(double tempo) {
  return [tempo](Graph& graph, NodeId node) {
    static_cast<TimerNode&>(graph.node(node)).setTempo(tempo);
  };
}

std::string tempo(Workspace& project, const Words& words) {
  expect(words, 1, 2, "tempo [beats per minute]");
  const auto place = transport(project, "tempo");
  auto& node = timerAt(project, place);
  if (words.size() == 2) {
    // The tempo it already has is no change, so it is no step of undo.
    const auto tempo = parseTempo(words[1]);
    if (tempo != node.tempo())
      project.changeSetting(place.path, place.timer, setTempo(tempo),
                            setTempo(node.tempo()));
  }
  return "tempo " + formatNumber(node.tempo()) + '\n';
}

// The command line as the journal labels its batch: as typed, without the
// spaces around it.
std::string labelOf(const std::string& line) {
  constexpr char kSpace[] = " \t\r\n";
  const auto first = line.find_first_not_of(kSpace);
  return line.substr(first, line.find_last_not_of(kSpace) - first + 1);
}

// --- the timeline: play, stop, seek, status (docs/daw.md, "Play") ---------

// What may run while Play runs: the timeline and the views, nothing that
// edits. Every other command, a mistyped one included, answers "stop before
// editing". Live editing, roadmap map ticket 10 (prepare on recompile), is
// what would lift this. problems and help are listed for the tickets that
// add them; new and open replace the project, so they are refused.
bool runsWhilePlaying(const std::string& command) {
  for (const char* allowed : {"play", "stop", "seek", "tempo", "loop", "status", "tracks",
                              "arrangement", "problems", "view", "save", "help", "quit"})
    if (command == allowed) return true;
  return false;
}

// While playing, the loop node is told the beat too, so the views read it at
// once, as they read a seek while stopped from the timer. A block already
// running may still end on the beat heard before the seek; the next one, which
// takes the seek, publishes the new beat.
std::string seek(Workspace& project, const Words& words, bool playing) {
  expect(words, 2, 2, "seek <position>");
  const auto beat = parsePosition(words[1]);
  const auto place = transport(project, "seek");
  timerAt(project, place).setPosition(beat);
  if (auto* loop = loopAt(project, place); loop && playing) loop->setPosition(beat);
  return "at bar " + formatPosition(beat) + '\n';
}

std::string bounce(Workspace& project, const Words& words, std::uint32_t blockFrames) {
  expect(words, 2, 2, "bounce <WAV file>");
  const auto rendering = renderSong(project, blockFrames);
  try {
    nodes::writeWav16(pathOf(words[1]), rendering.interleaved, 2,
                      static_cast<std::uint32_t>(kBounceRate));
  } catch (const std::exception&) {
    throw std::invalid_argument("bounce: cannot write " + words[1]);
  }
  const auto seconds = static_cast<double>(rendering.frames) / kBounceRate;
  auto text = "bounced " + std::to_string(rendering.frames) + " frames (" +
              formatThousandths(seconds) + " s) to " + words[1] + '\n';
  if (rendering.clipped > 0)
    text += "clipped " + std::to_string(rendering.clipped) +
            (rendering.clipped == 1 ? " sample\n" : " samples\n");
  return text;
}

} // namespace

Session::Session() : Session(Options{}) {}

Session::Session(Options options)
    : options_(options), project_(newProject()), saved_(projectSnapshot(project_)),
      playback_(options_.device, options_.blockFrames, options_.stepByHand) {}

ViewData Session::view() const {
  return readView(project_, playback_.playing(), pathOf(file_));
}

std::string Session::run(const std::string& line) {
  auto said = playback_.reap();
  if (!said.empty()) said = "playback stopped: " + said + '\n';
  // The project's snapshot tells whether the command changed it.
  const auto before = projectSnapshot(project_);
  report_ = false;
  auto reply = command(line);
  if (reply.rfind("error: ", 0) != 0 &&
      (std::exchange(report_, false) || projectSnapshot(project_) != before))
    reply += problemLines(view());
  said += reply;
  // quit while playing: the sound stops before the prompt ends.
  if (quitting_) playback_.stop();
  return said;
}

std::string Session::play(const Words& words) {
  expect(words, 1, 1, "play");
  if (playback_.playing()) return "already playing\n";
  // What is wrong comes first, so a silent track cannot be missed.
  auto said = problemLines(view());
  return said + "playing from bar " + formatPosition(playback_.start(project_)) + '\n';
}

std::string Session::stop(const Words& words) {
  expect(words, 1, 1, "stop");
  playback_.stop();
  return "stopped at bar " + formatPosition(timer(project_, "stop").position()) + '\n';
}

std::string Session::command(const std::string& line) {
  failed_ = false;
  // A notice arms its command for the very next line that is not blank only.
  const auto armed = std::exchange(pending_, {});
  try {
    const auto words = split(line);
    if (words.empty()) {
      pending_ = armed;
      return {};
    }
    const auto& command = words[0];
    if (playback_.playing() && !runsWhilePlaying(command))
      throw std::invalid_argument("stop before editing");
    if (command == "new" || command == "open" || command == "save" || command == "quit")
      return projectCommand(words, armed);
    if (command == "undo" || command == "redo") return walk(words);
    // Every other command is one batch of the journal: it commits whole, or
    // its rollback leaves the project as it was. One that changes nothing
    // makes no step of undo.
    project_.beginBatch(labelOf(line));
    try {
      auto reply = batched(words);
      project_.commitBatch();
      return reply;
    } catch (...) {
      rollBack();
      throw;
    }
  } catch (const std::exception& error) {
    failed_ = true;
    return std::string("error: ") + error.what() + '\n';
  }
}

void Session::rollBack() {
  try {
    project_.rollbackBatch();
  } catch (...) {
    // Only an edit made around the journal can refuse a rollback. The change
    // is then kept as a step of undo, so the session can go on.
    if (project_.batchOpen()) project_.commitBatch();
  }
}

std::string Session::walk(const Words& words) {
  const bool back = words[0] == "undo";
  expect(words, 1, 1, back ? "undo" : "redo");
  const auto label = back ? project_.undo() : project_.redo();
  if (!label) return back ? "nothing to undo\n" : "nothing to redo\n";
  report_ = true;
  return (back ? "undid " : "redid ") + *label + '\n';
}

std::string Session::batched(const Words& words) {
  const auto& command = words[0];
  const auto sub = words.size() > 1 ? words[1] : std::string();
  if (command == "tempo") return tempo(project_, words);
  if (command == "track") {
    if (sub == "add") return trackAdd(project_, words);
    if (sub == "rename") return trackRename(project_, words);
    if (sub == "move") return trackMove(project_, words);
    if (sub == "remove") return trackRemove(project_, words);
    if (sub == "sound") return trackSound(project_, words);
    throw std::invalid_argument(std::string("usage: ") + kTrackUsage);
  }
  if (command == "clip") {
    if (sub == "import") return clipImport(project_, words);
    if (sub == "move") return clipMove(project_, words);
    if (sub == "remove") return clipRemove(project_, words);
    throw std::invalid_argument(std::string("usage: ") + kClipUsage);
  }
  if (command == "tracks") {
    expect(words, 1, 1, "tracks");
    return tracksView(view());
  }
  if (command == "arrangement") {
    expect(words, 1, 1, "arrangement");
    return arrangementView(view());
  }
  if (command == "problems") {
    expect(words, 1, 1, "problems");
    return problemsView(view());
  }
  if (command == "view") {
    expect(words, 1, 1, "view");
    return serializeView(view());
  }
  if (command == "play") return play(words);
  if (command == "stop") return stop(words);
  if (command == "seek") return seek(project_, words, playback_.playing());
  if (command == "loop") {
    runLoop(project_, words, playback_.playing());
    return loopView(view());
  }
  if (command == "status") {
    expect(words, 1, 1, "status");
    return statusView(view());
  }
  if (command == "bounce")
    return problemLines(view()) + bounce(project_, words, options_.blockFrames);
  if (command == "help") return help(words);
  throw std::invalid_argument("unknown command: " + command);
}

} // namespace modular::daw
