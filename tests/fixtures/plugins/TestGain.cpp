// Test Gain: Modular's own test effect with a gain and a bypass, built as
// TestGain.vst3. Stereo in, stereo out, and a stereo side-chain input it mixes in:
//
//   out = in, while Bypass is on (from one half),
//   out = float(2 * Gain * (in + side)), in double, otherwise,
//
// with Gain and Bypass read on each frame as Fixture.h's ParamLine reads them. A host
// that feeds the side-chain silence hears float(2 * Gain * in).
//
// Params: 1 Gain (automatable, default 0.5, which is unity), its text the gain in
// decibels to one place, "-6.0 dB", or "-inf dB" at 0; 2 Bypass (automatable, two
// steps, default 0), the plugin's bypass param. It has no window of its own.
//
// State: the processor's is "TGAN" and the two values as doubles; the controller has
// none of its own. It takes Fixture.h's hooks.

#include <cmath>
#include <cstdio>
#include <cstring>

#include "Fixture.h"
#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ibstream.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioeffect.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

const FUID kProcessorUID = fixture::classId(3, 1);
const FUID kControllerUID = fixture::classId(3, 2);

constexpr ParamID kGain = 1, kBypass = 2;

bool readValues(IBStream* state, double& gain, double& bypass) {
  IBStreamer in(state, kLittleEndian);
  char tag[4] = {};
  if (in.readRaw(tag, 4) != 4 || std::memcmp(tag, "TGAN", 4) != 0) return false;
  return in.readDouble(gain) && in.readDouble(bypass);
}

class Processor : public AudioEffect {
public:
  Processor() { setControllerClass(kControllerUID); }

  static FUnknown* create(void*) { return static_cast<IAudioProcessor*>(new Processor); }

  tresult PLUGIN_API initialize(FUnknown* context) override {
    const tresult result = AudioEffect::initialize(context);
    if (result != kResultOk) return result;
    addAudioInput(STR16("In"), SpeakerArr::kStereo);
    addAudioInput(STR16("Side"), SpeakerArr::kStereo, BusTypes::kAux, 0);
    addAudioOutput(STR16("Out"), SpeakerArr::kStereo);
    return kResultOk;
  }

  tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
                                        SpeakerArrangement* outputs,
                                        int32 numOuts) override {
    if (numIns == 2 && numOuts == 1 && inputs[0] == SpeakerArr::kStereo &&
        inputs[1] == SpeakerArr::kStereo && outputs[0] == SpeakerArr::kStereo)
      return AudioEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
    return kResultFalse;
  }

  tresult PLUGIN_API canProcessSampleSize(int32 size) override {
    return size == kSample32 ? kResultTrue : kResultFalse;
  }

  tresult PLUGIN_API setState(IBStream* state) override {
    return readValues(state, gain_, bypass_) ? kResultOk : kResultFalse;
  }

  tresult PLUGIN_API getState(IBStream* state) override {
    IBStreamer out(state, kLittleEndian);
    out.writeRaw("TGAN", 4);
    out.writeDouble(gain_);
    out.writeDouble(bypass_);
    return kResultOk;
  }

  tresult PLUGIN_API process(ProcessData& data) override {
    if (fixture::failing) return kResultFalse;
    fixture::ParamLine gain, bypass;
    gain.begin(data.inputParameterChanges, kGain, gain_);
    bypass.begin(data.inputParameterChanges, kBypass, bypass_);
    if (data.numInputs < 2 || data.numOutputs < 1) return kResultOk;
    for (int32 i = 0; i < data.numSamples; ++i) {
      const double g = gain.at(i);
      const bool off = bypass.at(i) >= 0.5;
      for (int c = 0; c < 2; ++c) {
        const float in = data.inputs[0].channelBuffers32[c][i];
        const float side = data.inputs[1].channelBuffers32[c][i];
        data.outputs[0].channelBuffers32[c][i] =
            off ? in
                : static_cast<float>(2 * g * (static_cast<double>(in) + side));
      }
    }
    gain_ = gain.end();
    bypass_ = bypass.end();
    data.outputs[0].silenceFlags = 0;
    return kResultOk;
  }

private:
  double gain_ = 0.5, bypass_ = 0;
};

class Controller : public EditController {
public:
  static FUnknown* create(void*) { return static_cast<IEditController*>(new Controller); }

  tresult PLUGIN_API initialize(FUnknown* context) override {
    const tresult result = EditController::initialize(context);
    if (result != kResultOk) return result;
    parameters.addParameter(STR16("Gain"), STR16("dB"), 0, 0.5,
                            ParameterInfo::kCanAutomate, kGain);
    parameters.addParameter(STR16("Bypass"), nullptr, 1, 0,
                            ParameterInfo::kCanAutomate | ParameterInfo::kIsBypass,
                            kBypass);
    fixture::current = this;
    return kResultOk;
  }

  tresult PLUGIN_API terminate() override {
    EditController* self = this;
    fixture::current.compare_exchange_strong(self, nullptr);
    return EditController::terminate();
  }

  tresult PLUGIN_API setComponentState(IBStream* state) override {
    double gain = 0, bypass = 0;
    if (!readValues(state, gain, bypass)) return kResultFalse;
    setParamNormalized(kGain, gain);
    setParamNormalized(kBypass, bypass);
    return kResultOk;
  }

  tresult PLUGIN_API getParamStringByValue(ParamID id, ParamValue value,
                                           String128 text) override {
    if (id != kGain) return EditController::getParamStringByValue(id, value, text);
    char ascii[32];
    if (value <= 0)
      std::snprintf(ascii, sizeof ascii, "-inf dB");
    else
      std::snprintf(ascii, sizeof ascii, "%.1f dB", 20 * std::log10(2 * value));
    int i = 0;
    for (; ascii[i] && i < 127; ++i) text[i] = static_cast<TChar>(ascii[i]);
    text[i] = 0;
    return kResultTrue;
  }
};

} // namespace

bool InitModule() { return true; }
bool DeinitModule() { return true; }

BEGIN_FACTORY_DEF("Modular Tests", "", "")
DEF_CLASS2(INLINE_UID_FROM_FUID(kProcessorUID), PClassInfo::kManyInstances,
           kVstAudioEffectClass, "Test Gain", Vst::kDistributable, "Fx|Dynamics", "1.0.0",
           kVstVersionString, Processor::create)
DEF_CLASS2(INLINE_UID_FROM_FUID(kControllerUID), PClassInfo::kManyInstances,
           kVstComponentControllerClass, "Test Gain Controller", 0, "", "1.0.0",
           kVstVersionString, Controller::create)
END_FACTORY
