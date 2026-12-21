#pragma once

// What every fixture plugin here shares (CMakeLists.txt beside it lists them): how a
// param's points are read, and the hooks a test reaches a fixture through. Each
// fixture's source includes this once, so each bundle exports its own hooks.

#include <atomic>
#include <cstdint>

#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/vsttypes.h"
#include "public.sdk/source/vst/vsteditcontroller.h"

namespace fixture {

using namespace Steinberg;
using namespace Steinberg::Vst;

// "moduTest", the fixture's number and 1 for its processor or 2 for its controller.
inline FUID classId(uint32 fixture, uint32 part) {
  return FUID(0x6D6F6475, 0x54657374, fixture, part);
}

// One param's points in a block, read as the VST3 headers describe them: the value is
// exact at each point and runs in a straight line from the point before, or from the
// value the block began with at frame 0. So a host that wants a step at frame k sends
// the old value at k - 1 and the new value at k; a host that sends only the new value
// at k gets a ramp over frames 0 to k.
class ParamLine {
public:
  // The block's points for `id`, if it has any; `current` is its value at the start.
  void begin(IParameterChanges* changes, ParamID id, double current) {
    queue_ = nullptr;
    count_ = next_ = 0;
    fromFrame_ = 0;
    fromValue_ = current;
    for (int32 i = 0; changes && i < changes->getParameterCount(); ++i) {
      IParamValueQueue* queue = changes->getParameterData(i);
      if (queue && queue->getParameterId() == id) {
        queue_ = queue;
        count_ = queue->getPointCount();
      }
    }
  }

  // The value at frame i, asked in increasing order.
  double at(int32 i) {
    int32 offset = 0;
    ParamValue value = 0;
    for (; next_ < count_; ++next_) {
      if (queue_->getPoint(next_, offset, value) != kResultOk || offset > i) break;
      fromFrame_ = offset;
      fromValue_ = value;
    }
    if (next_ < count_ && queue_->getPoint(next_, offset, value) == kResultOk &&
        offset > i)
      return fromValue_ + (value - fromValue_) * (i - fromFrame_) / (offset - fromFrame_);
    return fromValue_;
  }

  // The value the block ends with: its last point's, or the one it began with.
  double end() {
    int32 offset = 0;
    ParamValue value = 0;
    for (; next_ < count_; ++next_)
      if (queue_->getPoint(next_, offset, value) == kResultOk) fromValue_ = value;
    return fromValue_;
  }

private:
  IParamValueQueue* queue_ = nullptr;
  int32 count_ = 0, next_ = 0;
  int32 fromFrame_ = 0;
  double fromValue_ = 0;
};

// Set by the test hook ModularFixtureFail: while set, every process() call of this
// bundle's plugins fails.
inline std::atomic<bool> failing{false};

// The controller a test's hooks act through: the last of this bundle's to initialize.
inline std::atomic<EditController*> current{nullptr};

} // namespace fixture

// The hooks, which stand in for a person at the plugin's own window. A test loads the
// bundle's library again by its path, which finds the one the node loaded, and calls:
//   ModularFixtureFail(1)        every process() call fails from now; 0 to stop
//   ModularFixtureTouch(id, v)   a knob turned: begin, the value, end, as a window sends
//   ModularFixtureChanged()      a change that is no param: the plugin says it is dirty
extern "C" __declspec(dllexport) void ModularFixtureFail(int on) {
  fixture::failing = on != 0;
}

extern "C" __declspec(dllexport) void ModularFixtureTouch(unsigned id, double value) {
  auto* controller = fixture::current.load();
  if (!controller) return;
  controller->beginEdit(id);
  controller->setParamNormalized(id, value);
  controller->performEdit(id, value);
  controller->endEdit(id);
}

extern "C" __declspec(dllexport) void ModularFixtureChanged() {
  if (auto* controller = fixture::current.load()) controller->setDirty(true);
}
