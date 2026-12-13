#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "modular/Graph.h"
#include "modular/Node.h"
#include "Payloads.h"
#include "TransportFollower.h"

// Nodes that move a value by themselves: an LFO that follows the beat, and an
// envelope follower that hears audio. An app wires one's output into whatever
// value it moves, such as one input of a sum after a value source; nothing here
// knows who reads it or why.
//
// Each follows the anchors on a transport input with a TransportFollower, as a
// clip does, and its output is its signal times its `depth`, a value input.
// While it follows, it writes a step at each frame of the follower's grid (the
// sample rate's frames in a millisecond, counted from the anchor that started
// it), and at each frame one of its value inputs steps, so a step of its depth
// or its rate is taken on its own frame. Its first value on a block is the one
// it last wrote. So where it steps never depends on how frames are cut into
// blocks, and a passage played from the same anchor steps alike every time.
// Before any anchor, and while stopped, it holds what it last wrote: 0 before
// its first.
//
// Execution state only (the follower, the phase, the envelope, what it last
// wrote): nothing of it is saved. Settings are set between blocks, as every
// setting is.

namespace modular::nodes {

namespace modulator_detail {

inline bool sameBits(float a, float b) {
  return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b);
}

// A product written without the sign of a zero: 0 times a negative signal is
// +0, so a modulator at depth 0 writes one value, not two.
inline float output(double signal, float depth) {
  return static_cast<float>(signal * static_cast<double>(depth)) + 0.0f;
}

// The next frame of the block after `frame`, and before `to`, on which a
// node stepping on its follower's grid and on its value inputs' steps may
// step: the next grid frame, or the next frame one of `inputs` steps; `to` when
// there is none.
inline std::uint32_t nextCandidate(const ProcessContext& ctx,
                              const TransportFollower& follower,
                              std::initializer_list<PortId> inputs, std::uint32_t frame,
                              std::uint32_t to) {
  const std::uint64_t start = ctx.blockStartFrame();
  std::uint64_t next = follower.gridAtOrAfter(start + frame + 1) - start;
  for (const PortId port : inputs)
    next = std::min<std::uint64_t>(next, ctx.valueIn(port).nextStep(frame));
  return static_cast<std::uint32_t>(std::min<std::uint64_t>(next, to));
}

inline bool onGrid(const TransportFollower& follower, std::uint64_t frame) {
  return follower.gridAtOrAfter(frame) == frame;
}

} // namespace modulator_detail

// A low-frequency oscillator that follows the beat. Its phase, in cycles, is
// the beat times its rate: at an anchor that starts it following (Play, a
// seek, a loop's wrap), it takes the beat it is given times the rate it reads
// there, and from there moves on by the beats that pass times the rate it
// reads. So a rate that steps changes the speed and not the place in the
// wave, and a passage played from the same beat at the same rates moves alike
// every time. A tempo anchor changes how fast beats pass, not the phase.
//
// Its signal runs from -1 to 1, by its wave, a setting: at the start of each
// cycle a sine, a triangle and a square are at 0, 0 and 1 and rise or hold
// through their first half; a rising saw runs from -1 up to 1 and a falling
// saw from 1 down to -1 over the cycle. Its rate is in cycles per beat, held
// from 1/64 to 16, and a non-number reads as 1. Its output is its signal times
// its depth.
class LfoNode : public Node {
public:
  enum class Wave : std::uint8_t { Sine, Triangle, Square, RisingSaw, FallingSaw };

  // The slowest and fastest rates it runs at, in cycles per beat.
  static constexpr double kSlowest = 1.0 / 64.0;
  static constexpr double kFastest = 16.0;

  explicit LfoNode(Graph& graph, Wave wave = Wave::Sine) : Node(graph), wave_(wave) {
    transport_ = addInput(PortType::event(subtype::Transport), "transport");
    rate_ = addInput(PortType::value(subtype::Float), "rate");
    depth_ = addInput(PortType::value(subtype::Float), "depth");
    out_ = addOutput(PortType::value(subtype::Float), "out");
  }

  PortId transport() const { return transport_; }
  PortId rate() const { return rate_; }
  PortId depth() const { return depth_; }
  PortId out() const { return out_; }

  Wave wave() const { return wave_; }
  // Between blocks: the wave is taken from the next block's first frame.
  void setWave(Wave wave) { wave_ = wave; }

  // A wave's name, "sine", "triangle", "square", "rising-saw" or
  // "falling-saw", and the wave a name names.
  static const char* nameOf(Wave wave) {
    switch (wave) {
    case Wave::Sine: return "sine";
    case Wave::Triangle: return "triangle";
    case Wave::Square: return "square";
    case Wave::RisingSaw: return "rising-saw";
    case Wave::FallingSaw: return "falling-saw";
    }
    return "sine";
  }
  static std::optional<Wave> waveNamed(std::string_view name) {
    for (const auto wave : {Wave::Sine, Wave::Triangle, Wave::Square, Wave::RisingSaw,
                            Wave::FallingSaw})
      if (name == nameOf(wave)) return wave;
    return std::nullopt;
  }

  // The signal at a phase in cycles, from -1 to 1.
  static double signalOf(Wave wave, double phase) {
    const double p = phase - std::floor(phase);
    switch (wave) {
    case Wave::Sine:
      return std::sin(2.0 * std::numbers::pi * p);
    case Wave::Triangle:
      if (p < 0.25) return 4.0 * p;
      if (p < 0.75) return 2.0 - 4.0 * p;
      return 4.0 * p - 4.0;
    case Wave::Square:
      return p < 0.5 ? 1.0 : -1.0;
    case Wave::RisingSaw:
      return 2.0 * p - 1.0;
    case Wave::FallingSaw:
      return 1.0 - 2.0 * p;
    }
    return 0.0;
  }

  // The rate it runs at for a rate read: held from kSlowest to kFastest, and 1
  // for a non-number.
  static double heldRate(float rate) {
    if (std::isnan(rate)) return 1.0;
    return std::clamp(static_cast<double>(rate), kSlowest, kFastest);
  }

  void prepare(const PrepareInfo& info) override {
    follower_.prepare(info.sampleRate);
    written_ = 0.0f;
    acted_ = false;
  }

  void process(ProcessContext& ctx) override {
    using namespace modulator_detail;
    ValueSlot& out = ctx.valueOut(out_);
    out.set(written_);
    const ValueView rate = ctx.valueIn(rate_);
    const ValueView depth = ctx.valueIn(depth_);
    const std::uint64_t start = ctx.blockStartFrame();
    follower_.walk(ctx.eventsIn(transport_), start, ctx.numFrames(),
                   [&](TransportFollower::Stretch stretch) {
      if (!follower_.following()) return;
      for (auto f = stretch.from; f < stretch.to;
           f = nextCandidate(ctx, follower_, {rate_, depth_}, f, stretch.to)) {
        const float r = rate.valueAt<float>(f);
        const float d = depth.valueAt<float>(f);
        const double beat = follower_.beatAt(start + f);
        if (stretch.started && f == stretch.from) {
          // Started: the phase is the beat times the rate, from here.
          runningRate_ = heldRate(r);
          originBeat_ = beat;
          originPhase_ = beat * runningRate_;
        } else if (!onGrid(follower_, start + f) && acted_ && sameBits(r, rateRead_) &&
                   sameBits(d, depthRead_) && wave_ == waveActed_) {
          continue; // nothing changed here, and it is no grid frame
        } else if (heldRate(r) != runningRate_) {
          // The rate steps: the phase reached goes on at the new rate.
          originPhase_ += (beat - originBeat_) * runningRate_;
          originBeat_ = beat;
          runningRate_ = heldRate(r);
        }
        const double phase = originPhase_ + (beat - originBeat_) * runningRate_;
        written_ = output(signalOf(wave_, phase), d);
        out.step(f, written_);
        rateRead_ = r;
        depthRead_ = d;
        waveActed_ = wave_;
        acted_ = true;
      }
    });
  }

private:
  PortId transport_ = kNoPort, rate_ = kNoPort, depth_ = kNoPort, out_ = kNoPort;
  Wave wave_;
  // Execution state.
  TransportFollower follower_;
  float written_ = 0.0f;           // what it last wrote
  bool acted_ = false;          // whether it has written since prepare()
  float rateRead_ = 0.0f;      // the rate and depth it last acted on, as read
  float depthRead_ = 0.0f;
  Wave waveActed_ = Wave::Sine; // and the wave
  double runningRate_ = 1.0;       // the rate it runs at, held
  double originBeat_ = 0.0;     // the phase at a beat, from which it moves on
  double originPhase_ = 0.0;
};

// An envelope follower: its signal is the envelope of the largest sample
// magnitude across the channels on `in`, rising toward a louder sample with
// its attack and falling toward a quieter one with its release, both times in
// milliseconds and settings, 10 and 150 by default. Each frame moves the
// envelope a share 1 - e^(-1 / (time in frames)) of the way to that frame's
// magnitude; a time of 0 takes it at once. Full scale is 1: a louder sample
// counts as 1 and a non-number as silence, so the signal runs from 0 to 1. Its
// output is its signal times its depth.
//
// At each anchor that starts it following (Play, a seek, a loop's wrap) its
// envelope starts at rest, 0, before that frame's sample, so what it writes
// never depends on what it heard before the anchor. While stopped it neither
// hears nor moves.
class EnvelopeFollowerNode : public Node {
public:
  static constexpr double kDefaultAttack = 10.0;   // milliseconds
  static constexpr double kDefaultRelease = 150.0; // milliseconds
  // The longest attack or release, in milliseconds.
  static constexpr double kLongest = 10000.0;

  EnvelopeFollowerNode(Graph& graph, std::uint32_t channels,
                       double attack = kDefaultAttack, double release = kDefaultRelease)
      : Node(graph), channels_(channels), attack_(checkedTime(attack, "attack")),
        release_(checkedTime(release, "release")) {
    if (channels == 0)
      throw std::invalid_argument("envelope follower: needs at least one channel");
    transport_ = addInput(PortType::event(subtype::Transport), "transport");
    in_ = addInput(PortType::audio(channels), "in");
    depth_ = addInput(PortType::value(subtype::Float), "depth");
    out_ = addOutput(PortType::value(subtype::Float), "out");
  }

  PortId transport() const { return transport_; }
  PortId in() const { return in_; }
  PortId depth() const { return depth_; }
  PortId out() const { return out_; }

  std::uint32_t channels() const { return channels_; }
  double attack() const { return attack_; }
  double release() const { return release_; }
  // Between blocks. Each throws, changing nothing, for a time that is not from
  // 0 to kLongest milliseconds.
  void setAttack(double milliseconds) {
    attack_ = checkedTime(milliseconds, "attack");
    updateShares();
  }
  void setRelease(double milliseconds) {
    release_ = checkedTime(milliseconds, "release");
    updateShares();
  }

  // Whether an attack or release may be this many milliseconds: from 0 to
  // kLongest.
  static bool validTime(double milliseconds) {
    return milliseconds >= 0.0 && milliseconds <= kLongest;
  }

  // The share of the way to a sample's magnitude one frame moves the
  // envelope, for a time in milliseconds at a sample rate.
  static double shareOf(double milliseconds, double sampleRate) {
    const double frames = milliseconds / 1000.0 * sampleRate;
    return frames > 0.0 ? 1.0 - std::exp(-1.0 / frames) : 1.0;
  }

  // A sample's magnitude as the envelope hears it: from 0 to 1.
  static double magnitudeOf(float sample) {
    if (std::isnan(sample)) return 0.0;
    return std::min(1.0, static_cast<double>(std::abs(sample)));
  }

  void prepare(const PrepareInfo& info) override {
    sampleRate_ = info.sampleRate;
    updateShares();
    follower_.prepare(info.sampleRate);
    envelope_ = 0.0;
    written_ = 0.0f;
    acted_ = false;
  }

  void process(ProcessContext& ctx) override {
    using namespace modulator_detail;
    ValueSlot& out = ctx.valueOut(out_);
    out.set(written_);
    const auto audio = ctx.audioIn(in_);
    const ValueView depth = ctx.valueIn(depth_);
    const std::uint64_t start = ctx.blockStartFrame();
    follower_.walk(ctx.eventsIn(transport_), start, ctx.numFrames(),
                   [&](TransportFollower::Stretch stretch) {
      if (!follower_.following()) return;
      if (stretch.started) envelope_ = 0.0;
      std::uint32_t candidate = stretch.from;
      for (auto f = stretch.from; f < stretch.to; ++f) {
        double heard = 0.0;
        for (std::uint32_t c = 0; c < audio.numChannels; ++c)
          heard = std::max(heard, magnitudeOf(audio.channels[c][f]));
        envelope_ += (heard - envelope_) * (heard > envelope_ ? attackShare_
                                                               : releaseShare_);
        if (f != candidate) continue;
        candidate = nextCandidate(ctx, follower_, {depth_}, f, stretch.to);
        const float d = depth.valueAt<float>(f);
        const bool started = stretch.started && f == stretch.from;
        if (!started && acted_ && !onGrid(follower_, start + f) &&
            sameBits(d, depthRead_))
          continue;
        written_ = output(envelope_, d);
        out.step(f, written_);
        depthRead_ = d;
        acted_ = true;
      }
    });
  }

private:
  static double checkedTime(double milliseconds, const char* what) {
    if (!validTime(milliseconds))
      throw std::invalid_argument(std::string("envelope follower: ") + what +
                                  " must be from 0 to " +
                                  std::to_string(static_cast<int>(kLongest)) + " ms");
    return milliseconds;
  }
  void updateShares() {
    attackShare_ = shareOf(attack_, sampleRate_);
    releaseShare_ = shareOf(release_, sampleRate_);
  }

  PortId transport_ = kNoPort, in_ = kNoPort, depth_ = kNoPort, out_ = kNoPort;
  std::uint32_t channels_;
  double attack_, release_;
  // Execution state.
  double sampleRate_ = 48000.0;
  double attackShare_ = 1.0, releaseShare_ = 1.0;
  TransportFollower follower_;
  double envelope_ = 0.0;
  float written_ = 0.0f;
  bool acted_ = false;
  float depthRead_ = 0.0f;
};

} // namespace modular::nodes
