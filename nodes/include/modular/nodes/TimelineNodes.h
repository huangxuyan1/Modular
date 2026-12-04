#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

#include "modular/Graph.h"
#include "modular/Node.h"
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

// The transport: holds the timeline position in beats and the tempo, and sends
// an anchor when either is changed or playback starts or stops.
//
// play(), stop(), setPosition() and setTempo() are safe beside process(), as
// ManualTriggerNode::press() is. They set what is wanted; the next block
// compares that with what is running and sends at most one anchor, at its
// first frame. So calls made together coalesce: play then stop sends nothing,
// and a seek made with a tempo change is one play-from anchor.
//
// The position is where the user is. It survives Stop and a rebuilt Engine,
// and so does a wanted Play. The tempo is authored data.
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

    double beat = running_ ? beatAt(now) : position_.load();
    EventBuffer& out = ctx.eventsOut(transport_);
    const auto send = [&](TransportAnchor::Kind kind) {
      out.push(Event::make(0, TransportAnchor{kind, beat, tempo}));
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
    } else if (wanted && tempo != anchor_tempo_) {
      send(TransportAnchor::Kind::Tempo);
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

  static constexpr double kNoSeek = std::numeric_limits<double>::quiet_NaN();

  PortId transport_ = kNoPort;
  // Set beside process(): what the app wants.
  std::atomic<double> tempo_;
  std::atomic<double> seek_{kNoSeek}; // a position waiting for the next block
  std::atomic<bool> playing_{false};
  // Written by process() and kept across Engines.
  std::atomic<double> position_{0.0};
  // The last anchor sent, while running.
  double sample_rate_ = 48000.0;
  bool running_ = false;
  std::uint64_t anchor_frame_ = 0;
  double anchor_beat_ = 0.0;
  double anchor_tempo_ = 0.0;
};

// MIDI on a timeline. A clip keeps its start, its length and its messages in
// beats, each message at a beat counted from the clip's start, and never knows
// a tempo: it follows the anchors on its transport input.
//
// - play from: release what is held, then send the messages at or after the
//   anchor's beat. A note that began earlier is not sounded.
// - tempo: messages before the anchor's beat leave under the old anchor and
//   the rest under the new one. The choice is by beat, not by frame, so none
//   is sent twice or lost, and held notes stay held.
// - stop: release what is held.
//
// Held notes are counted per channel and key, so two of one key are both
// released, and a note-off with nothing to release is not sent. The length is
// for views; nothing heard depends on it.
class ClipNode : public Node {
public:
  struct Entry {
    double beat; // from the clip's start
    MidiMsg message;
  };

  ClipNode(Graph& graph, double start, double length, std::vector<Entry> entries)
      : Node(graph), start_(checkedStart(start)), length_(length),
        entries_(std::move(entries)) {
    if (!std::isfinite(length) || length < 0)
      throw std::invalid_argument("clip: length must be finite beats, zero or more");
    double last = 0.0;
    for (const Entry& entry : entries_) {
      if (!std::isfinite(entry.beat) || entry.beat < 0)
        throw std::invalid_argument(
            "clip: an entry's beat must be finite, zero or later");
      if (entry.beat < last)
        throw std::invalid_argument("clip: entries must be in beat order");
      if (!entry.message.isValidChannelMessage())
        throw std::invalid_argument("clip: not a MIDI channel message");
      last = entry.beat;
    }
    transport_ = addInput(PortType::event(subtype::Transport), "transport");
    midi_ = addOutput(PortType::event(subtype::Midi), "midi");
  }

  // A clip of a parsed MIDI file: each message at its beat, simultaneous ones
  // in the file's order, and the file's end as the length. The file's own
  // tempo is ignored; the clip plays at its timer's. The messages are copied,
  // so the file is not needed afterwards. Building a clip needs only the
  // header: MidiFile's accessors are inline.
  ClipNode(Graph& graph, double start, const MidiFile& file)
      : ClipNode(graph, start, file.durationBeats(), entriesOf(file)) {}

  PortId transport() const { return transport_; }
  PortId midi() const { return midi_; }

  double start() const { return start_; }
  double length() const { return length_; }
  const std::vector<Entry>& entries() const { return entries_; }

  // Where on the timeline the clip sits. Edit-only, as every graph edit is:
  // no Engine may borrow the graph, and the next prepare() starts it afresh.
  void setStart(double beat) { start_ = checkedStart(beat); }

  void prepare(const PrepareInfo& info) override {
    if (!std::isfinite(info.sampleRate) || info.sampleRate <= 0)
      throw std::invalid_argument("clip: invalid sample rate");
    sample_rate_ = info.sampleRate;
    following_ = false;
    cursor_ = 0;
    held_ = {};
  }

  void process(ProcessContext& ctx) override {
    block_start_ = ctx.blockStartFrame();
    EventBuffer& out = ctx.eventsOut(midi_);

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
        cursor_ = static_cast<std::size_t>(
            std::partition_point(entries_.begin(), entries_.end(),
                                 [&](const Entry& entry) {
                                   return start_ + entry.beat < anchor.beat;
                                 }) -
            entries_.begin());
        follow(at, anchor);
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

  // Frames after the anchor at which an entry is due. The one place the
  // formula is spelled.
  double framesAfterAnchor(const Entry& entry) const {
    return std::round((start_ + entry.beat - anchor_beat_) * frames_per_beat_);
  }

  // Sends every entry due before `end` under the current anchor.
  void emitDueBefore(EventBuffer& out, std::uint64_t end) {
    if (!following_) return;
    const double limit = static_cast<double>(end - anchor_frame_);
    while (cursor_ < entries_.size()) {
      const double after = framesAfterAnchor(entries_[cursor_]);
      if (!(after < limit)) break; // not yet due, or no frame at all
      emit(out, entries_[cursor_], after, end);
      ++cursor_;
    }
  }

  // Sends every entry before `beat` under the current anchor, none later than
  // `end`: what a tempo anchor at that beat and frame leaves to the old tempo.
  void emitBeatsBefore(EventBuffer& out, double beat, std::uint64_t end) {
    while (cursor_ < entries_.size() && start_ + entries_[cursor_].beat < beat) {
      emit(out, entries_[cursor_], framesAfterAnchor(entries_[cursor_]), end);
      ++cursor_;
    }
  }

  // An offset must lie in this block, so a frame is held between its start
  // and `latest`. A timer's anchors never need that; an inconsistent source
  // might.
  void emit(EventBuffer& out, const Entry& entry, double framesAfter,
            std::uint64_t latest) {
    const MidiMsg message = entry.message;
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
    std::uint64_t frame = latest;
    if (framesAfter < static_cast<double>(latest - anchor_frame_))
      frame = anchor_frame_ +
              (framesAfter > 0 ? static_cast<std::uint64_t>(framesAfter) : 0);
    frame = std::max(frame, block_start_);
    out.push(Event::make(static_cast<std::uint32_t>(frame - block_start_), message));
  }

  void releaseHeld(EventBuffer& out, std::uint32_t offset) {
    for (std::size_t channel = 0; channel < held_.size(); ++channel)
      for (std::size_t key = 0; key < held_[channel].size(); ++key)
        for (; held_[channel][key] > 0; --held_[channel][key])
          out.push(Event::make(offset, MidiMsg{static_cast<std::uint8_t>(0x80 | channel),
                                               static_cast<std::uint8_t>(key), 0}));
  }

  PortId transport_ = kNoPort, midi_ = kNoPort;
  double start_;
  double length_;
  std::vector<Entry> entries_; // in beat order

  double sample_rate_ = 48000.0;
  bool following_ = false;
  std::uint64_t anchor_frame_ = 0;
  double anchor_beat_ = 0.0;
  double frames_per_beat_ = 0.0;
  std::size_t cursor_ = 0; // the next entry to send
  std::uint64_t block_start_ = 0;
  std::array<std::array<std::uint16_t, 128>, 16> held_{};
};

} // namespace modular::nodes
