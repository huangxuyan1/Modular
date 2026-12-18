// Test Delay: Modular's own test effect that delays, built as TestDelay.vst3. Stereo in,
// stereo out: each output frame is the input frame L frames before it, and silence
// before the first input frame, where L is the latency it reports.
//
// Param 1, Long (automatable, two steps, default 0): off, L is 37 frames; on, 101. The
// processor takes a new L when it is activated, and reads Long's points in a block as
// Fixture.h's ParamLine does, keeping the block's last value. When the host moves Long,
// the controller asks the host to restart, as a lookahead plugin does: not at once but
// from a Windows timer, a message it posts to itself, so the request arrives only once
// the thread that made it pumps its messages. It reports a tail of 480 frames.
//
// State: the processor's is "TDLY" and Long's value as a double; the controller has
// none of its own. It takes Fixture.h's hooks.

#include <algorithm>
#include <cstring>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "Fixture.h"
#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ibstream.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioeffect.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

const FUID kProcessorUID = fixture::classId(2, 1);
const FUID kControllerUID = fixture::classId(2, 2);

constexpr ParamID kLong = 1;
constexpr uint32 kShort = 37, kLongDelay = 101, kTail = 480;

bool readLong(IBStream* state, double& value) {
  IBStreamer in(state, kLittleEndian);
  char tag[4] = {};
  if (in.readRaw(tag, 4) != 4 || std::memcmp(tag, "TDLY", 4) != 0) return false;
  return in.readDouble(value);
}

class Processor : public AudioEffect {
public:
  Processor() { setControllerClass(kControllerUID); }

  static FUnknown* create(void*) { return static_cast<IAudioProcessor*>(new Processor); }

  tresult PLUGIN_API initialize(FUnknown* context) override {
    const tresult result = AudioEffect::initialize(context);
    if (result != kResultOk) return result;
    addAudioInput(STR16("In"), SpeakerArr::kStereo);
    addAudioOutput(STR16("Out"), SpeakerArr::kStereo);
    return kResultOk;
  }

  tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
                                        SpeakerArrangement* outputs,
                                        int32 numOuts) override {
    if (numIns == 1 && numOuts == 1 && inputs[0] == SpeakerArr::kStereo &&
        outputs[0] == SpeakerArr::kStereo)
      return AudioEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
    return kResultFalse;
  }

  tresult PLUGIN_API canProcessSampleSize(int32 size) override {
    return size == kSample32 ? kResultTrue : kResultFalse;
  }

  tresult PLUGIN_API setActive(TBool state) override {
    if (state) {
      latency_ = long_ >= 0.5 ? kLongDelay : kShort;
      for (auto& line : lines_) line.assign(latency_, 0.0f);
      at_ = 0;
    }
    return AudioEffect::setActive(state);
  }

  uint32 PLUGIN_API getLatencySamples() override {
    return long_ >= 0.5 ? kLongDelay : kShort;
  }
  uint32 PLUGIN_API getTailSamples() override { return kTail; }

  tresult PLUGIN_API setState(IBStream* state) override {
    return readLong(state, long_) ? kResultOk : kResultFalse;
  }

  tresult PLUGIN_API getState(IBStream* state) override {
    IBStreamer out(state, kLittleEndian);
    out.writeRaw("TDLY", 4);
    out.writeDouble(long_);
    return kResultOk;
  }

  tresult PLUGIN_API process(ProcessData& data) override {
    if (fixture::failing) return kResultFalse;
    fixture::ParamLine line;
    line.begin(data.inputParameterChanges, kLong, long_);
    long_ = line.end();
    if (data.numInputs < 1 || data.numOutputs < 1 || latency_ == 0) return kResultOk;
    for (int32 i = 0; i < data.numSamples; ++i) {
      for (int c = 0; c < 2; ++c) {
        const float in = data.inputs[0].channelBuffers32[c][i];
        data.outputs[0].channelBuffers32[c][i] = lines_[c][at_];
        lines_[c][at_] = in;
      }
      at_ = (at_ + 1) % latency_;
    }
    data.outputs[0].silenceFlags = 0;
    return kResultOk;
  }

private:
  double long_ = 0;
  uint32 latency_ = 0; // as set at activation
  std::vector<float> lines_[2];
  uint32 at_ = 0;
};

class Controller;
Controller* asking = nullptr; // the controller whose restart request is waiting

class Controller : public EditController {
public:
  static FUnknown* create(void*) { return static_cast<IEditController*>(new Controller); }

  tresult PLUGIN_API initialize(FUnknown* context) override {
    const tresult result = EditController::initialize(context);
    if (result != kResultOk) return result;
    parameters.addParameter(STR16("Long"), nullptr, 1, 0, ParameterInfo::kCanAutomate,
                            kLong);
    fixture::current = this;
    return kResultOk;
  }

  tresult PLUGIN_API terminate() override {
    EditController* self = this;
    fixture::current.compare_exchange_strong(self, nullptr);
    if (asking == this) {
      KillTimer(nullptr, timer_);
      asking = nullptr;
    }
    return EditController::terminate();
  }

  tresult PLUGIN_API setComponentState(IBStream* state) override {
    double value = 0;
    if (!readLong(state, value)) return kResultFalse;
    return EditController::setParamNormalized(kLong, value);
  }

  tresult PLUGIN_API setParamNormalized(ParamID id, ParamValue value) override {
    const bool moved = id == kLong && getParamNormalized(kLong) != value;
    const tresult result = EditController::setParamNormalized(id, value);
    if (moved && !asking) {
      asking = this;
      timer_ = SetTimer(nullptr, 0, USER_TIMER_MINIMUM, &Controller::fire);
    }
    return result;
  }

private:
  static void CALLBACK fire(HWND, UINT, UINT_PTR id, DWORD) {
    KillTimer(nullptr, id);
    Controller* controller = asking;
    asking = nullptr;
    if (controller && controller->componentHandler)
      controller->componentHandler->restartComponent(kLatencyChanged);
  }

  UINT_PTR timer_ = 0;
};

} // namespace

bool InitModule() { return true; }
bool DeinitModule() { return true; }

BEGIN_FACTORY_DEF("Modular Tests", "", "")
DEF_CLASS2(INLINE_UID_FROM_FUID(kProcessorUID), PClassInfo::kManyInstances,
           kVstAudioEffectClass, "Test Delay", Vst::kDistributable, "Fx|Delay", "1.0.0",
           kVstVersionString, Processor::create)
DEF_CLASS2(INLINE_UID_FROM_FUID(kControllerUID), PClassInfo::kManyInstances,
           kVstComponentControllerClass, "Test Delay Controller", 0, "", "1.0.0",
           kVstVersionString, Controller::create)
END_FACTORY
