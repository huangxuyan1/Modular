#include "Session.h"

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

#include "Project.h"
#include "ProjectFile.h"
#include "Rules.h"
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

TimerNode& timer(Workspace& project) {
  const auto id = timerOf(project);
  if (!id) throw std::invalid_argument("tempo: the project needs exactly one timer");
  return static_cast<TimerNode&>(project.graph().node(*id));
}

// A track by its name, or by the number the views print.
NodeId findTrack(const Workspace& project, const std::string& word) {
  const auto all = tracks(project);
  std::vector<std::size_t> named;
  for (std::size_t i = 0; i < all.size(); ++i)
    if (nameOf(project, {}, all[i]) == word) named.push_back(i + 1);
  if (named.size() == 1) return all[named[0] - 1];
  if (named.size() > 1) {
    std::string numbers;
    for (const auto number : named)
      numbers += (numbers.empty() ? "" : ", ") + std::to_string(number);
    throw std::invalid_argument("track: " + std::to_string(named.size()) +
                                " tracks are named " +
                                word + ": " + numbers);
  }
  if (const auto number = wholeNumber<std::size_t>(word)) {
    if (*number >= 1 && *number <= all.size()) return all[*number - 1];
    throw std::invalid_argument("track: no track " + word);
  }
  throw std::invalid_argument("track: no track named " + word);
}

void expect(const Words& words, std::size_t least, std::size_t most, const char* usage) {
  if (words.size() < least || words.size() > most)
    throw std::invalid_argument(std::string("usage: ") + usage);
}

std::string trackAdd(Workspace& project, const Words& words) {
  expect(words, 4, 5, kTrackAddUsage);
  const auto& name = words[2];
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
  importClip(project, track, start, file, name);
  return "imported " + name + " onto " + nameOf(project, {}, track) + " at " +
         formatPosition(start) + '\n';
}

std::string tempo(Workspace& project, const Words& words) {
  expect(words, 1, 2, "tempo [beats per minute]");
  auto& node = timer(project);
  if (words.size() == 2) node.setTempo(parseTempo(words[1]));
  return "tempo " + formatNumber(node.tempo()) + '\n';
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
    : options_(options), project_(newProject()), saved_(projectSnapshot(project_)) {}

std::string Session::run(const std::string& line) {
  // The project's snapshot tells whether the command changed it.
  const auto before = projectSnapshot(project_);
  report_ = false;
  auto said = command(line);
  if (said.rfind("error: ", 0) != 0 &&
      (std::exchange(report_, false) || projectSnapshot(project_) != before))
    said += problemLines(project_, pathOf(file_));
  return said;
}

std::string Session::command(const std::string& line) {
  // A notice arms its command for the very next line that is not blank only.
  const auto armed = std::exchange(pending_, {});
  try {
    const auto words = split(line);
    if (words.empty()) {
      pending_ = armed;
      return {};
    }
    const auto& command = words[0];
    const auto sub = words.size() > 1 ? words[1] : std::string();
    if (command == "new" || command == "open" || command == "save" || command == "quit")
      return projectCommand(words, armed);
    if (command == "tempo") return tempo(project_, words);
    if (command == "track") {
      if (sub == "add") return trackAdd(project_, words);
      throw std::invalid_argument(std::string("usage: ") + kTrackAddUsage);
    }
    if (command == "clip") {
      if (sub == "import") return clipImport(project_, words);
      throw std::invalid_argument(std::string("usage: ") + kClipImportUsage);
    }
    if (command == "tracks") {
      expect(words, 1, 1, "tracks");
      return tracksView(project_);
    }
    if (command == "arrangement") {
      expect(words, 1, 1, "arrangement");
      return arrangementView(project_);
    }
    if (command == "problems") {
      expect(words, 1, 1, "problems");
      return problemsView(project_, pathOf(file_));
    }
    if (command == "bounce")
      return problemLines(project_, pathOf(file_)) +
             bounce(project_, words, options_.blockFrames);
    throw std::invalid_argument("unknown command: " + command);
  } catch (const std::exception& error) {
    return std::string("error: ") + error.what() + '\n';
  }
}

} // namespace modular::daw
