#include "Notes.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>

#include "Edits.h"
#include "modular/Supernode.h"

namespace modular::daw {
namespace {

using nodes::ClipNode;
using nodes::MidiMsg;
using Entry = ClipNode::Entry;

ClipNode& requireClip(Workspace& project, NodeId track, NodeId clip) {
  auto* supernode = dynamic_cast<Supernode*>(&project.graph().node(track));
  if (!supernode) throw std::invalid_argument("track: not a supernode");
  auto* found = dynamic_cast<ClipNode*>(&supernode->inner().node(clip));
  if (!found) throw std::invalid_argument("clip: not a clip node");
  return *found;
}

// A note as read, with the entries it was read from.
struct Found {
  Note note;
  std::size_t on = 0;
  std::optional<std::size_t> off;
};

// Every note of the clip, in number order, and how many messages are no part
// of one.
std::vector<Found> pairUp(const ClipNode& clip, std::size_t& others) {
  const auto& entries = clip.entries();
  std::vector<Found> found;
  // The note-ons still waiting for a note-off, oldest first, by channel and key.
  std::map<int, std::deque<std::size_t>> waiting;
  std::size_t paired = 0;
  for (std::size_t i = 0; i < entries.size(); ++i) {
    const MidiMsg& message = entries[i].message;
    const int channel = message.status & 15;
    const int which = channel * 128 + message.data1;
    if (message.isNoteOn()) {
      waiting[which].push_back(found.size());
      found.push_back({{entries[i].beat, 0.0, message.data1, message.data2,
                        static_cast<std::uint8_t>(channel + 1)},
                       i,
                       std::nullopt});
      ++paired;
    } else if (message.isNoteOff()) {
      const auto queue = waiting.find(which);
      if (queue == waiting.end() || queue->second.empty()) continue;
      auto& note = found[queue->second.front()];
      queue->second.pop_front();
      note.off = i;
      note.note.length = entries[i].beat - note.note.start;
      ++paired;
    }
  }
  const double end = contentEnd(clip);
  for (auto& each : found)
    if (!each.off) each.note.length = std::max(0.0, end - each.note.start);
  std::stable_sort(found.begin(), found.end(), [](const Found& a, const Found& b) {
    if (a.note.start != b.note.start) return a.note.start < b.note.start;
    return a.note.key < b.note.key;
  });
  others = entries.size() - paired;
  return found;
}

std::vector<Found> pairUp(const ClipNode& clip) {
  std::size_t others = 0;
  return pairUp(clip, others);
}

// The notes the numbers name, each checked.
std::vector<const Found*> named(const std::vector<Found>& notes,
                                std::span<const std::size_t> numbers) {
  if (numbers.empty()) throw std::invalid_argument("note: no note named");
  std::vector<const Found*> picked;
  std::vector<bool> seen(notes.size());
  for (const auto number : numbers) {
    if (number < 1 || number > notes.size())
      throw std::invalid_argument("note: no note " + std::to_string(number));
    if (seen[number - 1])
      throw std::invalid_argument("note: note " + std::to_string(number) +
                                  " is named twice");
    seen[number - 1] = true;
    picked.push_back(&notes[number - 1]);
  }
  return picked;
}

void checkKey(int key) {
  if (key < 0 || key > 127)
    throw std::invalid_argument("note: a key must be from 0 to 127");
}

void checkVelocity(int velocity) {
  if (velocity < 1 || velocity > 127)
    throw std::invalid_argument("note: a velocity must be from 1 to 127");
}

// A note that can be written: in the content, more than zero beats long.
void checkWritable(const Note& note) {
  if (!std::isfinite(note.start) || note.start < 0)
    throw std::invalid_argument("note: a note must start where the clip's content "
                                "begins or later");
  if (!std::isfinite(note.length) || !(note.length > 0) ||
      !(note.start + note.length > note.start) ||
      !std::isfinite(note.start + note.length))
    throw std::invalid_argument("note: a length must be more than 0 beats");
  checkKey(note.key);
  checkVelocity(note.velocity);
  if (note.channel < 1 || note.channel > 16)
    throw std::invalid_argument("note: a channel must be from 1 to 16");
}

// A written note may not overlap another of its channel and key, whether the
// other is written too or stays: their messages would pair otherwise, oldest
// first, and read back as other notes than the ones written.
void checkApart(const std::vector<Found>& notes, const std::vector<const Found*>& edited,
                const std::vector<Note>& written) {
  const auto overlap = [](const Note& a, const Note& b) {
    return a.channel == b.channel && a.key == b.key && a.start < b.start + b.length &&
           b.start < a.start + a.length;
  };
  const auto refuse = [] {
    throw std::invalid_argument(
        "note: a note may not overlap another of its key and channel");
  };
  for (std::size_t i = 0; i < written.size(); ++i) {
    for (const auto& other : notes)
      if (std::find(edited.begin(), edited.end(), &other) == edited.end() &&
          overlap(written[i], other.note))
        refuse();
    for (std::size_t j = 0; j < i; ++j)
      if (overlap(written[i], written[j])) refuse();
  }
}

// A note-on goes after every message at its beat and a note-off before every
// one, so a note ending where another of its key starts is read apart from it.
void insertOn(std::vector<Entry>& entries, const Entry& entry) {
  const auto at = std::upper_bound(
      entries.begin(), entries.end(), entry.beat,
      [](double beat, const Entry& each) { return beat < each.beat; });
  entries.insert(at, entry);
}

void insertOff(std::vector<Entry>& entries, const Entry& entry) {
  const auto at = std::lower_bound(
      entries.begin(), entries.end(), entry.beat,
      [](const Entry& each, double beat) { return each.beat < beat; });
  entries.insert(at, entry);
}

MidiMsg noteOn(const Note& note) {
  return {static_cast<std::uint8_t>(0x90 | (note.channel - 1)), note.key, note.velocity};
}

MidiMsg noteOff(const Note& note) {
  return {static_cast<std::uint8_t>(0x80 | (note.channel - 1)), note.key, 0};
}

// The entries but those at `dropped`, in their order.
std::vector<Entry> without(const std::vector<Entry>& entries,
                           const std::vector<std::size_t>& dropped) {
  std::vector<bool> drop(entries.size());
  for (const auto index : dropped) drop[index] = true;
  std::vector<Entry> kept;
  for (std::size_t i = 0; i < entries.size(); ++i)
    if (!drop[i]) kept.push_back(entries[i]);
  return kept;
}

bool sameEntries(const std::vector<Entry>& a, const std::vector<Entry>& b) {
  return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                    [](const Entry& x, const Entry& y) {
                      return x.beat == y.beat && x.message.status == y.message.status &&
                             x.message.data1 == y.message.data1 &&
                             x.message.data2 == y.message.data2;
                    });
}

// Writes the clip's content as one setting change, and extends its window
// when the window ended at the content's end and the content now ends later.
void write(Workspace& project, NodeId track, NodeId clip, std::vector<Entry> entries) {
  const auto& node = requireClip(project, track, clip);
  const auto& old = node.entries();
  if (sameEntries(entries, old)) return; // no change, so no step of undo
  const double windowEnd = node.offset() + node.length();
  const bool follows = old.empty() || windowEnd >= old.back().beat;
  const double last = entries.empty() ? 0.0 : entries.back().beat;
  const auto setEntries = [](std::vector<Entry> content) -> SettingStep {
    return [content = std::move(content)](Graph& graph, NodeId id) {
      static_cast<ClipNode&>(graph.node(id)).setEntries(content);
    };
  };
  project.changeSetting({track}, clip, setEntries(std::move(entries)), setEntries(old));
  if (follows && last > windowEnd)
    setClipWindow(project, track, clip, node.start(), last - node.offset(),
                  node.offset());
}

} // namespace

double contentEnd(const ClipNode& clip) {
  const double windowEnd = clip.offset() + clip.length();
  return clip.entries().empty() ? windowEnd
                                : std::max(windowEnd, clip.entries().back().beat);
}

ClipNotes readNotes(const ClipNode& clip) {
  ClipNotes read;
  for (const auto& each : pairUp(clip, read.others)) read.notes.push_back(each.note);
  return read;
}

void addNote(Workspace& project, NodeId track, NodeId clip, const Note& note) {
  checkWritable(note);
  const auto& node = requireClip(project, track, clip);
  checkApart(pairUp(node), {}, {note});
  auto entries = node.entries();
  insertOn(entries, {note.start, noteOn(note)});
  insertOff(entries, {note.start + note.length, noteOff(note)});
  write(project, track, clip, std::move(entries));
}

void moveNotes(Workspace& project, NodeId track, NodeId clip,
               std::span<const std::size_t> numbers, double start,
               std::optional<int> key) {
  const auto& node = requireClip(project, track, clip);
  const auto notes = pairUp(node);
  const auto picked = named(notes, numbers);
  // The first by number leads; the others keep their distance from it.
  const auto& lead = notes[*std::min_element(numbers.begin(), numbers.end()) - 1];
  if (key) checkKey(*key);
  std::vector<std::size_t> dropped;
  std::vector<std::pair<Entry, Entry>> placed;
  std::vector<Note> written;
  for (const auto* each : picked) {
    Note moved = each->note;
    moved.start = start + (each->note.start - lead.note.start);
    const int newKey = key ? *key + (each->note.key - lead.note.key) : each->note.key;
    checkKey(newKey);
    moved.key = static_cast<std::uint8_t>(newKey);
    checkWritable(moved);
    // Its own messages, at the new key: a release velocity stays.
    MidiMsg on = node.entries()[each->on].message;
    on.data1 = moved.key;
    MidiMsg off = each->off ? node.entries()[*each->off].message : noteOff(moved);
    off.data1 = moved.key;
    dropped.push_back(each->on);
    if (each->off) dropped.push_back(*each->off);
    placed.push_back({{moved.start, on}, {moved.start + moved.length, off}});
    written.push_back(moved);
  }
  checkApart(notes, picked, written);
  auto entries = without(node.entries(), dropped);
  for (const auto& [on, off] : placed) {
    insertOn(entries, on);
    insertOff(entries, off);
  }
  write(project, track, clip, std::move(entries));
}

void resizeNotes(Workspace& project, NodeId track, NodeId clip,
                 std::span<const std::size_t> numbers, double length, bool change) {
  const auto& node = requireClip(project, track, clip);
  const auto notes = pairUp(node);
  const auto picked = named(notes, numbers);
  std::vector<std::size_t> dropped;
  std::vector<Entry> offs;
  std::vector<Note> written;
  for (const auto* each : picked) {
    Note resized = each->note;
    resized.length = change ? each->note.length + length : length;
    checkWritable(resized);
    MidiMsg off = each->off ? node.entries()[*each->off].message : noteOff(resized);
    if (each->off) dropped.push_back(*each->off);
    offs.push_back({resized.start + resized.length, off});
    written.push_back(resized);
  }
  checkApart(notes, picked, written);
  auto entries = without(node.entries(), dropped);
  for (const auto& off : offs) insertOff(entries, off);
  write(project, track, clip, std::move(entries));
}

void setNoteVelocity(Workspace& project, NodeId track, NodeId clip,
                     std::span<const std::size_t> numbers, int velocity) {
  checkVelocity(velocity);
  const auto& node = requireClip(project, track, clip);
  const auto notes = pairUp(node);
  auto entries = node.entries();
  for (const auto* each : named(notes, numbers))
    entries[each->on].message.data2 = static_cast<std::uint8_t>(velocity);
  write(project, track, clip, std::move(entries));
}

void removeNotes(Workspace& project, NodeId track, NodeId clip,
                 std::span<const std::size_t> numbers) {
  const auto& node = requireClip(project, track, clip);
  const auto notes = pairUp(node);
  std::vector<std::size_t> dropped;
  for (const auto* each : named(notes, numbers)) {
    dropped.push_back(each->on);
    if (each->off) dropped.push_back(*each->off);
  }
  write(project, track, clip, without(node.entries(), dropped));
}

} // namespace modular::daw
