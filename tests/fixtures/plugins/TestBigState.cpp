// Test Big State: Modular's own test effect whose state is as big as a test chooses, and
// which names its preset, built as TestBigState.vst3. Stereo in, stereo out: it passes
// its input through unchanged. It is what a project's size limit and a sound sheet's
// preset are tested on (docs/graph-persistence.md).
//
// Params:
//   1 Size     automatable, 255 steps, default 0: how big its controls' state is, a
//              whole number of MiB from 0 to 255, read from a value as VST3 reads a
//              param of 255 steps, min(255, floor(value * 256)), and given as one as
//              size / 255; its text is that size, "130 MiB".
//   2 Presets  the program change of its one program list, "Presets": program 0 is
//              "Init", the default, and 1 is "Bright". Its text is the program's name.
// The root unit names that list, so a host reads the preset's name the way VST3 has a
// plugin report one (IUnitInfo).
//
// State: the processor's is "TBIG"; the controls' is "TBGC", the size in MiB and the
// program as int32s, then that many MiB of made-up bytes, byte i being i % 251. A
// controls' state whose bytes run short is refused.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "Fixture.h"
#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ibstream.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioeffect.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

// 0x42, "B", out of the way of the numbers other fixtures take in order.
const FUID kProcessorUID = fixture::classId(0x42, 1);
const FUID kControllerUID = fixture::classId(0x42, 2);

constexpr ParamID kSize = 1;
constexpr ProgramListID kPresets = 2; // its program change param has the list's id
constexpr int32 kMaxSize = 255;
constexpr int32 kMiB = 1024 * 1024;

int32 sizeOf(ParamValue value) {
  return std::min(kMaxSize, static_cast<int32>(value * (kMaxSize + 1)));
}

// The made-up bytes from byte `from` on.
void fill(std::vector<char>& bytes, int64 from) {
  for (std::size_t i = 0; i < bytes.size(); ++i)
    bytes[i] = static_cast<char>((from + static_cast<int64>(i)) % 251);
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

  tresult PLUGIN_API setState(IBStream* state) override {
    char tag[4] = {};
    IBStreamer in(state, kLittleEndian);
    return in.readRaw(tag, 4) == 4 && std::memcmp(tag, "TBIG", 4) == 0 ? kResultOk
                                                                       : kResultFalse;
  }

  tresult PLUGIN_API getState(IBStream* state) override {
    IBStreamer out(state, kLittleEndian);
    out.writeRaw("TBIG", 4);
    return kResultOk;
  }

  tresult PLUGIN_API process(ProcessData& data) override {
    if (fixture::failing) return kResultFalse;
    if (data.numInputs < 1 || data.numOutputs < 1) return kResultOk;
    for (int c = 0; c < 2; ++c)
      std::copy_n(data.inputs[0].channelBuffers32[c], data.numSamples,
                  data.outputs[0].channelBuffers32[c]);
    data.outputs[0].silenceFlags = 0;
    return kResultOk;
  }
};

class Controller : public EditControllerEx1 {
public:
  static FUnknown* create(void*) { return static_cast<IEditController*>(new Controller); }

  tresult PLUGIN_API initialize(FUnknown* context) override {
    const tresult result = EditControllerEx1::initialize(context);
    if (result != kResultOk) return result;
    parameters.addParameter(STR16("Size"), STR16("MiB"), kMaxSize, 0,
                            ParameterInfo::kCanAutomate, kSize);
    addUnit(new Unit(STR16("Root"), kRootUnitId, kNoParentUnitId, kPresets));
    auto* presets = new ProgramList(STR16("Presets"), kPresets, kRootUnitId);
    presets->addProgram(STR16("Init"));
    presets->addProgram(STR16("Bright"));
    addProgramList(presets);
    parameters.addParameter(presets->getParameter());
    fixture::current = this;
    return kResultOk;
  }

  tresult PLUGIN_API terminate() override {
    EditController* self = this;
    fixture::current.compare_exchange_strong(self, nullptr);
    return EditControllerEx1::terminate();
  }

  tresult PLUGIN_API setComponentState(IBStream*) override { return kResultOk; }

  tresult PLUGIN_API getState(IBStream* state) override {
    IBStreamer out(state, kLittleEndian);
    const int32 size = sizeOf(getParamNormalized(kSize));
    out.writeRaw("TBGC", 4);
    out.writeInt32(size);
    out.writeInt32(static_cast<int32>(getParamNormalized(kPresets) + 0.5));
    // A MiB at a time, so the stream grows as a real plugin's would.
    std::vector<char> bytes(kMiB);
    for (int32 m = 0; m < size; ++m) {
      fill(bytes, static_cast<int64>(m) * kMiB);
      if (out.writeRaw(bytes.data(), kMiB) != kMiB) return kResultFalse;
    }
    return kResultOk;
  }

  tresult PLUGIN_API setState(IBStream* state) override {
    IBStreamer in(state, kLittleEndian);
    char tag[4] = {};
    int32 size = 0, program = 0;
    if (in.readRaw(tag, 4) != 4 || std::memcmp(tag, "TBGC", 4) != 0 ||
        !in.readInt32(size) || !in.readInt32(program) || size < 0 || size > kMaxSize ||
        program < 0 || program > 1)
      return kResultFalse;
    std::vector<char> bytes(kMiB), wanted(kMiB);
    for (int32 m = 0; m < size; ++m) {
      if (in.readRaw(bytes.data(), kMiB) != kMiB) return kResultFalse;
      fill(wanted, static_cast<int64>(m) * kMiB);
      if (bytes != wanted) return kResultFalse;
    }
    setParamNormalized(kSize, static_cast<ParamValue>(size) / kMaxSize);
    setParamNormalized(kPresets, program);
    return kResultOk;
  }

  tresult PLUGIN_API getParamStringByValue(ParamID id, ParamValue value,
                                           String128 text) override {
    if (id != kSize) return EditControllerEx1::getParamStringByValue(id, value, text);
    char ascii[32];
    std::snprintf(ascii, sizeof ascii, "%d MiB", static_cast<int>(sizeOf(value)));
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
           kVstAudioEffectClass, "Test Big State", Vst::kDistributable, "Fx",
           "1.0.0", kVstVersionString, Processor::create)
DEF_CLASS2(INLINE_UID_FROM_FUID(kControllerUID), PClassInfo::kManyInstances,
           kVstComponentControllerClass, "Test Big State Controller", 0, "", "1.0.0",
           kVstVersionString, Controller::create)
END_FACTORY
