// Test Synth: Modular's own test instrument, built as TestSynth.vst3. Its output is a
// formula of the frames it is handed, never of where the host cuts its blocks, so a
// test can predict every sample.
//
// Notes. A note's frame n (n = 0 at its note-on's frame) sounds
//   level * sin(step * n),
//   level = velocity * 0.25 (velocity being the note-on's, 0 to 1),
//   step  = 2 * 3.141592653589793 * 440 * 2^((pitch - 69) / 12) / rate.
// A note-off, or a note-on at velocity 0, ends the oldest sounding note of its channel
// and pitch at its frame, with no release, unless the sustain is on: the note is then
// held, and every held note ends on the frame the sustain goes off. Up to 16 notes
// sound at once; a note-on beyond them is ignored. On a frame the params come first,
// then the sustain's release, then the notes.
//
// Params, each normalized and read as Fixture.h's ParamLine reads them:
//   1 Level       automatable, default 1
//   2 Sustain     CC 64, default 0, on from one half
//   3 Mod Wheel   CC 1, default 0
//   4 Volume      CC 7, default 1
//   5 Pan         CC 10, default 0.5
//   6 Expression  CC 11, default 1
//   7 Pitch Bend  the pitch wheel, default 0.5
//   8 Pressure    channel pressure, default 0
// Params 2 to 8 are hidden and not automatable, as real plugins keep their MIDI
// controllers' params; the IMidiMapping maps each controller to its param on every
// channel. Each output frame is, in double and in this order,
//   gain  = Level * Volume * Expression * (1 - Mod / 2) * (1 - Pressure / 4)
//           * (0.5 + Bend)
//   left  = float(gain * min(1, 2 * (1 - Pan)) * sum)
//   right = float(gain * min(1, 2 * Pan) * sum)
// where sum is the sounding notes' sum in double, in the order of the voices they took
// (a note takes the first free).
//
// Buses: notes on one event input, stereo on the main output, and an auxiliary stereo
// output that plays the same, which a host leaves unused.
//
// State: the processor's is "TSYN", version 1, the eight params' values as doubles in
// order and the 16 bytes "Modular fixture."; the controller's is "TSYC" and a made-up
// int32, 7. A processor state with another tag or version is refused.
//
// It refuses to set up processing at 11025 Hz, so a test can see a plugin refuse a
// rate, and takes Fixture.h's hooks.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "Fixture.h"
#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioeffect.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

const FUID kProcessorUID = fixture::classId(1, 1);
const FUID kControllerUID = fixture::classId(1, 2);

// The params' ids, as the header lists them.
enum : ParamID { pLevel = 1, pSustain, pModWheel, pVolume, pPan, pExpression, pBend,
                 pPressure };
constexpr int kParams = 8;
constexpr double kDefaults[kParams] = {1, 0, 0, 1, 0.5, 1, 0.5, 0};
constexpr int kVoices = 16;
constexpr SampleRate kRefusedRate = 11025;
constexpr char kPadding[16] = {'M', 'o', 'd', 'u', 'l', 'a', 'r', ' ',
                               'f', 'i', 'x', 't', 'u', 'r', 'e', '.'};

bool readValues(IBStream* state, double (&values)[kParams]) {
  IBStreamer in(state, kLittleEndian);
  char tag[4] = {};
  int32 version = 0;
  if (in.readRaw(tag, 4) != 4 || std::memcmp(tag, "TSYN", 4) != 0) return false;
  if (!in.readInt32(version) || version != 1) return false;
  double read[kParams] = {};
  for (auto& value : read)
    if (!in.readDouble(value)) return false;
  char padding[sizeof kPadding] = {};
  if (in.readRaw(padding, sizeof padding) != sizeof padding) return false;
  std::copy(std::begin(read), std::end(read), std::begin(values));
  return true;
}

class Processor : public AudioEffect {
public:
  Processor() {
    setControllerClass(kControllerUID);
    std::copy(std::begin(kDefaults), std::end(kDefaults), std::begin(values_));
  }

  static FUnknown* create(void*) { return static_cast<IAudioProcessor*>(new Processor); }

  tresult PLUGIN_API initialize(FUnknown* context) override {
    const tresult result = AudioEffect::initialize(context);
    if (result != kResultOk) return result;
    addEventInput(STR16("MIDI In"), 16);
    addAudioOutput(STR16("Out"), SpeakerArr::kStereo);
    addAudioOutput(STR16("Aux"), SpeakerArr::kStereo, BusTypes::kAux, 0);
    return kResultOk;
  }

  tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
                                        SpeakerArrangement* outputs,
                                        int32 numOuts) override {
    if (numOuts == 2 && outputs[0] == SpeakerArr::kStereo &&
        outputs[1] == SpeakerArr::kStereo)
      return AudioEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
    return kResultFalse;
  }

  tresult PLUGIN_API canProcessSampleSize(int32 size) override {
    return size == kSample32 ? kResultTrue : kResultFalse;
  }

  tresult PLUGIN_API setupProcessing(ProcessSetup& setup) override {
    if (setup.sampleRate == kRefusedRate) return kResultFalse;
    rate_ = setup.sampleRate;
    return AudioEffect::setupProcessing(setup);
  }

  tresult PLUGIN_API setActive(TBool state) override {
    for (auto& voice : voices_) voice = {};
    return AudioEffect::setActive(state);
  }

  tresult PLUGIN_API setState(IBStream* state) override {
    return readValues(state, values_) ? kResultOk : kResultFalse;
  }

  tresult PLUGIN_API getState(IBStream* state) override {
    IBStreamer out(state, kLittleEndian);
    out.writeRaw("TSYN", 4);
    out.writeInt32(1);
    for (const double value : values_) out.writeDouble(value);
    out.writeRaw(kPadding, sizeof kPadding);
    return kResultOk;
  }

  tresult PLUGIN_API process(ProcessData& data) override {
    if (fixture::failing) return kResultFalse;
    fixture::ParamLine lines[kParams];
    for (int p = 0; p < kParams; ++p)
      lines[p].begin(data.inputParameterChanges, pLevel + p, values_[p]);
    if (data.numOutputs < 1 || data.outputs[0].numChannels < 2) return kResultOk;
    float* left = data.outputs[0].channelBuffers32[0];
    float* right = data.outputs[0].channelBuffers32[1];
    IEventList* events = data.inputEvents;
    const int32 count = events ? events->getEventCount() : 0;
    int32 next = 0;
    for (int32 i = 0; i < data.numSamples; ++i) {
      double at[kParams];
      for (int p = 0; p < kParams; ++p) at[p] = lines[p].at(i);
      const bool sustained = at[pSustain - 1] >= 0.5;
      if (!sustained)
        for (auto& voice : voices_)
          if (voice.held) voice = {};
      for (; next < count; ++next) {
        Event e{};
        if (events->getEvent(next, e) != kResultOk) continue;
        if (e.sampleOffset > i) break;
        handle(e, sustained);
      }
      double sum = 0;
      for (auto& voice : voices_) {
        if (!voice.on) continue;
        sum += voice.level * std::sin(voice.step * static_cast<double>(voice.n));
        ++voice.n;
      }
      const double gain = at[pLevel - 1] * at[pVolume - 1] * at[pExpression - 1] *
                          (1 - at[pModWheel - 1] / 2) * (1 - at[pPressure - 1] / 4) *
                          (0.5 + at[pBend - 1]);
      const double pan = at[pPan - 1];
      left[i] = static_cast<float>(gain * std::min(1.0, 2 * (1 - pan)) * sum);
      right[i] = static_cast<float>(gain * std::min(1.0, 2 * pan) * sum);
    }
    for (; next < count; ++next) { // at or past the block's end: keep them anyway
      Event e{};
      if (events->getEvent(next, e) == kResultOk) handle(e, false);
    }
    for (int p = 0; p < kParams; ++p) values_[p] = lines[p].end();
    if (data.numOutputs > 1 && data.outputs[1].numChannels >= 2)
      for (int c = 0; c < 2; ++c)
        std::copy_n(data.outputs[0].channelBuffers32[c], data.numSamples,
                    data.outputs[1].channelBuffers32[c]);
    data.outputs[0].silenceFlags = 0;
    return kResultOk;
  }

private:
  struct Voice {
    bool on = false;
    bool held = false; // its note-off came while the sustain was on
    int16 channel = 0, pitch = 0;
    double level = 0, step = 0;
    std::int64_t n = 0; // frames since the note-on
  };

  void handle(const Event& e, bool sustained) {
    if (e.type == Event::kNoteOnEvent && e.noteOn.velocity > 0) {
      for (auto& voice : voices_) {
        if (voice.on) continue;
        const double f = 440.0 * std::pow(2.0, (e.noteOn.pitch - 69) / 12.0);
        voice = {true, false, e.noteOn.channel, e.noteOn.pitch, e.noteOn.velocity * 0.25,
                 2.0 * 3.141592653589793 * f / rate_, 0};
        return;
      }
    } else if (e.type == Event::kNoteOffEvent || e.type == Event::kNoteOnEvent) {
      const bool off = e.type == Event::kNoteOffEvent;
      const int16 channel = off ? e.noteOff.channel : e.noteOn.channel;
      const int16 pitch = off ? e.noteOff.pitch : e.noteOn.pitch;
      for (auto& voice : voices_)
        if (voice.on && !voice.held && voice.channel == channel && voice.pitch == pitch) {
          if (sustained)
            voice.held = true; // voices are taken in order, so this is the oldest
          else
            voice = {};
          return;
        }
    }
  }

  double rate_ = 48000;
  double values_[kParams];
  Voice voices_[kVoices];
};

class Controller : public EditController, public IMidiMapping {
public:
  static FUnknown* create(void*) { return static_cast<IEditController*>(new Controller); }

  tresult PLUGIN_API initialize(FUnknown* context) override {
    const tresult result = EditController::initialize(context);
    if (result != kResultOk) return result;
    constexpr int32 kHidden = ParameterInfo::kIsHidden;
    parameters.addParameter(STR16("Level"), nullptr, 0, kDefaults[0],
                            ParameterInfo::kCanAutomate, pLevel);
    parameters.addParameter(STR16("Sustain"), nullptr, 1, kDefaults[1], kHidden,
                            pSustain);
    parameters.addParameter(STR16("Mod Wheel"), nullptr, 0, kDefaults[2], kHidden,
                            pModWheel);
    parameters.addParameter(STR16("Volume"), nullptr, 0, kDefaults[3], kHidden, pVolume);
    parameters.addParameter(STR16("Pan"), nullptr, 0, kDefaults[4], kHidden, pPan);
    parameters.addParameter(STR16("Expression"), nullptr, 0, kDefaults[5], kHidden,
                            pExpression);
    parameters.addParameter(STR16("Pitch Bend"), nullptr, 0, kDefaults[6], kHidden,
                            pBend);
    parameters.addParameter(STR16("Pressure"), nullptr, 0, kDefaults[7], kHidden,
                            pPressure);
    fixture::current = this;
    return kResultOk;
  }

  tresult PLUGIN_API terminate() override {
    EditController* self = this;
    fixture::current.compare_exchange_strong(self, nullptr);
    return EditController::terminate();
  }

  tresult PLUGIN_API setComponentState(IBStream* state) override {
    double values[kParams] = {};
    if (!readValues(state, values)) return kResultFalse;
    for (int p = 0; p < kParams; ++p) setParamNormalized(pLevel + p, values[p]);
    return kResultOk;
  }

  tresult PLUGIN_API getState(IBStream* state) override {
    IBStreamer out(state, kLittleEndian);
    out.writeRaw("TSYC", 4);
    out.writeInt32(7);
    return kResultOk;
  }

  tresult PLUGIN_API setState(IBStream* state) override {
    IBStreamer in(state, kLittleEndian);
    char tag[4] = {};
    int32 made = 0;
    if (in.readRaw(tag, 4) != 4 || std::memcmp(tag, "TSYC", 4) != 0) return kResultFalse;
    return in.readInt32(made) && made == 7 ? kResultOk : kResultFalse;
  }

  tresult PLUGIN_API getMidiControllerAssignment(int32 busIndex, int16 /*channel*/,
                                                 CtrlNumber controller,
                                                 ParamID& id) override {
    if (busIndex != 0) return kResultFalse;
    switch (controller) {
    case kCtrlSustainOnOff: id = pSustain; return kResultTrue;
    case kCtrlModWheel: id = pModWheel; return kResultTrue;
    case kCtrlVolume: id = pVolume; return kResultTrue;
    case kCtrlPan: id = pPan; return kResultTrue;
    case kCtrlExpression: id = pExpression; return kResultTrue;
    case kPitchBend: id = pBend; return kResultTrue;
    case kAfterTouch: id = pPressure; return kResultTrue;
    default: return kResultFalse;
    }
  }

  OBJ_METHODS(Controller, EditController)
  DEFINE_INTERFACES
    DEF_INTERFACE(IMidiMapping)
  END_DEFINE_INTERFACES(EditController)
  REFCOUNT_METHODS(EditController)
};

} // namespace

bool InitModule() { return true; }
bool DeinitModule() { return true; }

BEGIN_FACTORY_DEF("Modular Tests", "", "")
DEF_CLASS2(INLINE_UID_FROM_FUID(kProcessorUID), PClassInfo::kManyInstances,
           kVstAudioEffectClass, "Test Synth", Vst::kDistributable, "Instrument|Synth",
           "1.0.0", kVstVersionString, Processor::create)
DEF_CLASS2(INLINE_UID_FROM_FUID(kControllerUID), PClassInfo::kManyInstances,
           kVstComponentControllerClass, "Test Synth Controller", 0, "", "1.0.0",
           kVstVersionString, Controller::create)
END_FACTORY
