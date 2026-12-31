// Test Params: Modular's own test effect with many params, built as TestParams.vst3,
// for the generic window's filter and scrolling (plugin-hosting ticket 05). It passes
// its stereo input to its stereo output unchanged and has 1,800 automatable params,
// "Param 1" to "Param 1800", whose ids are their numbers and whose defaults are 0;
// none changes the sound. It has no window of its own.
//
// State: the processor's is "TPRM" alone; the controller has none of its own. It takes
// Fixture.h's hooks.

#include <algorithm>
#include <cstring>
#include <string>

#include "Fixture.h"
#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ibstream.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioeffect.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

const FUID kProcessorUID = fixture::classId(50, 1);
const FUID kControllerUID = fixture::classId(50, 2);

constexpr int32 kParams = 1800;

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

  tresult PLUGIN_API canProcessSampleSize(int32 size) override {
    return size == kSample32 ? kResultTrue : kResultFalse;
  }

  tresult PLUGIN_API setState(IBStream* state) override {
    IBStreamer in(state, kLittleEndian);
    char tag[4] = {};
    return in.readRaw(tag, 4) == 4 && std::memcmp(tag, "TPRM", 4) == 0 ? kResultOk
                                                                       : kResultFalse;
  }

  tresult PLUGIN_API getState(IBStream* state) override {
    IBStreamer out(state, kLittleEndian);
    out.writeRaw("TPRM", 4);
    return kResultOk;
  }

  tresult PLUGIN_API process(ProcessData& data) override {
    if (fixture::failing) return kResultFalse;
    if (data.numInputs < 1 || data.numOutputs < 1) return kResultOk;
    const int32 channels =
        std::min(data.inputs[0].numChannels, data.outputs[0].numChannels);
    for (int32 c = 0; c < channels; ++c)
      std::copy_n(data.inputs[0].channelBuffers32[c], data.numSamples,
                  data.outputs[0].channelBuffers32[c]);
    data.outputs[0].silenceFlags = 0;
    return kResultOk;
  }
};

class Controller : public EditController {
public:
  static FUnknown* create(void*) { return static_cast<IEditController*>(new Controller); }

  tresult PLUGIN_API initialize(FUnknown* context) override {
    const tresult result = EditController::initialize(context);
    if (result != kResultOk) return result;
    for (int32 param = 1; param <= kParams; ++param) {
      const std::string ascii = "Param " + std::to_string(param);
      String128 title{};
      for (std::size_t i = 0; i < ascii.size(); ++i)
        title[i] = static_cast<TChar>(ascii[i]);
      parameters.addParameter(title, nullptr, 0, 0, ParameterInfo::kCanAutomate,
                              static_cast<ParamID>(param));
    }
    fixture::current = this;
    return kResultOk;
  }

  tresult PLUGIN_API terminate() override {
    EditController* self = this;
    fixture::current.compare_exchange_strong(self, nullptr);
    return EditController::terminate();
  }

  tresult PLUGIN_API setComponentState(IBStream*) override { return kResultOk; }
};

} // namespace

bool InitModule() { return true; }
bool DeinitModule() { return true; }

BEGIN_FACTORY_DEF("Modular Tests", "", "")
DEF_CLASS2(INLINE_UID_FROM_FUID(kProcessorUID), PClassInfo::kManyInstances,
           kVstAudioEffectClass, "Test Params", Vst::kDistributable, "Fx", "1.0.0",
           kVstVersionString, Processor::create)
DEF_CLASS2(INLINE_UID_FROM_FUID(kControllerUID), PClassInfo::kManyInstances,
           kVstComponentControllerClass, "Test Params Controller", 0, "", "1.0.0",
           kVstVersionString, Controller::create)
END_FACTORY
