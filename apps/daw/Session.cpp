#include "Session.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "ControlCommands.h"
#include "ControllerCommands.h"
#include "Controls.h"
#include "ModulatorCommands.h"
#include "Edits.h"
#include "InstrumentLevel.h"
#include "LaneCommands.h"
#include "LoopCommand.h"
#include "Notes.h"
#include "Mixer.h"
#include "Project.h"
#include "ProjectFile.h"
#include "Rules.h"
#include "SignatureCommand.h"
#include "TempoLane.h"
#include "Transport.h"
#include "Views.h"
#include "modular/nodes/MidiFile.h"
#include "modular/nodes/SoundFont.h"
#include "modular/nodes/TimelineNodes.h"
#include "modular/nodes/WavFile.h"

namespace modular::daw {
namespace {

using Words = std::vector<std::string>;
using nodes::TimerNode;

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
constexpr char kClipRemoveUsage[] = "clip remove <track> <clip> [<track> <clip>]...";
constexpr char kClipNewUsage[] = "clip new <track> <position> [bars] [name]";
constexpr char kClipRenameUsage[] = "clip rename <track> <clip> <name>";
constexpr char kClipCopyUsage[] = "clip copy <track> <clip> <position> [to track]";
constexpr char kClipSplitUsage[] = "clip split <track> <clip> <position>";
constexpr char kClipTrimUsage[] = "clip trim <track> <clip> start|end <position>";
constexpr char kNotesUsage[] = "notes <track> <clip>";
constexpr char kNoteAddUsage[] =
    "note add <track> <clip> <position> <beats> <key> [velocity] [channel]";
constexpr char kNoteMoveUsage[] = "note move <track> <clip> <notes> <position> [key]";
constexpr char kNoteResizeUsage[] = "note resize <track> <clip> <notes> [+|-]<beats>";
constexpr char kNoteVelocityUsage[] = "note velocity <track> <clip> <notes> <velocity>";
constexpr char kNoteRemoveUsage[] = "note remove <track> <clip> <notes>";
constexpr char kAuditionUsage[] = "audition <track> <key> [velocity]";
constexpr char kTrackVolumeUsage[] = "track volume <track> <decibels>";
constexpr char kTrackPanUsage[] = "track pan <track> <pan>";
constexpr char kTrackMuteUsage[] = "track mute <track> [on|off]";
constexpr char kTrackSoloUsage[] = "track solo <track> [on|off]";
constexpr char kGestureUsage[] = "gesture <key> <command>";
constexpr char kDeviceUsage[] = "device [always-on on|off]";
constexpr char kTrackUsage[] =
    "track add|rename|move|remove|sound|volume|pan|mute|solo ...";
constexpr char kClipUsage[] = "clip import|new|move|rename|copy|split|trim|remove ...";
constexpr char kNoteUsage[] = "note add|move|resize|velocity|remove ...";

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
    {kDeviceUsage, "prints the sound device's setting, or keeps it on or not"},
    {"tempo [beats per minute]",
     "prints the tempo, or sets it and overrides a tempo lane"},
    {kLoopUsage, "prints the loop, or sets its range and switches it on or off"},
    {kSignatureUsage, "prints the time signatures, or sets one from a bar"},
    {kSignatureMoveUsage, "moves the time signature change at a bar to another bar"},
    {kSignatureRemoveUsage, "removes the time signature change at a bar"},
    {kTrackAddUsage, "adds a track playing the soundfont"},
    {kTrackRenameUsage, "renames the track"},
    {kTrackMoveUsage, "puts the track at that place in the list"},
    {kTrackRemoveUsage, "removes the track and its clips"},
    {kTrackSoundUsage, "points the track at another soundfont or preset"},
    {kTrackVolumeUsage, "sets the track's volume, from -inf to 6 dB"},
    {kTrackPanUsage, "sets the track's pan, from -1, full left, to 1, full right"},
    {kTrackMuteUsage, "mutes the track, or unmutes it"},
    {kTrackSoloUsage, "solos the track, or takes its solo off"},
    {kControlsUsage, "lists the track's controls and their hand-set values"},
    {kSetUsage, "moves the track's control by hand"},
    {kLaneAddUsage, "adds a lane to the control, at its hand-set value"},
    {kLaneRemoveUsage, "removes the control's lane; it keeps its hand-set value"},
    {kLaneEnableUsage, "plays the lane again after a hand moved its control"},
    {kLaneEnableAllUsage, "plays every lane a hand overrode again"},
    {kPointsUsage, "lists the lane's points by number"},
    {kPointAddUsage, "adds a point, straight or for a flag held unless told"},
    {kPointMoveUsage, "moves the points together, the first to the position and value"},
    {kPointShapeUsage, "sets the segments leaving the points; a tension is -1 to 1"},
    {kPointRemoveUsage, "removes the points; a lane keeps at least one"},
    {kTempoLaneUsage, "adds a tempo lane at the tempo, removes it, or plays it again"},
    {kTempoPointsUsage, "lists the tempo lane's points by number"},
    {kTempoPointUsage, "edits the tempo lane's points, in beats per minute, as a lane's"},
    {kModAddUsage,
     "adds an LFO, an envelope follower or a clip's controller to the control, at "
     "depth 0"},
    {kModRemoveUsage, "removes the control's modulators and what is on their controls"},
    {kModWaveUsage,
     "sets an LFO's wave: sine, triangle, square, rising-saw or falling-saw"},
    {kModLengthUsage,
     "sets an LFO's length: 1/8 to 16 beats, dotted (1/2.) or triplet (1/2t), or "
     "milliseconds (350ms)"},
    {kModPhaseUsage, "sets where an LFO's wave starts, from 0 to 360 degrees"},
    {kModAttackUsage, "sets a follower's attack, from 0 to 10000 milliseconds"},
    {kModReleaseUsage, "sets a follower's release, from 0 to 10000 milliseconds"},
    {kClipImportUsage, "puts the MIDI file's notes on the track"},
    {kClipNewUsage, "adds an empty clip, 4 bars long unless told"},
    {kClipMoveUsage, "starts the clip at the position"},
    {kClipRenameUsage, "renames the clip"},
    {kClipCopyUsage, "copies the clip to the position, on its track or another"},
    {kClipSplitUsage, "cuts the clip in two at the position"},
    {kClipTrimUsage, "moves the clip's start or end edge and keeps its notes"},
    {kClipRemoveUsage, "removes the clips, as one step of undo"},
    {kNotesUsage, "lists the clip's notes by number and counts its other messages"},
    {kNoteAddUsage, "adds a note, velocity 100 and channel 1 unless told"},
    {kNoteMoveUsage, "moves the notes together, the first to the position and key"},
    {kNoteResizeUsage, "sets the notes' length in beats, or changes it by + or -"},
    {kNoteVelocityUsage, "sets the notes' velocity"},
    {kNoteRemoveUsage, "removes the notes"},
    {kControllersUsage, "lists the clip's controller messages by number, or one's"},
    {kControllerAddUsage, "adds the controller's messages on channel 1"},
    {kControllerMoveUsage, "moves the messages together, the first to the position"},
    {kControllerRemoveUsage, "removes the controller's messages"},
    {kAuditionUsage, "sounds the key on the track; changes nothing"},
    {"tracks", "lists the tracks"},
    {"arrangement", "lists the tempo, the tracks and their clips"},
    {"mixer", "lists every track's volume, pan, mute and solo"},
    {"problems", "lists every violation and node warning"},
    {"view", "prints every view's data in one stable form"},
    {"bounce <WAV file>", "writes the song to a WAV file"},
    {"undo", "takes back the last command that changed the project"},
    {"redo", "makes the last command undone again"},
    {kGestureUsage, "runs the command as one undo step with the others of its key"},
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

// The tempo a user may set (tempoKind). The timer takes any positive tempo; the
// DAW keeps to what a song can use, so a bounce's length always counts.
double parseTempo(const std::string& text) {
  const auto& kind = tempoKind();
  double tempo = 0;
  const auto end = text.data() + text.size();
  const bool number = !text.empty() && text[0] >= '0' && text[0] <= '9' &&
                      std::from_chars(text.data(), end, tempo).ptr == end;
  if (!number || !(tempo >= kind.low && tempo <= kind.high))
    throw std::invalid_argument("tempo: must be from " + formatNumber(kind.low) + " to " +
                                formatNumber(kind.high) + " beats per minute: " + text);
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

// "riff on Bass".
std::string clipOnTrack(const Workspace& project, NodeId track, NodeId clip) {
  return nameOf(project, {track}, clip) + " on " + nameOf(project, {}, track);
}

void expect(const Words& words, std::size_t least, std::size_t most, const char* usage) {
  if (words.size() < least || words.size() > most)
    throw std::invalid_argument(std::string("usage: ") + usage);
}

// A command that reads a file comes in two parts, so that a song that is
// playing never waits for a disk or a parser (ADR-0011). The function itself
// checks its words, reads and parses its file and builds what it can apart
// from the project, changing nothing. The Edit it returns makes the change
// and returns the reply; the session runs it inside the command's batch, and
// between two blocks while playing. The project does not change in between.
// An Edit is run once: it gives away what it built.
using Edit = std::function<std::string()>;

Edit trackAdd(Workspace& project, const Words& words) {
  expect(words, 4, 5, kTrackAddUsage);
  const auto& name = checkedName(words[2], "track");
  const auto preset = words.size() == 5 ? parsePreset(words[4])
                                        : std::pair<std::uint16_t, std::uint16_t>{0, 0};
  const auto bytes = readFile(words[3]);
  const auto file = std::filesystem::absolute(pathOf(words[3])).lexically_normal();
  // Shared, because an Edit is copied and a built track is not.
  const auto built = std::make_shared<BuiltTrack>(buildTrack(
      project, name, soundFontInstrument(file, bytes, preset.first, preset.second)));
  return [&project, built] {
    const auto name = built->name;
    insertTrack(project, std::move(*built));
    return "added track " + name + '\n';
  };
}

Edit clipImport(Workspace& project, const Words& words) {
  expect(words, 4, 6, kClipImportUsage);
  const auto track = findTrack(project, words[2]);
  const double start =
      words.size() >= 5 ? parsePosition(words[4], barsOf(project)) : 0.0;
  const auto file =
      std::make_shared<const nodes::MidiFile>(nodes::MidiFile::parse(readFile(words[3])));
  std::string name;
  if (words.size() == 6) {
    name = words[5];
  } else {
    const auto stem = pathOf(words[3]).stem().u8string();
    name.assign(stem.begin(), stem.end());
  }
  checkedName(name, "clip");
  return [&project, track, start, file, name] {
    importClip(project, track, start, *file, name);
    return "imported " + name + " onto " + nameOf(project, {}, track) + " at " +
           formatPosition(start, barsOf(project)) + '\n';
  };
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

Edit trackSound(Workspace& project, const Words& words) {
  expect(words, 4, 5, kTrackSoundUsage);
  const auto track = findTrack(project, words[2]);
  const auto* font = soundFontOf(project, track);
  if (!font) throw std::invalid_argument("track: its instrument holds no soundfont node");
  // With no preset given, the track keeps the one it plays, or wanted.
  const auto preset = words.size() == 5
                          ? parsePreset(words[4])
                          : std::pair<std::uint16_t, std::uint16_t>{font->bank(),
                                                                    font->program()};
  const auto file = std::filesystem::absolute(pathOf(words[3])).lexically_normal();
  const auto parsed =
      std::make_shared<nodes::SoundFont>(nodes::SoundFont::parse(readFile(words[3])));
  // Found here, apart from the project: it reads every sample the preset plays.
  const auto gain = soundFontGain(*parsed, {preset.first, preset.second});
  return [&project, track, file, parsed, preset, gain] {
    setTrackSound(project, track, file, std::move(*parsed), preset.first, preset.second,
                  gain);
    const auto fileName = file.filename().u8string();
    return nameOf(project, {}, track) + " plays soundfont " +
           std::string(fileName.begin(), fileName.end()) + ", preset " +
           std::to_string(preset.first) + ':' + std::to_string(preset.second) + '\n';
  };
}

// The Edit of a command that reads a file, or nothing for any other command,
// which runs whole inside its batch (Session::batched).
Edit planned(Workspace& project, const Words& words) {
  const auto& command = words[0];
  const auto sub = words.size() > 1 ? words[1] : std::string();
  if (command == "track" && sub == "add") return trackAdd(project, words);
  if (command == "track" && sub == "sound") return trackSound(project, words);
  if (command == "clip" && sub == "import") return clipImport(project, words);
  return {};
}

std::string clipMove(Workspace& project, const Words& words) {
  expect(words, 5, 5, kClipMoveUsage);
  const auto track = findTrack(project, words[2]);
  const auto clip = findClip(project, track, words[3]);
  const auto bars = barsOf(project);
  const auto start = parsePosition(words[4], bars);
  moveClip(project, track, clip, start);
  return "moved clip " + nameOf(project, {track}, clip) + " on " +
         nameOf(project, {}, track) + " to " + formatPosition(start, bars) + '\n';
}

// One clip or several, each named by its track and itself. Every one is found
// before any goes, so a number names the clip the arrangement printed before
// the command; a clip named twice is refused.
std::string clipRemove(Workspace& project, const Words& words) {
  if (words.size() < 4 || words.size() % 2 != 0)
    throw std::invalid_argument(std::string("usage: ") + kClipRemoveUsage);
  std::vector<std::pair<NodeId, NodeId>> clips;
  for (std::size_t i = 2; i < words.size(); i += 2) {
    const auto track = findTrack(project, words[i]);
    const std::pair<NodeId, NodeId> clip{track, findClip(project, track, words[i + 1])};
    if (std::find(clips.begin(), clips.end(), clip) != clips.end())
      throw std::invalid_argument("clip: " + clipOnTrack(project, track, clip.second) +
                                  " is named twice");
    clips.push_back(clip);
  }
  std::string reply;
  for (const auto& [track, clip] : clips) {
    const auto name = nameOf(project, {track}, clip);
    removeClip(project, track, clip);
    reply += "removed clip " + name + " from " + nameOf(project, {}, track) + '\n';
  }
  return reply;
}

// --- the mixer (docs/daw.md, "The mixer") ----------------------------------

bool parseOnOff(const Words& words, const char* usage) {
  expect(words, 3, 4, usage);
  if (words.size() == 3 || words[3] == "on") return true;
  if (words[3] == "off") return false;
  throw std::invalid_argument(std::string("usage: ") + usage);
}

// track volume, pan, mute and solo. A track without a strip gains one, as
// does every other such track, in the command's batch, so solo reaches every
// track. The reply reads back what the strip now holds.
std::string trackMixer(Workspace& project, const Words& words) {
  const auto& sub = words[1];
  const char* usage = sub == "volume" ? kTrackVolumeUsage
                      : sub == "pan"  ? kTrackPanUsage
                      : sub == "mute" ? kTrackMuteUsage
                                      : kTrackSoloUsage;
  if (sub == "volume" || sub == "pan") expect(words, 4, 4, usage);
  else expect(words, 3, 4, usage);
  const auto track = findTrack(project, words[2]);
  const auto name = nameOf(project, {}, track);
  std::string reply;
  // Every value is read before the project changes: a volume or a pan through
  // its row of the control table, its range said with what its ends mean.
  std::optional<double> number;
  std::optional<bool> set;
  if (sub == "volume" || sub == "pan") {
    const auto* kind = controlKindNamed(sub);
    if (!kind) throw std::logic_error("mixer: no control named " + sub);
    number = parseControlValue(*kind, sub, words[3], RangeWords::NamedEnds);
  } else {
    set = parseOnOff(words, usage);
  }
  ensureStrips(project);
  const auto now = [&] { return stripValuesOf(project, track); };
  if (sub == "volume") {
    setVolume(project, track, *number);
    return name + " volume " + volumeText(now().volume) + '\n';
  }
  if (sub == "pan") {
    setPan(project, track, *number);
    return name + " pan " + formatNumber(now().pan) + '\n';
  }
  if (sub == "mute") setMute(project, track, *set);
  else setSolo(project, track, *set);
  return name + ' ' + sub + (*set ? " on\n" : " off\n");
}

bool isMixerCommand(const Words& words) {
  if (words.size() < 2 || words[0] != "track") return false;
  const auto& sub = words[1];
  return sub == "volume" || sub == "pan" || sub == "mute" || sub == "solo";
}

// --- clip editing: new, rename, copy, split and trim ---------------------------

// The longest clip `clip new` makes, in bars: as many as a position may name.
constexpr double kMostBars = 1000000.0;

// A clip's length in bars: a number more than zero, with a fraction if wanted.
double parseBars(const std::string& text) {
  double bars = 0;
  const auto end = text.data() + text.size();
  // Digits first: no sign, no "nan", no "inf".
  const bool number = !text.empty() && text[0] >= '0' && text[0] <= '9' &&
                      std::from_chars(text.data(), end, bars).ptr == end;
  if (!number || !(bars > 0 && bars <= kMostBars))
    throw std::invalid_argument("bars: must be more than 0 and at most " +
                                formatNumber(kMostBars) + ": " + text);
  return bars;
}

// "4 bars", "1 bar", "2.5 bars".
std::string barsText(double bars) {
  const auto text = formatNumber(bars);
  return text + (text == "1" ? " bar" : " bars");
}

const nodes::ClipNode& clipNode(const Workspace& project, NodeId track, NodeId clip) {
  const auto& inner = static_cast<const Supernode&>(project.graph().node(track)).inner();
  return static_cast<const nodes::ClipNode&>(inner.node(clip));
}

std::string clipNew(Workspace& project, const Words& words) {
  expect(words, 4, 6, kClipNewUsage);
  const auto track = findTrack(project, words[2]);
  const auto bars = barsOf(project);
  const auto start = parsePosition(words[3], bars);
  const auto count = words.size() >= 5 ? parseBars(words[4]) : 4.0;
  const std::string name = words.size() == 6 ? checkedName(words[5], "clip") : "clip";
  // As many bars as the ruler counts from the start, through the signatures.
  addClip(project, track, start, bars.beatsIn(start, count), {}, 0.0, name);
  return "added clip " + name + " to " + nameOf(project, {}, track) + " at " +
         formatPosition(start, bars) + ", " + barsText(count) + '\n';
}

std::string clipRename(Workspace& project, const Words& words) {
  expect(words, 5, 5, kClipRenameUsage);
  const auto track = findTrack(project, words[2]);
  const auto clip = findClip(project, track, words[3]);
  checkedName(words[4], "clip");
  const auto old = nameOf(project, {track}, clip);
  project.setAnnotation({track}, clip, kNoPort, kNameKey, words[4]);
  return "renamed clip " + old + " on " + nameOf(project, {}, track) + " to " +
         words[4] + '\n';
}

std::string clipCopy(Workspace& project, const Words& words) {
  expect(words, 5, 6, kClipCopyUsage);
  const auto track = findTrack(project, words[2]);
  const auto clip = findClip(project, track, words[3]);
  const auto bars = barsOf(project);
  const auto start = parsePosition(words[4], bars);
  const auto to = words.size() == 6 ? findTrack(project, words[5]) : track;
  copyClip(project, track, clip, to, start);
  return "copied clip " + nameOf(project, {track}, clip) + " on " +
         nameOf(project, {}, track) + " to " + nameOf(project, {}, to) + " at " +
         formatPosition(start, bars) + '\n';
}

std::string clipSplit(Workspace& project, const Words& words) {
  expect(words, 5, 5, kClipSplitUsage);
  const auto track = findTrack(project, words[2]);
  const auto clip = findClip(project, track, words[3]);
  const auto bars = barsOf(project);
  const auto at = parsePosition(words[4], bars);
  const auto& node = clipNode(project, track, clip);
  const auto end = node.start() + node.length();
  if (!(at > node.start() && at < end))
    throw std::invalid_argument("clip: a split must fall inside the clip, after " +
                                formatPosition(node.start(), bars) + " and before " +
                                formatPosition(end, bars) + ": " + words[4]);
  splitClip(project, track, clip, at);
  return "split clip " + nameOf(project, {track}, clip) + " on " +
         nameOf(project, {}, track) + " at " + formatPosition(at, bars) + '\n';
}

std::string clipTrim(Workspace& project, const Words& words) {
  expect(words, 6, 6, kClipTrimUsage);
  const auto track = findTrack(project, words[2]);
  const auto clip = findClip(project, track, words[3]);
  const auto& edgeWord = words[4];
  if (edgeWord != "start" && edgeWord != "end")
    throw std::invalid_argument(std::string("usage: ") + kClipTrimUsage);
  const auto bars = barsOf(project);
  const auto at = parsePosition(words[5], bars);
  const auto& node = clipNode(project, track, clip);
  const auto end = node.start() + node.length();
  if (edgeWord == "start") {
    // Where the content begins: the earliest the start edge can go.
    const auto origin = node.start() - node.offset();
    if (!(at >= origin && at < end))
      throw std::invalid_argument("clip: the start edge must be from " +
                                  formatPosition(std::max(origin, 0.0), bars) +
                                  ", where its content begins, and before " +
                                  formatPosition(end, bars) + ": " + words[5]);
    trimClip(project, track, clip, ClipEdge::Start, at);
  } else {
    if (!(at > node.start()))
      throw std::invalid_argument("clip: the end edge must be after " +
                                  formatPosition(node.start(), bars) + ": " + words[5]);
    trimClip(project, track, clip, ClipEdge::End, at);
  }
  return "trimmed clip " + nameOf(project, {track}, clip) + " on " +
         nameOf(project, {}, track) + ": " + formatPosition(node.start(), bars) + " to " +
         formatPosition(node.start() + node.length(), bars) + '\n';
}

// --- notes: the notes view and the note commands (Notes.h) ---------------------

// The longest note, in beats: as long as the longest clip `clip new` makes in
// 4/4.
constexpr double kMostBeats = kMostBars * nodes::TimeSignature{}.barBeats();

// A number of beats more than zero, with a fraction if wanted. With `withSign`,
// a leading + or - says to change by it: the sign is returned apart.
double parseBeats(const std::string& text, bool withSign, int* sign = nullptr) {
  std::size_t from = 0;
  if (withSign && !text.empty() && (text[0] == '+' || text[0] == '-')) {
    *sign = text[0] == '+' ? 1 : -1;
    from = 1;
  }
  double beats = 0;
  const auto begin = text.data() + from, end = text.data() + text.size();
  // Digits first: no sign, no "nan", no "inf".
  const bool number = begin < end && *begin >= '0' && *begin <= '9' &&
                      std::from_chars(begin, end, beats).ptr == end;
  if (!number || !(beats > 0 && beats <= kMostBeats))
    throw std::invalid_argument("beats: must be more than 0 and at most " +
                                formatNumber(kMostBeats) + ": " + text);
  return beats;
}

// A whole number from `least` to `most`, refused in the words of `what`:
// "key: must be from 0 to 127: 128".
int parseInRange(const std::string& text, int least, int most, const char* what) {
  const auto value = wholeNumber<int>(text);
  if (!value || *value < least || *value > most)
    throw std::invalid_argument(std::string(what) + ": must be from " +
                                std::to_string(least) + " to " + std::to_string(most) +
                                ": " + text);
  return *value;
}

// The clip's view data, which the notes view prints and note numbers name.
const ClipView& clipView(const ViewData& view, NodeId track, NodeId clip) {
  for (const auto& shown : view.tracks)
    if (shown.id == track)
      for (const auto& each : shown.clips)
        if (each.id == clip) return each;
  throw std::logic_error("note: the clip is not in the view data");
}

// Note numbers as the notes view prints them: "3", "1,4" or "2-5", and any
// mix of them, "1,3-5". Each must name one of the clip's `count` notes. In
// the order given, each once.
std::vector<std::size_t> parseNoteNumbers(const std::string& text, std::size_t count,
                                          const std::string& clip) {
  const auto malformed = [&]() -> std::invalid_argument {
    return std::invalid_argument("note: notes are numbers such as 3, 1,4 or 2-5: " +
                                 text);
  };
  std::vector<std::size_t> numbers;
  std::vector<bool> named(count + 1);
  std::size_t from = 0;
  while (from <= text.size()) {
    const auto comma = std::min(text.find(',', from), text.size());
    const auto part = text.substr(from, comma - from);
    const auto dash = part.find('-');
    const auto first = wholeNumber<std::size_t>(part.substr(0, dash));
    const auto last = dash == std::string::npos
                          ? first
                          : wholeNumber<std::size_t>(part.substr(dash + 1));
    if (!first || !last || *last < *first) throw malformed();
    for (const auto number : {*first, *last})
      if (number < 1 || number > count)
        throw std::invalid_argument("note: " + clip + " has no note " +
                                    std::to_string(number));
    for (auto number = *first; number <= *last; ++number) {
      if (named[number])
        throw std::invalid_argument("note: note " + std::to_string(number) +
                                    " is named twice");
      named[number] = true;
      numbers.push_back(number);
    }
    from = comma + 1;
  }
  return numbers;
}

// "note 3" or "2 notes".
std::string notesText(const std::vector<std::size_t>& numbers) {
  return numbers.size() == 1 ? "note " + std::to_string(numbers[0])
                             : std::to_string(numbers.size()) + " notes";
}

// A typed timeline position, read through `bars`, as a beat of the clip's
// content, which must begin there or earlier.
double contentBeat(const ClipView& clip, const std::string& typed, const Bars& bars) {
  const double at = parsePosition(typed, bars);
  const double origin = clip.start - clip.offset;
  if (at < origin)
    throw std::invalid_argument("note: a note must start from " +
                                formatPosition(origin, bars) +
                                ", where the clip's content begins: " + typed);
  return at - origin;
}

// What every note command names first: the track and the clip, and the
// clip's view data as it is before the command.
struct NoteTarget {
  NodeId track = kNoNode;
  NodeId clip = kNoNode;
  ClipView view;
  std::string name; // "riff on Bass"
};

NoteTarget noteTarget(const Workspace& project, const Words& words) {
  NoteTarget target;
  target.track = findTrack(project, words[2]);
  target.clip = findClip(project, target.track, words[3]);
  target.view = clipView(readView(project, false), target.track, target.clip);
  target.name = clipOnTrack(project, target.track, target.clip);
  return target;
}

std::string notesList(const Workspace& project, const ViewData& view,
                      const Words& words) {
  expect(words, 3, 3, kNotesUsage);
  const auto track = findTrack(project, words[1]);
  const auto clip = findClip(project, track, words[2]);
  return notesView(clipView(view, track, clip), barsOf(view));
}

std::string noteAdd(Workspace& project, const Words& words) {
  expect(words, 7, 9, kNoteAddUsage);
  const auto target = noteTarget(project, words);
  const auto bars = barsOf(project);
  Note note;
  note.start = contentBeat(target.view, words[4], bars);
  note.length = parseBeats(words[5], false);
  note.key = static_cast<std::uint8_t>(parseInRange(words[6], 0, 127, "key"));
  note.velocity = static_cast<std::uint8_t>(
      words.size() >= 8 ? parseInRange(words[7], 1, 127, "velocity") : 100);
  note.channel = static_cast<std::uint8_t>(
      words.size() == 9 ? parseInRange(words[8], 1, 16, "channel") : 1);
  addNote(project, target.track, target.clip, note);
  return "added a note to " + target.name + " at " +
         formatPosition(parsePosition(words[4], bars), bars) + ", key " +
         std::to_string(note.key) + '\n';
}

std::string noteMove(Workspace& project, const Words& words) {
  expect(words, 6, 7, kNoteMoveUsage);
  const auto target = noteTarget(project, words);
  const auto numbers = parseNoteNumbers(words[4], target.view.notes.size(), target.name);
  const auto bars = barsOf(project);
  const auto start = contentBeat(target.view, words[5], bars);
  std::optional<int> key;
  if (words.size() == 7) key = parseInRange(words[6], 0, 127, "key");
  moveNotes(project, target.track, target.clip, numbers, start, key);
  return "moved " + notesText(numbers) + " of " + target.name + " to " +
         formatPosition(parsePosition(words[5], bars), bars) +
         (key ? ", key " + std::to_string(*key) : std::string()) + '\n';
}

std::string noteResize(Workspace& project, const Words& words) {
  expect(words, 6, 6, kNoteResizeUsage);
  const auto target = noteTarget(project, words);
  const auto numbers = parseNoteNumbers(words[4], target.view.notes.size(), target.name);
  int sign = 0;
  const auto beats = parseBeats(words[5], true, &sign);
  resizeNotes(project, target.track, target.clip, numbers, sign < 0 ? -beats : beats,
              sign != 0);
  return "resized " + notesText(numbers) + " of " + target.name + '\n';
}

std::string noteVelocity(Workspace& project, const Words& words) {
  expect(words, 6, 6, kNoteVelocityUsage);
  const auto target = noteTarget(project, words);
  const auto numbers = parseNoteNumbers(words[4], target.view.notes.size(), target.name);
  const auto velocity = parseInRange(words[5], 1, 127, "velocity");
  setNoteVelocity(project, target.track, target.clip, numbers, velocity);
  return "set velocity " + std::to_string(velocity) + " on " + notesText(numbers) +
         " of " + target.name + '\n';
}

std::string noteRemove(Workspace& project, const Words& words) {
  expect(words, 5, 5, kNoteRemoveUsage);
  const auto target = noteTarget(project, words);
  const auto numbers = parseNoteNumbers(words[4], target.view.notes.size(), target.name);
  removeNotes(project, target.track, target.clip, numbers);
  return "removed " + notesText(numbers) + " from " + target.name + '\n';
}

// --- a clip's controllers (ControllerCommands.h) ---------------------------------

std::string controllersList(const Workspace& project, const ViewData& view,
                            const Words& words) {
  expect(words, 3, 4, kControllersUsage);
  const auto track = findTrack(project, words[1]);
  const auto clip = findClip(project, track, words[2]);
  return controllersView(clipView(view, track, clip), barsOf(view),
                         words.size() == 4 ? words[3] : std::string());
}

// The clip is found as for a note command, once the words are known to name one.
std::string controllerEdit(Workspace& project, const Words& words) {
  checkControllerWords(words);
  const auto target = noteTarget(project, words);
  return runController(project, {target.track, target.clip, target.view, target.name},
                       words);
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
    // A tempo typed by hand overrides the tempo lane, as a hand on a control does.
    overrideTempoLane(project);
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

// What Play must stop for. new and open replace the project the Engine is
// running, and bounce runs the same nodes at another rate: stopped, each halts
// the Engine first. Every other command runs while the Engine runs, between two
// blocks (docs/daw.md, "Editing while playing").
bool stopsFirst(const std::string& command) {
  return command == "new" || command == "open" || command == "bounce";
}

// Whether the word may be a gesture's key: letters, digits, '.', '-', '_'.
bool isKey(const std::string& word) {
  return !word.empty() && std::all_of(word.begin(), word.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '.' || c == '-' || c == '_';
  });
}

// The line from its third word on, for a line whose first two words are
// "gesture" and its key as typed: what the gesture's batch is labelled.
std::string afterGesture(const std::string& line, const Words& words) {
  constexpr char kSpace[] = " \t\r\n";
  std::size_t at = line.find_first_not_of(kSpace);
  for (std::size_t i = 0; i < 2; ++i) {
    const auto end = std::min(line.find_first_of(kSpace, at), line.size());
    if (line.compare(at, end - at, words[i]) != 0)
      throw std::invalid_argument(std::string("usage: ") + kGestureUsage);
    at = line.find_first_not_of(kSpace, end);
  }
  return line.substr(at);
}

// While playing, the loop node is told the beat too, so the views read it at
// once, as they read a seek while stopped from the timer. A block already
// running may still end on the beat heard before the seek; the next one, which
// takes the seek, publishes the new beat.
std::string seek(Workspace& project, const Words& words, bool playing) {
  expect(words, 2, 2, "seek <position>");
  const auto bars = barsOf(project);
  const auto beat = parsePosition(words[1], bars);
  const auto place = transport(project, "seek");
  timerAt(project, place).setPosition(beat);
  if (auto* loop = loopAt(project, place); loop && playing) loop->setPosition(beat);
  return "at bar " + formatPosition(beat, bars) + '\n';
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
  auto view = readView(project_, playback_.playing(), pathOf(file_));
  // The beat the device plays now, behind the beat made by its queue and the
  // main output's path latency, also while it plays out the song after Stop.
  if (const auto heard = playback_.heard(); heard && view.transport.position)
    view.transport.position = *heard;
  if (view.transport.playing) {
    const auto levels = meters_.read();
    view.transport.level = levels.song;
    for (const auto& meter : levels.tracks)
      view.transport.levels.push_back({meter.track, meter.level});
  }
  return view;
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
  // quit while playing: the sound stops, and the device closes, before the
  // prompt ends. Otherwise the Engine runs whenever the device is open, which
  // it may have done on its own thread since the last command.
  if (quitting_) playback_.close();
  else playback_.runIfOpen(project_);
  return said;
}

std::string Session::play(const Words& words) {
  expect(words, 1, 1, "play");
  if (playback_.playing()) return "already playing\n";
  // What is wrong comes first, so a silent track cannot be missed.
  auto said = problemLines(view());
  // Found here, on the session's thread, and again after each command while
  // playing (findMeters); read on the play loop's own thread, between its
  // blocks.
  meters_.clear();
  meters_.find(project_);
  const auto from = playback_.start(project_, [this] { meters_.take(); });
  return said + "playing from bar " + formatPosition(from, barsOf(project_)) + '\n';
}

std::string Session::stop(const Words& words) {
  expect(words, 1, 1, "stop");
  playback_.stop();
  return "stopped at bar " +
         formatPosition(timer(project_, "stop").position(), barsOf(project_)) + '\n';
}

// The sound device's one setting, the session's and not the project's: it is
// not saved, and changes nothing undo takes back (docs/daw.md, "The sound
// device").
std::string Session::device(const Words& words) {
  if (words.size() == 3 && words[1] == "always-on" &&
      (words[2] == "on" || words[2] == "off"))
    playback_.setAlwaysOn(words[2] == "on");
  else if (words.size() != 1)
    throw std::invalid_argument(std::string("usage: ") + kDeviceUsage);
  const auto state = playback_.device();
  std::string said = playback_.alwaysOn() ? "sound device always on, "
                                          : "sound device opens at play, ";
  said += state.open ? "open" : "closed";
  if (!state.open && !state.failure.empty()) said += ": " + state.failure;
  return said + '\n';
}

std::string Session::audition(const Words& words, const std::string& label,
                              const std::string& mergeKey) {
  expect(words, 3, 4, kAuditionUsage);
  const auto track = findTrack(project_, words[1]);
  const auto key = parseInRange(words[2], 0, 127, "key");
  const auto velocity =
      words.size() == 4 ? parseInRange(words[3], 1, 127, "velocity") : 100;
  const auto name = nameOf(project_, {}, track);
  // The key goes through the running Engine into the track's own instrument,
  // stopped or playing, between two blocks. The device is opened first, so a
  // session without one changes nothing.
  playback_.wake(project_, "audition");
  if (!liveNotesOf(project_, track)) {
    // A project saved before tracks had live notes gains them now, on every
    // track, as this line's step of undo, as strips are gained at the first
    // mixer command: until then it saves the bytes it was opened with.
    const auto held = playback_.hold();
    project_.beginBatch(label, mergeKey);
    try {
      ensureLiveNotes(project_);
      if (!liveNotesOf(project_, track))
        throw std::invalid_argument("audition: " + name +
                                    ": the track has no live notes");
      playback_.follow(project_);
      project_.commitBatch();
    } catch (...) {
      rollBack();
      playback_.settle(project_);
      throw;
    }
    findMeters();
  }
  auto* notes = liveNotesOf(project_, track);
  const auto held = playback_.hold();
  auditionKey(*notes, static_cast<std::uint8_t>(key),
              static_cast<std::uint8_t>(velocity));
  return "sounded key " + std::to_string(key) + " on " + name + '\n';
}

std::string Session::command(const std::string& line) {
  failed_ = false;
  // A notice arms its command for the very next line that is not blank only.
  const auto armed = std::exchange(pending_, {});
  try {
    auto words = split(line);
    if (words.empty()) {
      pending_ = armed;
      return {};
    }
    // "gesture <key> <command>": the command, whose batch carries the key, so a
    // run of them from one gesture is one step of undo (Workspace.h).
    auto label = labelOf(line);
    std::string mergeKey;
    if (words[0] == "gesture") {
      if (words.size() < 3 || !isKey(words[1]))
        throw std::invalid_argument(std::string("usage: ") + kGestureUsage);
      label = labelOf(afterGesture(line, words));
      mergeKey = words[1];
      words.erase(words.begin(), words.begin() + 2);
      for (const char* whole : {"new", "open", "save", "quit", "undo", "redo", "gesture"})
        if (words[0] == whole)
          throw std::invalid_argument("gesture: " + words[0] + " is not one step");
    }
    const auto& command = words[0];
    if (playback_.playing() && stopsFirst(command))
      throw std::invalid_argument("stop before editing");
    if (command == "new" || command == "open" || command == "save" || command == "quit")
      return projectCommand(words, armed);
    // audition changes nothing but in a project saved before live notes: no
    // batch but for that.
    if (command == "audition") return audition(words, label, mergeKey);
    const bool walks = command == "undo" || command == "redo";
    // What the command reads and builds apart from the project comes first,
    // so the play loop is held for the change alone.
    const auto edit = walks ? Edit() : planned(project_, words);
    // From here the play loop stands between two blocks. With no Engine
    // running, the lock is free and following does nothing.
    const auto held = playback_.hold();
    // Whatever the command does, the play loop gets the meters of the project
    // it leaves before it runs again.
    const struct MetersFound {
      Session& session;
      ~MetersFound() { session.findMeters(); }
    } found{*this};
    if (walks) return walk(words);
    // Every other command is one batch of the journal: it commits whole, or
    // its rollback leaves the project as it was. One that changes nothing
    // makes no step of undo.
    project_.beginBatch(label, mergeKey);
    try {
      auto reply = edit ? edit() : batched(words);
      // A structural edit the play loop cannot follow fails like any other
      // and is taken back with the batch.
      playback_.follow(project_);
      project_.commitBatch();
      return reply;
    } catch (...) {
      rollBack();
      playback_.settle(project_);
      throw;
    }
  } catch (const std::exception& error) {
    failed_ = true;
    return std::string("error: ") + error.what() + '\n';
  }
}

void Session::findMeters() noexcept {
  if (!playback_.playing()) return;
  try {
    meters_.find(project_);
  } catch (...) {
    meters_.clear(); // no levels, rather than a meter that may be gone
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
  try {
    playback_.follow(project_);
  } catch (...) {
    // The play loop cannot run the project as this step left it: the step
    // is walked back, as a failed command's batch is rolled back.
    if (back) project_.redo();
    else project_.undo();
    playback_.settle(project_);
    throw;
  }
  report_ = true;
  return (back ? "undid " : "redid ") + *label + '\n';
}

std::string Session::batched(const Words& words) {
  const auto& command = words[0];
  const auto sub = words.size() > 1 ? words[1] : std::string();
  if (command == "tempo") return tempo(project_, words);
  if (command == "track") {
    if (sub == "rename") return trackRename(project_, words);
    if (sub == "move") return trackMove(project_, words);
    if (sub == "remove") return trackRemove(project_, words);
    if (isMixerCommand(words)) return trackMixer(project_, words);
    throw std::invalid_argument(std::string("usage: ") + kTrackUsage);
  }
  if (command == "clip") {
    if (sub == "new") return clipNew(project_, words);
    if (sub == "move") return clipMove(project_, words);
    if (sub == "rename") return clipRename(project_, words);
    if (sub == "copy") return clipCopy(project_, words);
    if (sub == "split") return clipSplit(project_, words);
    if (sub == "trim") return clipTrim(project_, words);
    if (sub == "remove") return clipRemove(project_, words);
    throw std::invalid_argument(std::string("usage: ") + kClipUsage);
  }
  if (command == "note") {
    if (sub == "add") return noteAdd(project_, words);
    if (sub == "move") return noteMove(project_, words);
    if (sub == "resize") return noteResize(project_, words);
    if (sub == "velocity") return noteVelocity(project_, words);
    if (sub == "remove") return noteRemove(project_, words);
    throw std::invalid_argument(std::string("usage: ") + kNoteUsage);
  }
  if (command == "notes") return notesList(project_, view(), words);
  const auto finder = [this](const std::string& word) {
    return findTrack(project_, word);
  };
  if (command == "controls") return listControls(view(), words, finder);
  if (command == "set") return setCommand(project_, words, finder);
  if (command == "lane") return laneCommand(project_, words, finder);
  if (command == "points") return listPoints(project_, view(), words, finder);
  if (command == "point") return pointCommand(project_, words, finder);
  if (command == "controllers") return controllersList(project_, view(), words);
  if (command == "controller") return controllerEdit(project_, words);
  if (command == "mod") return modCommand(project_, words, finder);
  if (command == "tracks") {
    expect(words, 1, 1, "tracks");
    return tracksView(view());
  }
  if (command == "arrangement") {
    expect(words, 1, 1, "arrangement");
    return arrangementView(view());
  }
  if (command == "mixer") {
    expect(words, 1, 1, "mixer");
    return mixerView(view());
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
  if (command == "seek") {
    auto reply = seek(project_, words, playback_.playing());
    playback_.afterSeek();
    return reply;
  }
  if (command == "loop") {
    runLoop(project_, words);
    return loopView(view());
  }
  if (command == "signature") {
    runSignature(project_, words);
    return signatureView(view());
  }
  if (command == "status") {
    expect(words, 1, 1, "status");
    return statusView(view());
  }
  if (command == "device") return device(words);
  if (command == "bounce") {
    // The Engine runs the nodes the bounce renders: it goes first, and what it
    // rang with it.
    if (words.size() == 2) playback_.halt();
    return problemLines(view()) + bounce(project_, words, options_.blockFrames);
  }
  if (command == "help") return help(words);
  throw std::invalid_argument("unknown command: " + command);
}

} // namespace modular::daw
