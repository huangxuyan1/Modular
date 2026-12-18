#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include "modular/Graph.h"
#include "modular/Node.h"
#include "Line.h"
#include "MidiFile.h"
#include "Payloads.h"

// Nodes that know musical time: a timeline measured in beats and a tempo. A
// timer node is a project's transport; clip nodes follow it and send MIDI. The
// kernel knows neither word, and the medium-neutral nodes in BasicNodes.h do
// not either, so a graph with no timeline has no reason to include this file.
//
// The wire between them carries anchors (TransportAnchor, Payloads.h) and
// nothing else. A follower turns a beat b into a stream frame from the last
// anchor alone:
//
//   frame = F + round((b - B) * frames per beat)
//
// where the anchor arrived at frame F saying "beat B, tempo T". Nothing is
// added up block by block, so the result does not depend on block size.

namespace modular::nodes {

inline double framesPerBeat(double sampleRate, double tempo) {
  return sampleRate * 60.0 / tempo;
}

// A time signature change: from `beat` on, bars of `numerator` notes of
// 1/`denominator`. A beat stays a quarter note (ADR-0006), so a bar is
// numerator × 4 / denominator beats: 3 for 6/8, 3.5 for 7/8.
struct TimeSignature {
  double beat = 0.0;
  std::uint32_t numerator = 4;
  std::uint32_t denominator = 4;

  constexpr double barBeats() const { return numerator * 4.0 / denominator; }
  bool operator==(const TimeSignature&) const = default;
};

// Whether a numerator and a denominator make a time signature: a numerator
// from 1 to 64 and a denominator of 1, 2, 4, 8, 16 or 32.
inline bool isTimeSignature(std::uint32_t numerator, std::uint32_t denominator) {
  return numerator >= 1 && numerator <= 64 && denominator >= 1 && denominator <= 32 &&
         (denominator & (denominator - 1)) == 0;
}

// Throws std::invalid_argument unless `signatures` is a list of time signature
// changes: the first at beat 0; every numerator from 1 to 64 and denominator
// 1, 2, 4, 8, 16 or 32; every beat a whole number of 32nd notes, which every
// bar line is, below 2^50 beats, where 32nd notes stop being exact doubles;
// and the beats in order, one change to a beat. A change need not fall on a
// bar line of the one before it: an earlier change edited later may leave a
// short bar before it.
inline void checkTimeSignatures(const std::vector<TimeSignature>& signatures) {
  if (signatures.empty() || signatures.front().beat != 0.0)
    throw std::invalid_argument("timer: the first time signature must be at beat 0");
  constexpr double kLatestBeat = 1125899906842624.0; // 2^50
  double previous = -1.0;
  for (const auto& signature : signatures) {
    if (!isTimeSignature(signature.numerator, signature.denominator))
      throw std::invalid_argument("timer: a time signature is a numerator from 1 to 64 "
                                  "over a denominator of 1, 2, 4, 8, 16 or 32");
    const double thirtySeconds = signature.beat * 8.0;
    if (!(signature.beat >= 0.0 && signature.beat < kLatestBeat) ||
        thirtySeconds != std::floor(thirtySeconds))
      throw std::invalid_argument(
          "timer: a time signature starts on a whole 32nd note, from beat 0");
    if (!(signature.beat > previous))
      throw std::invalid_argument(
          "timer: time signatures are in order of beat, one to a beat");
    previous = signature.beat;
  }
}

// The transport: holds the timeline position in beats and the tempo, and sends
// an anchor when either is changed or playback starts or stops.
//
// play(), stop(), setPosition(), setTempo() and announce() are safe beside
// process(), as ManualTriggerNode::press() is. They set what is wanted; the
// next block compares that with what is running and sends at most one anchor,
// at its first frame. So calls made together coalesce: play then stop sends
// nothing, and a seek made with a tempo change is one play-from anchor.
//
// Each anchor says the time too (TransportAnchor::seconds): a play-from the
// time from beat 0 to its beat at the tempo, beat times frames per beat over
// the sample rate, and any other anchor that time counted on by the frames
// since the last play-from.
//
// The position is where the user is. It survives Stop and a rebuilt Engine,
// and so does a wanted Play. The tempo is authored data, and so are the time
// signatures it holds for the app's bars, which change nothing it sends.
class TimerNode : public Node {
public:
  explicit TimerNode(Graph& graph, double tempo = 120.0)
      : Node(graph), tempo_(checkedTempo(tempo)) {
    transport_ = addOutput(PortType::event(subtype::Transport), "transport");
  }

  PortId transport() const { return transport_; }

  void play() noexcept { playing_.store(true); }
  void stop() noexcept { playing_.store(false); }
  bool playing() const noexcept { return playing_.load(); }

  // Moves the timeline. While playing, the next block sends a play-from anchor.
  void setPosition(double beat) {
    if (!std::isfinite(beat) || beat < 0)
      throw std::invalid_argument("timer: position must be a finite beat, zero or later");
    seek_.store(beat);
  }
  // The beat reached at the end of the last block, or the beat last set.
  double position() const noexcept {
    const double seek = seek_.load();
    return std::isnan(seek) ? position_.load() : seek;
  }

  // Beats per minute. While playing, the next block sends a tempo anchor from
  // the beat reached, so the timeline does not jump.
  void setTempo(double tempo) { tempo_.store(checkedTempo(tempo)); }
  double tempo() const noexcept { return tempo_.load(); }

  // The time signatures, a list checkTimeSignatures takes: 4/4 from beat 0
  // until set. Authored data, saved; nothing the timer sends depends on them,
  // so process() never reads them, and they are set and read on the app's side
  // only. A list refused throws and leaves the one held.
  void setSignatures(std::vector<TimeSignature> signatures) {
    checkTimeSignatures(signatures);
    signatures_ = std::move(signatures);
  }
  const std::vector<TimeSignature>& signatures() const noexcept { return signatures_; }

  // Says where the timeline is again, for a follower that joined late: a node
  // added while this one plays (ADR-0011). While playing, the next block sends
  // a place anchor at the beat reached, after a tempo anchor if it sends one;
  // a play-from or a stop says as much and no place is sent. The timer's own
  // anchor does not move, so every follower already running keeps its frames
  // to the last bit.
  void announce() noexcept { announce_.store(true); }

  void prepare(const PrepareInfo& info) override {
    if (!std::isfinite(info.sampleRate) || info.sampleRate <= 0)
      throw std::invalid_argument("timer: invalid sample rate");
    sample_rate_ = info.sampleRate;
    running_ = false; // a new Engine is a new stream: the first block anchors it
  }

  void process(ProcessContext& ctx) override {
    if (ctx.numFrames() == 0) return;
    const std::uint64_t now = ctx.blockStartFrame();
    const double tempo = tempo_.load();
    const bool wanted = playing_.load();
    // Take a waiting seek. The position is stored before the seek is cleared,
    // so position() never reads the beat from before it. A seek that arrives
    // in between stays for the next block.
    double seek = seek_.load();
    const bool sought = !std::isnan(seek);
    if (sought) {
      position_.store(seek);
      seek_.compare_exchange_strong(seek, kNoSeek);
    }

    const bool announce = announce_.exchange(false);

    double beat = running_ ? beatAt(now) : position_.load();
    EventBuffer& out = ctx.eventsOut(transport_);
    const auto send = [&](TransportAnchor::Kind kind) {
      if (kind == TransportAnchor::Kind::PlayFrom) {
        clock_frame_ = now;
        clock_seconds_ = beat * framesPerBeat(sample_rate_, tempo) / sample_rate_;
      }
      out.push(Event::make(0, TransportAnchor{kind, beat, tempo, secondsAt(now)}));
      anchor_frame_ = now;
      anchor_beat_ = beat;
      anchor_tempo_ = tempo;
    };

    if (running_ && !wanted) {
      send(TransportAnchor::Kind::Stop); // at the beat reached, before any seek
      running_ = false;
    }
    if (sought) beat = position_.load();
    if (wanted && (!running_ || sought)) {
      send(TransportAnchor::Kind::PlayFrom);
      running_ = true;
    } else {
      if (wanted && tempo != anchor_tempo_) send(TransportAnchor::Kind::Tempo);
      // A tempo anchor starts nobody, so the place follows it. The timer's
      // own anchor stays where it is.
      if (announce && running_)
        out.push(Event::make(0, TransportAnchor{TransportAnchor::Kind::Place, beat, tempo,
                                                secondsAt(now)}));
    }
    position_.store(running_ ? beatAt(now + ctx.numFrames()) : beat);
  }

private:
  static double checkedTempo(double tempo) {
    if (!std::isfinite(tempo) || tempo <= 0)
      throw std::invalid_argument("timer: tempo must be finite and positive");
    return tempo;
  }

  // Straight from the anchor, never from the block before.
  double beatAt(std::uint64_t frame) const {
    return anchor_beat_ + static_cast<double>(frame - anchor_frame_) /
                              framesPerBeat(sample_rate_, anchor_tempo_);
  }
  // The time at a frame, from the last play-from.
  double secondsAt(std::uint64_t frame) const {
    return clock_seconds_ + static_cast<double>(frame - clock_frame_) / sample_rate_;
  }

  static constexpr double kNoSeek = std::numeric_limits<double>::quiet_NaN();

  PortId transport_ = kNoPort;
  // Set beside process(): what the app wants.
  std::atomic<double> tempo_;
  std::atomic<double> seek_{kNoSeek}; // a position waiting for the next block
  std::atomic<bool> playing_{false};
  std::atomic<bool> announce_{false}; // a place anchor is wanted
  std::vector<TimeSignature> signatures_{TimeSignature{}};
  // Written by process() and kept across Engines.
  std::atomic<double> position_{0.0};
  // The last anchor sent, while running.
  double sample_rate_ = 48000.0;
  bool running_ = false;
  std::uint64_t anchor_frame_ = 0;
  double anchor_beat_ = 0.0;
  double anchor_tempo_ = 0.0;
  // The last play-from's frame and time.
  std::uint64_t clock_frame_ = 0;
  double clock_seconds_ = 0.0;
};

// MIDI on a timeline. A clip keeps its messages in beats, each at a beat
// counted from the start of its content, and plays a window of them: from
// its offset into the content, for its length, placed at its start on the
// timeline. A message at content beat b is due at timeline beat
//
//   start + b - offset
//
// The clip never knows a tempo: it follows the anchors on its transport input.
//
// - the window: a message before the offset is not sent on its beat, so a
//   note begun before the window is not sounded; the controllers set there
//   are chased at its start (below). At the window's end, the messages there
//   are sent but a note-on, and then every note still held is released.
//   Messages past the end are not sent. Trimming moves an edge of the window
//   and keeps every message.
// - play from: release what is held, then send the messages at or after the
//   anchor's beat. A note that began earlier is not sounded.
// - tempo: messages before the anchor's beat leave under the old anchor and
//   the rest under the new one. The choice is by beat, not by frame, so none
//   is sent twice or lost, and held notes stay held.
// - stop: release what is held.
// - place: a clip that follows nothing starts as at a play-from, with nothing
//   held to release. One that follows keeps its anchor, and so its frames.
// - the chase: a clip that starts playing from a beat inside its window, at a
//   play-from or a place, first sends on the anchor's frame the last message
//   of each controller and channel its content sets before that beat, in the
//   content's order: a control change by its number, the pitch bend and the
//   channel pressure. So a passage reached by Play, a seek or a loop's wrap
//   hears what is set before it. The content before the window counts: a
//   clip trimmed at its start, or the second half of a split, keeps the
//   values set there in force at its start, and sends them on reaching that
//   start too, on its frame and before the messages there. A window that has
//   ended sends nothing; one not yet begun sends at its start. With no
//   content before the beat nothing is sent: a clip played from its start,
//   untrimmed, sends nothing more.
//
// A clip is edited between blocks, as every node is. One whose start, window
// or content changed while it follows finds its place from its anchor at its
// next block: it
// releases what it holds and goes on with the entries not yet due, so no note
// that began earlier is sounded and none is sent twice (ADR-0011).
//
// Held notes are counted per channel and key, so two of one key are both
// released, and a note-off with nothing to release is not sent.
class ClipNode : public Node {
public:
  struct Entry {
    double beat; // from the clip's start
    MidiMsg message;
  };

  ClipNode(Graph& graph, double start, double length, std::vector<Entry> entries,
           double offset = 0.0)
      : Node(graph), entries_(checkedEntries(std::move(entries))) {
    sizeChase();
    setWindow(start, length, offset);
    transport_ = addInput(PortType::event(subtype::Transport), "transport");
    midi_ = addOutput(PortType::event(subtype::Midi), "midi");
  }

  // A clip of a parsed MIDI file: each message at its beat, simultaneous ones
  // in the file's order, and the whole file as the window: the file's end is
  // the length and the offset is zero. The file's own
  // tempo is ignored; the clip plays at its timer's. The messages are copied,
  // so the file is not needed afterwards. Building a clip needs only the
  // header: MidiFile's accessors are inline.
  ClipNode(Graph& graph, double start, const MidiFile& file)
      : ClipNode(graph, start, file.durationBeats(), entriesOf(file)) {}

  PortId transport() const { return transport_; }
  PortId midi() const { return midi_; }

  double start() const { return start_; }
  double length() const { return length_; }
  double offset() const { return offset_; }
  const std::vector<Entry>& entries() const { return entries_; }

  // Where on the timeline the clip sits. Set between blocks; a clip that
  // follows finds its place again at its next block (see above).
  void setStart(double beat) {
    start_ = checkedStart(beat);
    edited_ = true;
  }

  // The note-offs that would release what the clip holds now, in the order a
  // stop sends them. Read between blocks, by whoever takes the clip away
  // while it runs and has to end its notes for it.
  std::vector<MidiMsg> releases() const {
    std::vector<MidiMsg> messages;
    for (std::size_t channel = 0; channel < held_.size(); ++channel)
      for (std::size_t key = 0; key < held_[channel].size(); ++key)
        messages.insert(messages.end(), held_[channel][key], noteOff(channel, key));
    return messages;
  }

  // The window as a whole, set between blocks as setStart is. Throws,
  // changing nothing, unless each is finite beats, zero or more.
  void setWindow(double start, double length, double offset) {
    checkedStart(start);
    if (!std::isfinite(length) || length < 0)
      throw std::invalid_argument("clip: length must be finite beats, zero or more");
    if (!std::isfinite(offset) || offset < 0)
      throw std::invalid_argument("clip: offset must be finite beats, zero or more");
    start_ = start;
    length_ = length;
    offset_ = offset;
    edited_ = true;
  }

  // Replaces the content whole, set between blocks as setStart is: what a note
  // edit writes. A clip that follows finds its place in the new content at its
  // next block. Throws, changing nothing, for entries a new clip refuses.
  void setEntries(std::vector<Entry> entries) {
    entries_ = checkedEntries(std::move(entries));
    sizeChase();
    edited_ = true;
  }

  void prepare(const PrepareInfo& info) override {
    if (!std::isfinite(info.sampleRate) || info.sampleRate <= 0)
      throw std::invalid_argument("clip: invalid sample rate");
    sample_rate_ = info.sampleRate;
    following_ = false;
    edited_ = false;
    cursor_ = 0;
    ended_ = false;
    begun_ = false;
    held_ = {};
  }

  void process(ProcessContext& ctx) override {
    block_start_ = ctx.blockStartFrame();
    EventBuffer& out = ctx.eventsOut(midi_);

    // Edited since the last block: find the place again from the anchor. A
    // window whose end has passed has ended.
    if (std::exchange(edited_, false) && following_) {
      releaseHeld(out, 0);
      const double due = static_cast<double>(block_start_ - anchor_frame_);
      cursor_ = std::max(
          firstInWindow(),
          static_cast<std::size_t>(
              std::partition_point(entries_.begin(), entries_.end(),
                                   [&](const Entry& entry) {
                                     return framesAfterAnchor(entry.beat) < due;
                                   }) -
              entries_.begin()));
      ended_ = framesAfterAnchor(offset_ + length_) < due;
      begun_ = framesAfterAnchor(offset_) < due;
    }

    for (const Event& event : ctx.eventsIn(transport_)) {
      const auto anchor = event.as<TransportAnchor>();
      const std::uint64_t at = block_start_ + event.offset;
      // An anchor that names no usable beat and tempo cannot be followed.
      const bool usable = std::isfinite(anchor.beat) && std::isfinite(anchor.tempo) &&
                          anchor.tempo > 0;
      switch (anchor.kind) {
      case TransportAnchor::Kind::PlayFrom:
        if (!usable) break;
        emitDueBefore(out, at);
        releaseHeld(out, event.offset);
        startFrom(anchor.beat);
        follow(at, anchor);
        chase(out, event.offset);
        break;
      case TransportAnchor::Kind::Place:
        if (!usable || following_) break;
        startFrom(anchor.beat);
        follow(at, anchor);
        chase(out, event.offset);
        break;
      case TransportAnchor::Kind::Tempo:
        if (!usable || !following_) break;
        emitBeatsBefore(out, anchor.beat, at);
        follow(at, anchor);
        break;
      case TransportAnchor::Kind::Stop:
        emitDueBefore(out, at);
        releaseHeld(out, event.offset);
        following_ = false;
        break;
      }
    }
    emitDueBefore(out, block_start_ + ctx.numFrames());
  }

private:
  static std::vector<Entry> entriesOf(const MidiFile& file) {
    if (!file.hasBeats())
      throw std::invalid_argument("clip: the MIDI file has no beat positions");
    std::vector<Entry> entries;
    entries.reserve(file.entries().size());
    for (std::size_t i = 0; i < file.entries().size(); ++i)
      entries.push_back({file.beats()[i], file.entries()[i].message});
    return entries;
  }

  // Finite beats, zero or later, in order, each a MIDI channel message.
  static std::vector<Entry> checkedEntries(std::vector<Entry> entries) {
    double last = 0.0;
    for (const Entry& entry : entries) {
      if (!std::isfinite(entry.beat) || entry.beat < 0)
        throw std::invalid_argument(
            "clip: an entry's beat must be finite, zero or later");
      if (entry.beat < last)
        throw std::invalid_argument("clip: entries must be in beat order");
      if (!entry.message.isValidChannelMessage())
        throw std::invalid_argument("clip: not a MIDI channel message");
      last = entry.beat;
    }
    return entries;
  }

  static double checkedStart(double beat) {
    if (!std::isfinite(beat) || beat < 0)
      throw std::invalid_argument("clip: start must be a finite beat, zero or later");
    return beat;
  }

  void follow(std::uint64_t frame, const TransportAnchor& anchor) {
    anchor_frame_ = frame;
    anchor_beat_ = anchor.beat;
    frames_per_beat_ = framesPerBeat(sample_rate_, anchor.tempo);
    following_ = true;
  }

  // Where a clip that starts following at the timeline beat goes on from: the
  // first entry in the window at or after it, and whether the window's start
  // and end are already behind.
  void startFrom(double beat) {
    cursor_ = std::max(
        firstInWindow(),
        static_cast<std::size_t>(
            std::partition_point(entries_.begin(), entries_.end(),
                                 [&](const Entry& entry) {
                                   return timelineBeat(entry.beat) < beat;
                                 }) -
            entries_.begin()));
    ended_ = timelineBeat(offset_ + length_) < beat;
    begun_ = timelineBeat(offset_) <= beat;
  }

  static MidiMsg noteOff(std::size_t channel, std::size_t key) {
    return {static_cast<std::uint8_t>(0x80 | channel), static_cast<std::uint8_t>(key), 0};
  }

  // The timeline beat of a content beat. The one place the formula is
  // spelled; with no offset it is start + b, exactly.
  double timelineBeat(double contentBeat) const {
    return start_ + contentBeat - offset_;
  }

  // Frames after the anchor at which a content beat is due.
  double framesAfterAnchor(double contentBeat) const {
    return std::round((timelineBeat(contentBeat) - anchor_beat_) * frames_per_beat_);
  }

  // The first entry at or after the offset, and one past the last at or before
  // the window's end.
  std::size_t firstInWindow() const {
    return static_cast<std::size_t>(
        std::partition_point(entries_.begin(), entries_.end(),
                             [&](const Entry& entry) { return entry.beat < offset_; }) -
        entries_.begin());
  }
  std::size_t endOfWindow() const {
    const double end = offset_ + length_;
    return static_cast<std::size_t>(
        std::partition_point(entries_.begin(), entries_.end(),
                             [&](const Entry& entry) { return entry.beat <= end; }) -
        entries_.begin());
  }

  // Sends every entry due before `end` under the current anchor, and the
  // window's end when it is due.
  void emitDueBefore(EventBuffer& out, std::uint64_t end) {
    if (!following_) return;
    const double limit = static_cast<double>(end - anchor_frame_);
    if (!begun_) {
      const double start = framesAfterAnchor(offset_);
      if (!(start < limit)) return; // nothing in the window is due either
      begin(out, start, end);
    }
    const auto last = endOfWindow();
    while (cursor_ < last) {
      const double after = framesAfterAnchor(entries_[cursor_].beat);
      if (!(after < limit)) return; // not yet due, or no frame at all
      emit(out, entries_[cursor_], after, end);
      ++cursor_;
    }
    const double after = framesAfterAnchor(offset_ + length_);
    if (!ended_ && after < limit) endWindow(out, after, end);
  }

  // Sends every entry before `beat` under the current anchor, none later than
  // `end`, and the window's end if it is before `beat`: what a tempo anchor at
  // that beat and frame leaves to the old tempo.
  void emitBeatsBefore(EventBuffer& out, double beat, std::uint64_t end) {
    if (!begun_ && timelineBeat(offset_) < beat)
      begin(out, framesAfterAnchor(offset_), end);
    const auto last = endOfWindow();
    while (cursor_ < last && timelineBeat(entries_[cursor_].beat) < beat) {
      emit(out, entries_[cursor_], framesAfterAnchor(entries_[cursor_].beat), end);
      ++cursor_;
    }
    if (cursor_ >= last && !ended_ && timelineBeat(offset_ + length_) < beat)
      endWindow(out, framesAfterAnchor(offset_ + length_), end);
  }

  // Releases every held note at the window's end.
  void endWindow(EventBuffer& out, double framesAfter, std::uint64_t latest) {
    releaseHeld(out, offsetOf(framesAfter, latest));
    ended_ = true;
  }

  // Reaches the window's start, played into from before it: the chase, on the
  // start's frame, before the messages there.
  void begin(EventBuffer& out, double framesAfter, std::uint64_t latest) {
    begun_ = true;
    chase(out, offsetOf(framesAfter, latest));
  }

  // The offset in this block of a frame `framesAfter` the anchor. An offset
  // must lie in this block, so a frame is held between its start and
  // `latest`. A timer's anchors never need that; an inconsistent source might.
  std::uint32_t offsetOf(double framesAfter, std::uint64_t latest) const {
    std::uint64_t frame = latest;
    if (framesAfter < static_cast<double>(latest - anchor_frame_))
      frame = anchor_frame_ +
              (framesAfter > 0 ? static_cast<std::uint64_t>(framesAfter) : 0);
    frame = std::max(frame, block_start_);
    return static_cast<std::uint32_t>(frame - block_start_);
  }

  // Sends one entry, at the offset offsetOf gives. A note-on at the window's
  // end is not sent: it would be released on its own frame.
  void emit(EventBuffer& out, const Entry& entry, double framesAfter,
            std::uint64_t latest) {
    const MidiMsg message = entry.message;
    if (message.isNoteOn() && entry.beat >= offset_ + length_) return;
    if (message.isNoteOn() || message.isNoteOff()) {
      auto& count = held_[message.status & 15][message.data1];
      if (message.isNoteOn()) {
        if (count < std::numeric_limits<std::uint16_t>::max()) ++count;
      } else if (count == 0) {
        return; // its note-on was never sent
      } else {
        --count;
      }
    }
    out.push(Event::make(offsetOf(framesAfter, latest), message));
  }

  void releaseHeld(EventBuffer& out, std::uint32_t offset) {
    for (std::size_t channel = 0; channel < held_.size(); ++channel)
      for (std::size_t key = 0; key < held_[channel].size(); ++key)
        for (; held_[channel][key] > 0; --held_[channel][key])
          out.push(Event::make(offset, noteOff(channel, key)));
  }

  // --- the chase ------------------------------------------------------------

  // Per channel, the 128 control changes, the pitch bend and the channel
  // pressure.
  static constexpr std::size_t kControllers = 130;
  static constexpr std::size_t kChaseSlots = 16 * kControllers;

  // Which controller and channel the message sets, counted as kChaseSlots counts
  // them, or kChaseSlots for a message that sets none.
  static std::size_t chasedSlot(const MidiMsg& message) {
    const std::size_t channel = message.status & 15;
    switch (message.status & 0xf0) {
    case 0xb0: return channel * kControllers + message.data1;
    case 0xe0: return channel * kControllers + 128;
    case 0xd0: return channel * kControllers + 129;
    default: return kChaseSlots;
    }
  }

  // Room for every message one chase can send, made between blocks, so
  // finding what to chase never allocates.
  void sizeChase() {
    chase_.clear();
    chase_.reserve(std::min(entries_.size(), kChaseSlots));
  }

  // Sends, at `offset`, the last message of each controller and channel in
  // the content before the cursor, the part before the window included, in
  // the content's order, once the window has begun and unless it has ended.
  // Read backwards, the first of each found is its last.
  void chase(EventBuffer& out, std::uint32_t offset) {
    if (ended_ || !begun_) return;
    std::bitset<kChaseSlots> found;
    chase_.clear();
    for (std::size_t i = cursor_; i > 0; --i) {
      const std::size_t slot = chasedSlot(entries_[i - 1].message);
      if (slot == kChaseSlots || found[slot]) continue;
      found.set(slot);
      chase_.push_back(i - 1);
    }
    for (auto each = chase_.rbegin(); each != chase_.rend(); ++each)
      out.push(Event::make(offset, entries_[*each].message));
  }

  PortId transport_ = kNoPort, midi_ = kNoPort;
  double start_ = 0.0;
  double length_ = 0.0;
  double offset_ = 0.0;
  std::vector<Entry> entries_; // in beat order, in content beats

  double sample_rate_ = 48000.0;
  bool following_ = false;
  bool edited_ = false; // the start or window changed since the last block
  std::uint64_t anchor_frame_ = 0;
  double anchor_beat_ = 0.0;
  double frames_per_beat_ = 0.0;
  std::size_t cursor_ = 0; // the next entry to send
  bool ended_ = false;     // the window's end has released what it held
  bool begun_ = false;     // the window's start is reached, or was passed
  std::uint64_t block_start_ = 0;
  std::array<std::array<std::uint16_t, 128>, 16> held_{};
  std::vector<std::size_t> chase_; // the entries one chase sends, last first
};

// A tempo line played as tempo steps (ADR-0012): the points of a line
// (Line.h), each a tempo in beats per minute at a beat, turned into ordinary
// tempo anchors, so no node that follows the beat changes. What the loop node
// sends while its tempo line plays, and what an app works out a beat's frame
// with (framesToBeat), so the two agree.
//
// From the anchor in force, "at frame F the beat is B and the tempo T", the
// next step is
//
// - the first point after B, on its own beat's frame, the frame a clip would
//   send a message at that beat, F + round((beat - B) * frames per beat): a
//   tempo anchor at that point's beat exactly, at the line's tempo there, the
//   last point's of several on one beat;
// - or, if sooner, inside a straight or curved segment between two points of
//   different tempos, the next frame of the grid after F: every gridFrames()
//   frames, the sample rate's frames in a millisecond rounded, counted from the
//   frame of the anchor that started the line. It is a tempo anchor at the beat
//   that frame falls on under T, at the line's tempo at that beat.
//
// A point wins a frame it shares with the grid. A held segment adds no step,
// and nor does one between two equal tempos, which holds its tempo. Before its
// first point the line holds the first point's tempo, after its last the
// last's. Each step becomes the anchor in force, so where the steps fall
// depends on the anchor that started the line and the points alone: never on
// how frames are cut into blocks, and a passage started from the same beat
// steps alike every time.
//
// A tempo is never minus infinity, so a tempo line's floor (Line.h) is never
// read: kNoTempoFloor stands in for it.
inline constexpr double kNoTempoFloor = 0.0;

class TempoSteps {
public:
  // At `frame` the beat is `beat` and the tempo `tempo`.
  struct Anchor {
    std::uint64_t frame = 0;
    double beat = 0.0;
    double tempo = 0.0;
    bool operator==(const Anchor&) const = default;
  };

  // Each Engine is a new stream: nothing is in force until a start.
  void prepare(double sampleRate) {
    sample_rate_ = sampleRate;
    grid_ = static_cast<std::uint32_t>(std::max(1.0, std::round(sampleRate / 1000.0)));
    start_ = 0;
    anchor_ = {};
    per_beat_ = 0.0;
  }

  // An anchor that starts the line from its beat: the grid counts from its
  // frame.
  void start(const Anchor& anchor) {
    start_ = anchor.frame;
    retempo(anchor);
  }
  // A tempo anchor: the beat goes on from it at its tempo; the grid stays.
  void retempo(const Anchor& anchor) {
    anchor_ = anchor;
    per_beat_ = framesPerBeat(sample_rate_, anchor.tempo);
  }

  const Anchor& anchor() const { return anchor_; }
  std::uint32_t gridFrames() const { return grid_; }

  // The beat at a stream frame, from the anchor in force.
  double beatAt(std::uint64_t frame) const {
    return anchor_.beat +
           (static_cast<double>(frame) - static_cast<double>(anchor_.frame)) / per_beat_;
  }
  // How many frames after the anchor's a beat falls, not rounded.
  double framesTo(double beat) const { return (beat - anchor_.beat) * per_beat_; }

  // The line's next step after the anchor in force, as described above, or
  // nothing when the line changes the tempo no more, or its next step would
  // fall past any stream frame. `line` is as checkLine() takes it, each value
  // a tempo.
  std::optional<Anchor> next(std::span<const LinePoint> line) const {
    const auto after = std::upper_bound(
        line.begin(), line.end(), anchor_.beat,
        [](double beat, const LinePoint& point) { return beat < point.beat; });
    if (after == line.end()) return std::nullopt;
    std::optional<Anchor> step;
    const double ahead = std::round(framesTo(after->beat));
    if (ahead < kLastFrame - static_cast<double>(anchor_.frame))
      step = Anchor{anchor_.frame + static_cast<std::uint64_t>(ahead), after->beat,
                    lineValueAt(line, after->beat, kNoTempoFloor)};
    if (after == line.begin()) return step;
    const auto& from = *(after - 1); // the segment the anchor's beat is in
    if (from.shape == LineShape::Hold || from.value == after->value) return step;
    const std::uint64_t grid = start_ + ((anchor_.frame - start_) / grid_ + 1) * grid_;
    if (step && step->frame <= grid) return step;
    const double beat = beatAt(grid);
    return Anchor{grid, beat, segmentValue(from, *after, beat, kNoTempoFloor)};
  }

private:
  // 2^63: past any stream frame a block reaches, and a double converts below
  // it exactly.
  static constexpr double kLastFrame = 9223372036854775808.0;

  double sample_rate_ = 48000.0;
  std::uint32_t grid_ = 48;
  std::uint64_t start_ = 0; // the grid's first frame
  Anchor anchor_;
  double per_beat_ = 0.0;
};

// How far framesToBeats() walks a tempo line's steps: 2^30 frames, over six
// hours at 48 kHz and more than a WAV file's sizes count, so the walk ends
// whatever the tempos.
inline constexpr std::uint64_t kTempoWalkFrames = std::uint64_t{1} << 30;

// Where beats fall when the timeline plays from beat 0 on frame 0 at the
// sample rate: how many frames after frame 0 a clip counts to each, not
// rounded, for beats given in ascending order. Through the steps of `line`
// (TempoSteps), as a loop node playing it sends them, when it holds points, and
// at `tempo` throughout when it holds none. The steps are walked once, up to
// the last beat, no further than kTempoWalkFrames and not past a step that
// does not move the beat, as at a tempo so slow a frame is no part of a beat:
// a beat beyond counts on from the last step taken, at its tempo.
namespace tempo_detail {

// The walk framesToBeats() takes: the steps from beat 0 on frame 0, and the
// next one not yet taken. A copy goes on from where the walk stood, step for
// step as the walk would.
struct TempoWalk {
  TempoSteps steps;
  std::optional<TempoSteps::Anchor> step;

  TempoWalk(std::span<const LinePoint> line, double tempo, double sampleRate) {
    steps.prepare(sampleRate);
    steps.start({0, 0.0, line.empty() ? tempo : lineValueAt(line, 0.0, kNoTempoFloor)});
    step = steps.next(line);
  }
  // Whether the next step is taken on the way to `beat`: it falls at or
  // before it, within kTempoWalkFrames, and moves the beat.
  bool due(double beat) const {
    return step && step->beat <= beat && step->frame <= kTempoWalkFrames &&
           step->beat > steps.anchor().beat;
  }
  void take(std::span<const LinePoint> line) {
    steps.retempo(*step);
    step = steps.next(line);
  }
  // How many frames after frame 0 `beat` falls, the walk taken on to it; each
  // beat asked no earlier than the one before.
  double framesTo(std::span<const LinePoint> line, double beat) {
    while (due(beat)) take(line);
    return static_cast<double>(steps.anchor().frame) + steps.framesTo(beat);
  }
};

} // namespace tempo_detail

inline std::vector<double> framesToBeats(std::span<const LinePoint> line, double tempo,
                                         std::span<const double> beats,
                                         double sampleRate) {
  tempo_detail::TempoWalk walk(line, tempo, sampleRate);
  std::vector<double> frames;
  frames.reserve(beats.size());
  for (const double beat : beats) frames.push_back(walk.framesTo(line, beat));
  return frames;
}

// framesToBeats() for one beat. It allocates nothing, so a node may ask it
// while it runs.
inline double framesToBeat(std::span<const LinePoint> line, double tempo, double beat,
                           double sampleRate) {
  return tempo_detail::TempoWalk(line, tempo, sampleRate).framesTo(line, beat);
}

// Sends the timeline round a range of beats, and plays a tempo line. It sits
// between a timer and the clips: one transport wire in, one out, and no wire
// back to the timer.
//
// Off, with no tempo line, every anchor passes through unchanged. On, when the
// position reaches the range's end the node sends "play from the range's
// start" on that frame, and again each time round. The position is the one
// the clips hear: its last anchor out, read by the formula above. So the wrap
// falls on
//
//   frame = F + round((end - B) * frames per beat)
//
// for its last anchor out (F, B), the frame on which a clip would send a note
// at the end's beat. The range is half-open: a message at the end's beat, or
// one that rounds onto the wrap's frame, is not sent.
//
// - A position at or beyond the end plays on without looping, and so does one
//   the range was moved behind or the loop was switched on beyond. A position
//   before the start plays into the range and loops.
// - The timer counts straight on and does not know the loop. After a wrap,
//   until the next play-from, the node sends the timer's tempo and stop
//   anchors at the beat heard instead of the timer's beat, so switching the
//   loop off goes on from what is heard. position() publishes that beat.
// - A place anchor passes on at the beat heard and the node keeps its own
//   anchor, so no wrap moves. A node that follows nothing starts from it.
// - Several wraps may fall in one block; each is computed from the last. A
//   wrap due on the frame of the timer's play-from is not sent: the timer's
//   jump replaces it. A pass lasts at least one frame.
//
// The tempo line holds tempo points along the timeline, each a tempo in beats
// per minute at a beat with the shape of the segment leaving it (Line.h). The
// timer keeps its own tempo and counts by it. While the line plays, held and
// switched on, the node sends the line's tempo instead, at the beat heard, as
// TempoSteps describes:
//
// - an anchor that starts the node, the timer's play-from, a place anchor
//   while it follows nothing, or a wrap, goes out at the line's tempo at its
//   beat, and the grid counts from its frame: a seek lands at the line's tempo
//   and every pass of a loop steps alike;
// - the line's steps follow, each a tempo anchor on its own frame;
// - the timer's tempo anchors are not sent: the line gives the tempo.
//
// Once the node has sent a tempo of its own, as after a wrap, it sends the
// timer's tempo, stop and place anchors at the beat heard, until the next
// play-from. A line switched off is kept but does not play: the timer's tempo
// is heard, as with no line.
//
// Every anchor the node sends of its own, and every anchor it sends while its
// line plays, says the time as the line plays it (TransportAnchor::seconds): a
// play-from, the timer's or a wrap, where its beat falls from beat 0,
// framesToBeat() over the sample rate; any other anchor that time counted on
// by the frames since the last play-from, until the next one, even where the
// line was switched off since. An anchor it passes on unchanged keeps the
// timer's. The walk through the line is charted between blocks, so a seek
// takes at most a short stretch of it while the node runs.
//
// The range, the switch, the tempo line and its switch are authored, and set
// between blocks, as every edit is. When the line or its switch changed, a node
// that runs finds the tempo again at its next block, once the anchors on its
// first frame are taken: it sends a tempo anchor on that frame, at the beat
// heard there, if the tempo in force at that beat changed or a step the edit
// made would fall before that frame. So a switch turned off together with a
// change of the timer's tempo sends the timer's tempo anchor alone.
// position() and setPosition() are atomic and safe beside process(); a block
// that ends after a setPosition() overwrites it with the beat heard. A new
// Engine is a new stream, as for the timer.
class LoopNode : public Node {
public:
  // A 64th note. A pass is at least one frame whatever the tempo, so the node
  // always moves on; at any tempo where that matters, the range is shorter
  // than a frame and nothing it holds can sound.
  static constexpr double kShortestRange = 1.0 / 16;

  LoopNode(Graph& graph, double start, double end, bool on = false)
      : Node(graph), on_(on) {
    setRange(start, end);
    in_ = addInput(PortType::event(subtype::Transport), "transport");
    out_ = addOutput(PortType::event(subtype::Transport), "transport");
  }

  PortId transportIn() const { return in_; }
  PortId transportOut() const { return out_; }

  double start() const { return start_; }
  double end() const { return end_; }
  bool on() const { return on_; }

  void setRange(double start, double end) {
    if (!std::isfinite(start) || start < 0 || !std::isfinite(end) ||
        !(end - start >= kShortestRange))
      throw std::invalid_argument(
          "loop: the range must be finite beats from zero, at least 1/16 beat long");
    start_ = start;
    end_ = end;
    wrap_cached_ = false;
  }
  void setOn(bool on) { on_ = on; }

  // The tempo line's points, each value a tempo in beats per minute; none when
  // empty. Throws, changing nothing, unless they are none, or a line
  // checkLine() takes whose every tempo is finite and positive.
  void setTempoLine(std::vector<LinePoint> points) {
    checkTempoLine(points);
    tempo_line_ = std::move(points);
    tempo_edited_ = true;
    wrap_cached_ = false;
    chartTempoLine();
  }
  const std::vector<LinePoint>& tempoLine() const { return tempo_line_; }
  // The tempo line's switch: a line switched off is kept and not played. On
  // unless switched off.
  void setTempoLineOn(bool on) {
    tempo_line_on_ = on;
    tempo_edited_ = true;
    wrap_cached_ = false;
    chartTempoLine();
  }
  bool tempoLineOn() const { return tempo_line_on_; }
  // Whether the tempo heard is the line's: it has points and is switched on.
  bool playsTempoLine() const { return !tempo_line_.empty() && tempo_line_on_; }

  // Throws std::invalid_argument, saying why, unless the points are none, or
  // a line checkLine() takes whose every value is a finite, positive tempo.
  static void checkTempoLine(std::span<const LinePoint> points) {
    if (points.empty()) return;
    checkLine(points, kNoTempoFloor);
    for (const auto& point : points)
      if (!(std::isfinite(point.value) && point.value > 0))
        throw std::invalid_argument("loop: a tempo must be finite and positive");
  }

  // Where a beat falls when the timeline plays from beat 0 on frame 0 at the
  // sample rate, as this node plays it: through its tempo line where that
  // plays, and at `tempo`, the timer's, otherwise (the free framesToBeat).
  double framesToBeat(double tempo, double beat, double sampleRate) const {
    const auto line = playsTempoLine() ? std::span<const LinePoint>(tempo_line_)
                                       : std::span<const LinePoint>();
    return nodes::framesToBeat(line, tempo, beat, sampleRate);
  }

  // The beat heard at the end of the last block, or where the last stop left
  // it, or the beat last set. A wrap due on the next block's first frame is
  // counted, so a stop there finds the same beat.
  double position() const noexcept { return position_.load(); }
  // Sets the beat position() reports until a block runs, such as the timer's
  // beat before Play starts or a seek while playing: the app's word for what
  // is heard next. Nothing is sent; the timer's anchors move what is heard.
  void setPosition(double beat) noexcept { position_.store(beat); }

  void prepare(const PrepareInfo& info) override {
    if (!std::isfinite(info.sampleRate) || info.sampleRate <= 0)
      throw std::invalid_argument("loop: invalid sample rate");
    steps_.prepare(info.sampleRate);
    sample_rate_ = info.sampleRate;
    running_ = false;
    diverged_ = false;
    from_wrap_ = false;
    wrap_cached_ = false;
    clock_frame_ = 0;
    clock_seconds_ = 0.0;
    own_time_ = false;
    chartTempoLine();
  }

  void process(ProcessContext& ctx) override {
    const std::uint64_t blockStart = ctx.blockStartFrame();
    const std::uint64_t blockEnd = blockStart + ctx.numFrames();
    EventBuffer& out = ctx.eventsOut(out_);
    // An edit to the tempo line is taken on the block's first frame, after the
    // timer's anchors there; until then the line makes no step. A block of no
    // frames leaves it for the next.
    bool finding = ctx.numFrames() > 0 && tempo_edited_;
    for (const Event& event : ctx.eventsIn(in_)) {
      const std::uint64_t at = blockStart + event.offset;
      if (finding && event.offset > 0) {
        findTempo(out, blockStart);
        finding = false;
      }
      // A wrap or a step on this frame comes first, unless the timer jumps on
      // it anyway.
      const auto kind = event.as<TransportAnchor>().kind;
      advance(out, kind == TransportAnchor::Kind::PlayFrom ? at : at + 1, blockStart);
      pass(out, event, at);
    }
    if (finding) findTempo(out, blockStart);
    advance(out, blockEnd, blockStart);
    if (running_)
      position_.store(nextWrap(blockStart) == blockEnd ? start_ : beatAt(blockEnd));
  }

private:
  using Kind = TransportAnchor::Kind;
  static constexpr std::uint64_t kNever = std::numeric_limits<std::uint64_t>::max();
  // The tempo heard from a beat: the line's there while it plays, else
  // `tempo`, the timer's.
  double tempoFrom(double beat, double tempo) const {
    return playsTempoLine() ? lineValueAt(tempo_line_, beat, kNoTempoFloor) : tempo;
  }

  void pass(EventBuffer& out, const Event& event, std::uint64_t at) {
    const auto anchor = event.as<TransportAnchor>();
    const bool usable = std::isfinite(anchor.beat) && std::isfinite(anchor.tempo) &&
                        anchor.tempo > 0;
    // Until the node sends a tempo of its own, what is heard is what the timer
    // sends, and the time too until the node counts its own.
    const auto send = [&](double beat, double tempo) {
      if (!diverged_ && !own_time_) {
        out.push(event);
        return;
      }
      out.push(Event::make(event.offset,
                           TransportAnchor{anchor.kind, beat, tempo, secondsAt(at)}));
    };
    switch (anchor.kind) {
    case Kind::PlayFrom:
      if (!usable) break;
      startFrom(out, event, at);
      return;
    case Kind::Tempo: {
      if (!usable || !running_) break;
      timer_tempo_ = anchor.tempo;
      if (playsTempoLine()) {
        diverged_ = true; // the timer now counts at a tempo that is not heard
        return;
      }
      const double beat = diverged_ ? beatAt(at) : anchor.beat;
      send(beat, anchor.tempo);
      steps_.retempo({at, beat, anchor.tempo});
      return;
    }
    case Kind::Stop: {
      if (!running_) break;
      const double beat = diverged_ ? beatAt(at) : anchor.beat;
      send(beat, steps_.anchor().tempo);
      position_.store(beat);
      running_ = false;
      return;
    }
    case Kind::Place:
      if (!usable) break;
      if (running_) {
        send(diverged_ ? beatAt(at) : anchor.beat, steps_.anchor().tempo);
        return;
      }
      startFrom(out, event, at);
      return;
    }
    out.push(event);
  }

  // A play-from, or a place anchor while the node follows nothing: it starts
  // the node from its beat, at the tempo heard from there.
  void startFrom(EventBuffer& out, const Event& event, std::uint64_t at) {
    const auto anchor = event.as<TransportAnchor>();
    timer_tempo_ = anchor.tempo;
    const double tempo = tempoFrom(anchor.beat, anchor.tempo);
    diverged_ = tempo != anchor.tempo;
    // The time there: the timer's, unless the line plays or it says none.
    own_time_ = playsTempoLine();
    clock_frame_ = at;
    clock_seconds_ = own_time_ || !std::isfinite(anchor.seconds) ? secondsTo(anchor.beat)
                                                                  : anchor.seconds;
    if (diverged_ || own_time_)
      out.push(Event::make(event.offset, TransportAnchor{anchor.kind, anchor.beat, tempo,
                                                         clock_seconds_}));
    else
      out.push(event);
    steps_.start({at, anchor.beat, tempo});
    from_wrap_ = false;
    running_ = true;
  }

  // After the tempo line or its switch changed between blocks: the tempo in
  // force at the block's first frame, sent there when it changed or when a
  // step the edit made would fall before that frame.
  void findTempo(EventBuffer& out, std::uint64_t frame) {
    tempo_edited_ = false;
    if (!running_) return;
    const double beat = beatAt(frame);
    const double tempo = tempoFrom(beat, timer_tempo_);
    const auto due =
        playsTempoLine() ? steps_.next(tempo_line_) : std::optional<TempoSteps::Anchor>();
    if (tempo == steps_.anchor().tempo && !(due && due->frame < frame)) return;
    out.push(Event::make(0, TransportAnchor{Kind::Tempo, beat, tempo, secondsAt(frame)}));
    steps_.retempo({frame, beat, tempo});
    diverged_ = true;
  }

  // The frame of the next wrap from the last anchor out, or kNever: the loop
  // is off, nothing runs, or the position is at or beyond the end (one the
  // range was moved behind before `blockStart` included).
  std::uint64_t nextWrap(std::uint64_t blockStart) const {
    const auto& anchor = steps_.anchor();
    if (!on_ || !running_ || !(anchor.beat < end_)) return kNever;
    const double ahead = std::round(steps_.framesTo(end_));
    // Far enough ahead to be never, compared before converting.
    if (!(ahead < static_cast<double>(kNever - anchor.frame) / 2)) return kNever;
    auto frame = anchor.frame + static_cast<std::uint64_t>(ahead);
    if (from_wrap_ && frame <= wrap_frame_) frame = wrap_frame_ + 1; // a pass's one frame
    return frame < blockStart ? kNever : frame;
  }

  // Sends every wrap and every step of the tempo line before `limit`, in frame
  // order: a wrap first on a frame they share, and the steps after it from the
  // wrap.
  void advance(EventBuffer& out, std::uint64_t limit, std::uint64_t blockStart) {
    for (;;) {
      const auto wrap = nextWrap(blockStart);
      std::optional<TempoSteps::Anchor> step;
      if (running_ && playsTempoLine() && !tempo_edited_)
        step = steps_.next(tempo_line_);
      if (step && step->frame < wrap) {
        if (step->frame >= limit) return;
        // findTempo keeps every step an edit makes from falling before its block.
        assert(step->frame >= blockStart);
        const TransportAnchor stepped{Kind::Tempo, step->beat, step->tempo,
                                      secondsAt(step->frame)};
        out.push(
            Event::make(static_cast<std::uint32_t>(step->frame - blockStart), stepped));
        steps_.retempo(*step);
        diverged_ = true;
        continue;
      }
      if (wrap >= limit) return;
      const double tempo = tempoFrom(start_, steps_.anchor().tempo);
      clock_frame_ = wrap;
      clock_seconds_ = wrapSeconds();
      own_time_ = true;
      const TransportAnchor wrapped{Kind::PlayFrom, start_, tempo, clock_seconds_};
      out.push(Event::make(static_cast<std::uint32_t>(wrap - blockStart), wrapped));
      steps_.start({wrap, start_, tempo});
      from_wrap_ = true;
      wrap_frame_ = wrap;
      diverged_ = true;
    }
  }

  // As the timer counts: straight from the last anchor out.
  double beatAt(std::uint64_t frame) const { return steps_.beatAt(frame); }

  // The time from beat 0 to `beat` as the node plays it now, through its line
  // where that plays and at the timer's tempo otherwise: framesToBeat() over
  // the sample rate, its walk taken up from the last chart point at or before
  // the beat, so it takes at most kChartSteps steps while the node runs.
  double secondsTo(double beat) const {
    if (!playsTempoLine() || chart_.empty())
      return framesToBeat(timer_tempo_, beat, sample_rate_) / sample_rate_;
    const auto after = std::upper_bound(
        chart_.begin(), chart_.end(), beat,
        [](double b, const tempo_detail::TempoWalk& walk) {
          return b < walk.steps.anchor().beat;
        });
    auto walk = after == chart_.begin() ? chart_.front() : *(after - 1);
    return walk.framesTo(tempo_line_, beat) / sample_rate_;
  }
  // Charts the walk from beat 0 through the line where it plays: the walk as
  // it stands every kChartSteps steps, from its start. Between blocks, where
  // the line, its switch or the sample rate changed.
  void chartTempoLine() {
    chart_.clear();
    if (!playsTempoLine()) return;
    tempo_detail::TempoWalk walk(tempo_line_, timer_tempo_, sample_rate_);
    chart_.push_back(walk);
    constexpr double kEveryBeat = std::numeric_limits<double>::infinity();
    for (std::size_t taken = 1; walk.due(kEveryBeat); ++taken) {
      walk.take(tempo_line_);
      if (taken % kChartSteps == 0) chart_.push_back(walk);
    }
  }
  // The time at a stream frame, from the last play-from.
  double secondsAt(std::uint64_t frame) const {
    const double after = static_cast<double>(frame) - static_cast<double>(clock_frame_);
    return clock_seconds_ + after / sample_rate_;
  }
  // The time at the range's start, worked out again only when the start, the
  // line, its switch or the timer's tempo changed: a wrap sends it each pass.
  double wrapSeconds() {
    if (!wrap_cached_ || wrap_start_ != start_ || wrap_tempo_ != timer_tempo_) {
      wrap_seconds_ = secondsTo(start_);
      wrap_start_ = start_;
      wrap_tempo_ = timer_tempo_;
      wrap_cached_ = true;
    }
    return wrap_seconds_;
  }

  PortId in_ = kNoPort, out_ = kNoPort;
  // Authored.
  double start_ = 0.0;
  double end_ = 0.0;
  bool on_;
  std::vector<LinePoint> tempo_line_;
  bool tempo_line_on_ = true;
  // Written by process() and kept across Engines.
  std::atomic<double> position_{0.0};
  // Set between blocks, taken by the next one that runs.
  bool tempo_edited_ = false;
  // The stream: the last anchor out while running, and the tempo line's grid.
  TempoSteps steps_;
  bool running_ = false;
  // Since the timer's last play-from, the node has sent an anchor of its own, a
  // wrap or a tempo, so the beat heard may not be the timer's.
  bool diverged_ = false;
  bool from_wrap_ = false; // the anchor that last started the node is a wrap
  std::uint64_t wrap_frame_ = 0;
  double timer_tempo_ = 0.0; // the tempo the timer's anchors last said
  double sample_rate_ = 48000.0;
  // The last play-from out's frame and time, and whether that time is the
  // node's own rather than the timer's.
  std::uint64_t clock_frame_ = 0;
  double clock_seconds_ = 0.0;
  bool own_time_ = false;
  // The walk through the tempo line from beat 0, charted between blocks
  // (chartTempoLine).
  static constexpr std::size_t kChartSteps = 1024;
  std::vector<tempo_detail::TempoWalk> chart_;
  // The time at the range's start, as wrapSeconds() last worked it out.
  bool wrap_cached_ = false;
  double wrap_start_ = 0.0, wrap_tempo_ = 0.0, wrap_seconds_ = 0.0;
};

} // namespace modular::nodes
