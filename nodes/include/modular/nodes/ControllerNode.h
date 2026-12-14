#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "modular/Graph.h"
#include "modular/Node.h"
#include "Payloads.h"
#include "TransportFollower.h"

// The controller node: it follows controllers in the MIDI on its `midi` input,
// each on a value output of its own, so that whatever a value wire feeds can
// move with a clip's pedal, mod wheel or pitch bend. An app wires its outputs
// where it wants them, such as into a product with a depth and on into a sum;
// nothing here knows who reads them or why.
//
// A controller is a control change, `cc0` to `cc127`, the pitch bend,
// `pitch-bend`, or the channel pressure, `pressure`. The node follows a
// controller on every channel alike, and the latest message wins. Each message
// of a controller it follows is a step on that message's frame. Its signal is
// its value less its resting value, as a share of its span, 127, or 8192 for
// the pitch bend, so it runs within -1 and 1, as a float worked out in double;
// `cc64`, the sustain pedal, is followed as a switch, 0 below 64 and 1 from 64,
// as SoundFont 2.04 section 9.2 reads it. A controller rests at General MIDI's
// power-on value: `cc7` (volume) at 100, `cc10` (pan) at 64, `cc11`
// (expression) at 127, the pitch bend at its centre, every other at 0; so a
// signal at rest is 0.
//
// It follows the anchors on its `transport` input with a TransportFollower, as
// a clip does: at each anchor that starts it following (Play, a seek, a loop's
// wrap), every controller goes back to rest before the messages on that frame,
// so a passage never inherits what an earlier play left, and a clip's chase on
// that frame sets what came before. It takes a message whether or not it
// follows the transport: a stop leaves every controller where it is.
//
// It keeps every controller's value, followed or not, so a controller it
// starts following mid-song starts from where the music has it. Each output
// holds from a block's first frame what its controller held at the end of the
// block before.
//
// Settings: the controllers it follows, in its outputs' order, one output each,
// named as the controller is. follow() adds one; Graph::removePort() takes one
// off with its output, and reinsertPort() puts it back where it was. The
// controllers' values are execution state: nothing of them is saved.

namespace modular::nodes {

class ControllerNode : public Node {
public:
  // A controller by its place among them all: a control change by its number,
  // 0 to 127, then the pitch bend, then the channel pressure.
  using Controller = std::uint8_t;
  static constexpr Controller kPitchBend = 128;
  static constexpr Controller kPressure = 129;
  static constexpr std::size_t kControllers = 130;
  // The control changes General MIDI gives a resting value other than 0, the
  // mod wheel's, and the sustain pedal, followed as a switch.
  static constexpr Controller kModWheel = 1;
  static constexpr Controller kVolume = 7;
  static constexpr Controller kPan = 10;
  static constexpr Controller kExpression = 11;
  static constexpr Controller kSustain = 64;

  // Follows `followed`, each on an output of its own, in that order. Throws
  // for a controller that is none, or one named twice.
  explicit ControllerNode(Graph& graph, const std::vector<Controller>& followed = {})
      : Node(graph) {
    transport_ = addInput(PortType::event(subtype::Transport), "transport");
    midi_ = addInput(PortType::event(subtype::Midi), "midi");
    for (const auto controller : followed) follow(controller);
  }

  PortId transport() const { return transport_; }
  PortId midi() const { return midi_; }

  // The controllers it follows, in its outputs' order.
  const std::vector<Controller>& followed() const { return followed_; }
  bool follows(Controller controller) const {
    return std::find(followed_.begin(), followed_.end(), controller) != followed_.end();
  }
  // The output following the controller, or kNoPort.
  PortId out(Controller controller) const {
    for (std::size_t i = 0; i < followed_.size(); ++i)
      if (followed_[i] == controller) return outs_[i];
    return kNoPort;
  }
  // The controller an output follows, or nothing for a port that is none of
  // its outputs.
  std::optional<Controller> controllerOf(PortId port) const {
    for (std::size_t i = 0; i < outs_.size(); ++i)
      if (outs_[i] == port) return followed_[i];
    return std::nullopt;
  }

  // Edit-only. Follows one more controller on a new output, after the others,
  // with a newly minted id. Throws, changing nothing, for a controller that is
  // none, or one it follows already.
  PortId follow(Controller controller) {
    if (!valid(controller))
      throw std::invalid_argument("controller node: no controller " +
                                  std::to_string(controller));
    if (follows(controller))
      throw std::invalid_argument("controller node: follows " + nameOf(controller) +
                                  " already");
    // Reserve first, so a port once minted is always recorded here.
    outs_.reserve(outs_.size() + 1);
    followed_.reserve(followed_.size() + 1);
    known_.reserve(known_.size() + 1);
    const PortId port = addOutput(PortType::value(subtype::Float), nameOf(controller));
    outs_.push_back(port);
    followed_.push_back(controller);
    known_.emplace_back(port, controller);
    return port;
  }

  static bool valid(Controller controller) { return controller < kControllers; }

  // A controller's name: "cc64", "pitch-bend", "pressure"; empty for none.
  static std::string nameOf(Controller controller) {
    if (controller == kPitchBend) return "pitch-bend";
    if (controller == kPressure) return "pressure";
    if (controller < 128) return "cc" + std::to_string(controller);
    return {};
  }
  // The controller a name names, as nameOf spells it: no leading zero but in
  // cc0. Nothing for any other text, "cc064" and "cc128" included.
  static std::optional<Controller> controllerNamed(std::string_view name) {
    if (name == "pitch-bend") return kPitchBend;
    if (name == "pressure") return kPressure;
    if (name.size() < 3 || name.size() > 5 || name.substr(0, 2) != "cc")
      return std::nullopt;
    const auto digits = name.substr(2);
    if (digits.size() > 1 && digits[0] == '0') return std::nullopt;
    int number = 0;
    for (const char digit : digits) {
      if (digit < '0' || digit > '9') return std::nullopt;
      number = number * 10 + (digit - '0');
    }
    if (number > 127) return std::nullopt;
    return static_cast<Controller>(number);
  }

  // A controller's resting value: General MIDI's power-on value, the pitch
  // bend's centre being 0.
  static int restingValue(Controller controller) {
    switch (controller) {
    case kVolume: return 100;
    case kPan: return 64;
    case kExpression: return 127;
    default: return 0;
    }
  }
  // Its span: 8192 for the pitch bend, 127 for every other.
  static int spanOf(Controller controller) {
    return controller == kPitchBend ? 8192 : 127;
  }

  // The signal of a value of the controller: the pedal's switch, 0 below 64
  // and 1 from 64; any other's value less its resting value, as a share of
  // its span. A pitch bend's value runs from -8192 to 8191, its centre 0.
  static float signalOf(Controller controller, int value) {
    if (controller == kSustain) return value >= 64 ? 1.0f : 0.0f;
    return static_cast<float>(static_cast<double>(value - restingValue(controller)) /
                              spanOf(controller));
  }

  // The controller a MIDI message sets and the value it sets it to, if it is
  // a well-formed control change, pitch bend or channel pressure.
  static std::optional<std::pair<Controller, int>> messageOf(const MidiMsg& message) {
    if (!message.isValidChannelMessage()) return std::nullopt;
    switch (message.status & 0xf0) {
    case 0xb0: return std::pair<Controller, int>{message.data1, message.data2};
    case 0xe0:
      return std::pair<Controller, int>{kPitchBend,
                                        (message.data2 << 7 | message.data1) - 8192};
    case 0xd0: return std::pair<Controller, int>{kPressure, message.data1};
    default: return std::nullopt;
    }
  }

  void prepare(const PrepareInfo& info) override {
    follower_.prepare(info.sampleRate);
    signals_.fill(0.0f);
  }

  void process(ProcessContext& ctx) override {
    for (std::size_t i = 0; i < outs_.size(); ++i)
      ctx.valueOut(outs_[i]).set(signals_[followed_[i]]);
    const EventBuffer& midi = ctx.eventsIn(midi_);
    auto next = midi.begin();
    follower_.walk(ctx.eventsIn(transport_), ctx.blockStartFrame(), ctx.numFrames(),
                   [&](TransportFollower::Stretch stretch) {
      if (stretch.started) {
        // Back to rest before the messages on the anchor's frame.
        signals_.fill(0.0f);
        for (const PortId port : outs_) ctx.valueOut(port).step(stretch.from, 0.0f);
      }
      for (; next != midi.end() && next->offset < stretch.to; ++next) {
        const auto taken = messageOf(next->as<MidiMsg>());
        if (!taken) continue;
        const auto [controller, value] = *taken;
        signals_[controller] = signalOf(controller, value);
        const PortId port = out(controller);
        if (port != kNoPort)
          ctx.valueOut(port).step(std::max(next->offset, stretch.from),
                                  signals_[controller]);
      }
    });
  }

private:
  void portRemoved(PortId port) override {
    for (std::size_t i = 0; i < outs_.size(); ++i)
      if (outs_[i] == port) {
        outs_.erase(outs_.begin() + static_cast<std::ptrdiff_t>(i));
        followed_.erase(followed_.begin() + static_cast<std::ptrdiff_t>(i));
        return;
      }
  }
  // Every output is in outs_ in list order, so the port's place there is its
  // place in outputs().
  void portRestored(PortId port) override {
    const auto known = std::find_if(known_.begin(), known_.end(),
                                    [&](const auto& each) { return each.first == port; });
    if (known == known_.end()) return;
    const auto ports = outputs();
    for (std::size_t i = 0; i < ports.size(); ++i)
      if (ports[i].id == port) {
        outs_.insert(outs_.begin() + static_cast<std::ptrdiff_t>(i), port);
        followed_.insert(followed_.begin() + static_cast<std::ptrdiff_t>(i),
                         known->second);
      }
  }

  PortId transport_ = kNoPort, midi_ = kNoPort;
  std::vector<PortId> outs_;          // in outputs() order
  std::vector<Controller> followed_;  // the controller each of outs_ follows
  // Every output it has made and what it followed, so one taken off and put
  // back follows it again.
  std::vector<std::pair<PortId, Controller>> known_;
  // Execution state.
  TransportFollower follower_;
  std::array<float, kControllers> signals_{};
};

} // namespace modular::nodes
