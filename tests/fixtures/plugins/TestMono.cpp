// Test Mono: Modular's own test effect with mono buses only, built as TestMono.vst3. It
// refuses every arrangement but one mono input and one mono output, and its output is
// float(0.5 * in), in double, so a test sees that it ran. It has no params and no
// state of its own, and takes Fixture.h's hooks.

#include "Fixture.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioeffect.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

const FUID kProcessorUID = fixture::classId(4, 1);
const FUID kControllerUID = fixture::classId(4, 2);

class Processor : public AudioEffect {
public:
  Processor() { setControllerClass(kControllerUID); }

  static FUnknown* create(void*) { return static_cast<IAudioProcessor*>(new Processor); }

  tresult PLUGIN_API initialize(FUnknown* context) override {
    const tresult result = AudioEffect::initialize(context);
    if (result != kResultOk) return result;
    addAudioInput(STR16("In"), SpeakerArr::kMono);
    addAudioOutput(STR16("Out"), SpeakerArr::kMono);
    return kResultOk;
  }

  tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
                                        SpeakerArrangement* outputs,
                                        int32 numOuts) override {
    if (numIns == 1 && numOuts == 1 && inputs[0] == SpeakerArr::kMono &&
        outputs[0] == SpeakerArr::kMono)
      return AudioEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
    return kResultFalse;
  }

  tresult PLUGIN_API canProcessSampleSize(int32 size) override {
    return size == kSample32 ? kResultTrue : kResultFalse;
  }

  tresult PLUGIN_API process(ProcessData& data) override {
    if (fixture::failing) return kResultFalse;
    if (data.numInputs < 1 || data.numOutputs < 1) return kResultOk;
    const float* in = data.inputs[0].channelBuffers32[0];
    float* out = data.outputs[0].channelBuffers32[0];
    for (int32 i = 0; i < data.numSamples; ++i)
      out[i] = static_cast<float>(0.5 * static_cast<double>(in[i]));
    data.outputs[0].silenceFlags = 0;
    return kResultOk;
  }
};

class Controller : public EditController {
public:
  static FUnknown* create(void*) { return static_cast<IEditController*>(new Controller); }

  tresult PLUGIN_API initialize(FUnknown* context) override {
    const tresult result = EditController::initialize(context);
    if (result == kResultOk) fixture::current = this;
    return result;
  }

  tresult PLUGIN_API terminate() override {
    EditController* self = this;
    fixture::current.compare_exchange_strong(self, nullptr);
    return EditController::terminate();
  }
};

} // namespace

bool InitModule() { return true; }
bool DeinitModule() { return true; }

BEGIN_FACTORY_DEF("Modular Tests", "", "")
DEF_CLASS2(INLINE_UID_FROM_FUID(kProcessorUID), PClassInfo::kManyInstances,
           kVstAudioEffectClass, "Test Mono", Vst::kDistributable, "Fx", "1.0.0",
           kVstVersionString, Processor::create)
DEF_CLASS2(INLINE_UID_FROM_FUID(kControllerUID), PClassInfo::kManyInstances,
           kVstComponentControllerClass, "Test Mono Controller", 0, "", "1.0.0",
           kVstVersionString, Controller::create)
END_FACTORY
