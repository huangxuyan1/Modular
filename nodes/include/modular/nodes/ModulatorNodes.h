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

// Nodes that move a value by themselves: an LFO that follows the beat or the
// time, and an envelope follower that hears audio. An app wires one's output
// into whatever value it moves, such as one input of a sum after a value
// source; nothing here knows who reads it or why.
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
// Execution state only (the follower, the place in the wave, the envelope, what
// it last wrote): nothing of it is saved. Settings are set between blocks, as every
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

// How long an LFO's cycle takes: `amount` beats or milliseconds. Declared
// outside LfoNode, so its member defaults are there when LfoNode's own
// declarations use them; LfoNode::Length names it.
struct LfoLength {
  enum class Unit : std::uint8_t { Beats, Milliseconds };
  Unit unit = Unit::Beats;
  double amount = 1.0;
  static LfoLength beats(double amount) { return {Unit::Beats, amount}; }
  static LfoLength milliseconds(double amount) { return {Unit::Milliseconds, amount}; }
  bool operator==(const LfoLength&) const = default;
};

// A low-frequency oscillator. Its length, a setting, is how long a cycle
// takes: a number of beats, so it follows the beat through every tempo, or a
// number of milliseconds, so it keeps its own time. Its rate, a value input,
// counts the cycles in each length, so 1 is a cycle a length and 2 two; its
// speed is the rate over the length, in cycles per beat or per second.
//
// Its place in the wave, in cycles, is the beat, or in milliseconds the time
// (TransportFollower::secondsAt), times that speed. At an anchor that starts
// it following (Play, a seek, a loop's wrap) it takes the beat or the time it
// is given times the speed it reads there, and from there moves on by the
// beats or the time that pass times the speed it reads. So a speed that steps,
// by its rate or by its length, changes how fast it moves and not where it is
// in the wave, and a passage played from the same beat at the same speed moves
// alike every time. A tempo anchor changes how fast beats pass, and so how
// fast an LFO in beats moves; it changes neither the time nor an LFO in
// milliseconds. The time an anchor gives is where its beat falls from beat 0
// as the timeline plays (TransportAnchor::seconds), so in milliseconds Play,
// a seek and every pass of a loop start the wave where it would be had the
// timeline played from beat 0.
//
// Its signal runs from -1 to 1, by its wave, a setting, at its place plus its
// phase, a setting in degrees from 0 to 360: at the start of each cycle a sine,
// a triangle and a square are at 0, 0 and 1 and rise or hold through their
// first half; a rising saw runs from -1 up to 1 and a falling saw from 1 down
// to -1 over the cycle. Its rate is held from 1/64 to 16, and a non-number
// reads as 1. Its output is its signal times its depth.
//
// A new LFO is one beat long at phase 0, and so moves as an LFO did before it
// had a length: its rate was then in cycles per beat.
class LfoNode : public Node {
public:
  enum class Wave : std::uint8_t { Sine, Triangle, Square, RisingSaw, FallingSaw };

  // How long a cycle takes (LfoLength, above).
  using Length = LfoLength;

  // The slowest and fastest rates it runs at, in cycles a length.
  static constexpr double kSlowest = 1.0 / 64.0;
  static constexpr double kFastest = 16.0;
  // The lengths it takes, in beats and in milliseconds.
  static constexpr double kShortestBeats = 1.0 / 16.0;
  static constexpr double kLongestBeats = 64.0;
  static constexpr double kShortestMilliseconds = 10.0;
  static constexpr double kLongestMilliseconds = 60000.0;
  // A whole turn of the phase, in degrees.
  static constexpr double kWholeTurn = 360.0;

  explicit LfoNode(Graph& graph, Wave wave = Wave::Sine, Length length = {},
                   double phase = 0.0)
      : Node(graph), wave_(wave), length_(checkedLength(length)),
        phase_(checkedPhase(phase)) {
    transport_ = addInput(PortType::event(subtype::Transport), "transport");
    rate_ = addInput(PortType::value(subtype::Float), "rate");
    depth_ = addInput(PortType::value(subtype::Float), "depth");
    out_ = addOutput(PortType::value(subtype::Float), "out");
  }

  PortId transport() const { return transport_; }
  PortId rate() const { return rate_; }
  PortId depth() const { return depth_; }
  PortId out() const { return out_; }

  // Between blocks, each taken from the next block's first frame. A length or
  // a phase the LFO does not take throws, changing nothing.
  Wave wave() const { return wave_; }
  void setWave(Wave wave) { wave_ = wave; }
  Length length() const { return length_; }
  void setLength(Length length) { length_ = checkedLength(length); }
  double phase() const { return phase_; }
  void setPhase(double degrees) { phase_ = checkedPhase(degrees); }

  // A length's unit as the codec and the DAW spell it, "beats" or "ms", and the
  // unit a word names.
  static const char* nameOf(Length::Unit unit) {
    return unit == Length::Unit::Beats ? "beats" : "ms";
  }
  static std::optional<Length::Unit> unitNamed(std::string_view name) {
    if (name == "beats") return Length::Unit::Beats;
    if (name == "ms") return Length::Unit::Milliseconds;
    return std::nullopt;
  }

  // Whether it takes a length: from kShortestBeats to kLongestBeats beats, or
  // from kShortestMilliseconds to kLongestMilliseconds milliseconds.
  static bool validLength(Length length) {
    if (length.unit == Length::Unit::Beats)
      return length.amount >= kShortestBeats && length.amount <= kLongestBeats;
    return length.unit == Length::Unit::Milliseconds &&
           length.amount >= kShortestMilliseconds &&
           length.amount <= kLongestMilliseconds;
  }
  // Whether it takes a phase: from 0 to kWholeTurn degrees.
  static bool validPhase(double degrees) {
    return degrees >= 0.0 && degrees <= kWholeTurn;
  }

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

  // Its speed at a length for a rate read: cycles per beat, the held rate over
  // the beats, or cycles per second, the held rate times 1000 over the
  // milliseconds.
  static double speedOf(Length length, float rate) {
    if (length.unit == Length::Unit::Beats) return heldRate(rate) / length.amount;
    return heldRate(rate) * 1000.0 / length.amount;
  }

  // The signal of a wave at a place in cycles turned on by a phase in degrees.
  static double signalAt(Wave wave, double place, double phase) {
    return signalOf(wave, place + phase / kWholeTurn);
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
    // The beats or the seconds at a frame, by a length's unit: what its speed
    // counts cycles in.
    const auto beatsOrSeconds = [&](Length::Unit unit, std::uint64_t frame) {
      return unit == Length::Unit::Beats ? follower_.beatAt(frame)
                                         : follower_.secondsAt(frame);
    };
    follower_.walk(ctx.eventsIn(transport_), start, ctx.numFrames(),
                   [&](TransportFollower::Stretch stretch) {
      if (!follower_.following()) return;
      for (auto f = stretch.from; f < stretch.to;
           f = nextCandidate(ctx, follower_, {rate_, depth_}, f, stretch.to)) {
        const float r = rate.valueAt<float>(f);
        const float d = depth.valueAt<float>(f);
        const double speed = speedOf(length_, r);
        const double clock = beatsOrSeconds(length_.unit, start + f);
        if (stretch.started && f == stretch.from) {
          // Started: the place is the beats or the time times the speed.
          runningSpeed_ = speed;
          runningUnit_ = length_.unit;
          originClock_ = clock;
          originPlace_ = clock * runningSpeed_;
        } else if (!onGrid(follower_, start + f) && acted_ && sameBits(r, rateRead_) &&
                   sameBits(d, depthRead_) && wave_ == waveActed_ &&
                   length_ == lengthActed_ && phase_ == phaseActed_) {
          continue; // nothing changed here, and it is no grid frame
        } else if (speed != runningSpeed_ || length_.unit != runningUnit_) {
          // The speed steps: the place reached goes on at the new speed.
          originPlace_ +=
              (beatsOrSeconds(runningUnit_, start + f) - originClock_) * runningSpeed_;
          originClock_ = clock;
          runningSpeed_ = speed;
          runningUnit_ = length_.unit;
        }
        const double place = originPlace_ + (clock - originClock_) * runningSpeed_;
        written_ = output(signalAt(wave_, place, phase_), d);
        out.step(f, written_);
        rateRead_ = r;
        depthRead_ = d;
        waveActed_ = wave_;
        lengthActed_ = length_;
        phaseActed_ = phase_;
        acted_ = true;
      }
    });
  }

private:
  static Length checkedLength(Length length) {
    if (!validLength(length))
      throw std::invalid_argument(
          "lfo: a length is from 1/16 to 64 beats or from 10 to 60000 ms");
    return length;
  }
  static double checkedPhase(double degrees) {
    if (!validPhase(degrees))
      throw std::invalid_argument("lfo: a phase is from 0 to 360 degrees");
    return degrees;
  }

  PortId transport_ = kNoPort, rate_ = kNoPort, depth_ = kNoPort, out_ = kNoPort;
  Wave wave_;
  Length length_;
  double phase_;
  // Execution state.
  TransportFollower follower_;
  float written_ = 0.0f;           // what it last wrote
  bool acted_ = false;          // whether it has written since prepare()
  float rateRead_ = 0.0f;      // the rate and depth it last acted on, as read
  float depthRead_ = 0.0f;
  Wave waveActed_ = Wave::Sine; // and the settings
  Length lengthActed_;
  double phaseActed_ = 0.0;
  double runningSpeed_ = 1.0;   // the speed it runs at, in its unit
  Length::Unit runningUnit_ = Length::Unit::Beats;
  double originClock_ = 0.0; // the place at a beat or a second, from which it moves on
  double originPlace_ = 0.0;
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
