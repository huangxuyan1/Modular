// Modular's own test instrument for VST3 instrument hosting, built as several bundles
// (CMakeLists.txt here). Its output is a formula of the frames it is given, never of
// where the host cuts its blocks, so a test can predict every sample:
//
//   a note's frame n (n = 0 at its note-on's frame) sounds
//     level * sin(step * (n - L)) from n = L on, and 0 before,
//   level = velocity * 0.25 (velocity being the note-on's, 0 to 1),
//   step  = 2 * 3.141592653589793 * 440 * 2^((pitch - 69) / 12) / rate,
//   L     = the latency the bundle reports (0, or 37 for ModularTestLatent).
//
// Each output frame, on both channels, is float(volume * sum), the sum of its sounding
// notes in double, in the order of the voices they took (a note takes the first free).
// A note-off, or a note-on at velocity 0, ends the oldest sounding note of its channel
// and pitch at its frame, with no release. Up to 16 notes sound at once; a note-on
// beyond them is ignored.
//
// Volume is one param (id 1, normalized 0 to 1, default 1), mapped to MIDI CC 7 on every
// channel through IMidiMapping. Its points in a block are read as the VST3 headers
// describe them: the value is exact at each point and runs in a straight line from the
// previous point, or from the value the block began with at frame 0. So a host that
// wants a step at frame k sends the old value at k - 1 and the new value at k; a host
// that sends only the new value at k gets a ramp over frames 0 to k.
//
// It refuses to set up processing at 11025 Hz, so a test can see a plugin refuse a
// rate, and it reports MODULAR_FIXTURE_TAIL frames of tail, which nothing reads yet.
//
// A thread probe for research ticket 5 (prototype-notes.md, Q4): the processor notes
// the thread of setupProcessing, setActive(true), its first process and
// setActive(false), and on setActive(true) sends its controller a text message, as
// real plugins commonly do; the controller notes the thread it arrived on. A test
// reads them through the exported ModularFixtureThreads; nothing in the sound
// depends on them.

#include <atomic>
#include <cmath>
#include <cstdint>
#include <string_view>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/vsttypes.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "public.sdk/source/vst/vsteditcontroller.h"

#ifndef MODULAR_FIXTURE_LATENCY
#define MODULAR_FIXTURE_LATENCY 0
#endif
#ifndef MODULAR_FIXTURE_TAIL
#define MODULAR_FIXTURE_TAIL 0
#endif

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

// "moduTest" then the variant: each bundle's classes have their own ids.
const FUID kProcessorUID(0x6D6F6475, 0x54657374, MODULAR_FIXTURE_VARIANT, 1);
const FUID kControllerUID(0x6D6F6475, 0x54657374, MODULAR_FIXTURE_VARIANT, 2);

#if defined(MODULAR_FIXTURE_EFFECT_ONLY)
#define FIXTURE_NAME "Modular Test Effect"
#define FIXTURE_CATEGORY "Fx"
#elif MODULAR_FIXTURE_LATENCY > 0
#define FIXTURE_NAME "Modular Test Latent"
#define FIXTURE_CATEGORY "Instrument|Synth"
#else
#define FIXTURE_NAME "Modular Test Sine"
#define FIXTURE_CATEGORY "Instrument|Synth"
#endif

// What the thread probe saw, for this module: each a Windows thread id, 0 for none.
struct Threads {
  std::atomic<unsigned long> setup{0}, activate{0}, process{0}, deactivate{0},
      notified{0};
  std::atomic<int> messages{0};
};
Threads seen;

constexpr char kActivated[] = "modular.activated";

constexpr ParamID kVolume = 1;
constexpr int kVoices = 16;
constexpr SampleRate kRefusedRate = 11025;

class Processor : public AudioEffect {
public:
  Processor() { setControllerClass(kControllerUID); }

  static FUnknown* create(void*) { return static_cast<IAudioProcessor*>(new Processor); }

  tresult PLUGIN_API initialize(FUnknown* context) override {
    const tresult result = AudioEffect::initialize(context);
    if (result != kResultOk) return result;
#ifdef MODULAR_FIXTURE_EFFECT_ONLY
    addAudioInput(STR16("In"), SpeakerArr::kStereo);
#else
    addEventInput(STR16("MIDI In"), 16);
#endif
    addAudioOutput(STR16("Out"), SpeakerArr::kStereo);
    return kResultOk;
  }

  tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
                                        SpeakerArrangement* outputs,
                                        int32 numOuts) override {
    if (numOuts == 1 && outputs[0] == SpeakerArr::kStereo)
      return AudioEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
    return kResultFalse;
  }

  tresult PLUGIN_API canProcessSampleSize(int32 size) override {
    return size == kSample32 ? kResultTrue : kResultFalse;
  }

  tresult PLUGIN_API setupProcessing(ProcessSetup& setup) override {
    seen.setup = GetCurrentThreadId();
    if (setup.sampleRate == kRefusedRate) return kResultFalse;
    rate_ = setup.sampleRate;
    return AudioEffect::setupProcessing(setup);
  }

  tresult PLUGIN_API setActive(TBool state) override {
    (state ? seen.activate : seen.deactivate) = GetCurrentThreadId();
    for (auto& voice : voices_) voice = {};
    const tresult result = AudioEffect::setActive(state);
    if (state) sendTextMessage(kActivated);
    return result;
  }

  uint32 PLUGIN_API getLatencySamples() override { return MODULAR_FIXTURE_LATENCY; }
  uint32 PLUGIN_API getTailSamples() override { return MODULAR_FIXTURE_TAIL; }

  tresult PLUGIN_API process(ProcessData& data) override {
    unsigned long none = 0;
    seen.process.compare_exchange_strong(none, GetCurrentThreadId());
    IParamValueQueue* volume = volumeQueue(data.inputParameterChanges);
    const int32 points = volume ? volume->getPointCount() : 0;
    if (data.numOutputs < 1 || data.outputs[0].numChannels < 2) return kResultOk;
    float* left = data.outputs[0].channelBuffers32[0];
    float* right = data.outputs[0].channelBuffers32[1];
    IEventList* events = data.inputEvents;
    const int32 count = events ? events->getEventCount() : 0;
    int32 next = 0, point = 0;
    double fromFrame = 0, fromValue = volume_; // the line the volume is on
    for (int32 i = 0; i < data.numSamples; ++i) {
      for (; next < count; ++next) {
        Event e{};
        if (events->getEvent(next, e) != kResultOk) continue;
        if (e.sampleOffset > i) break;
        handle(e);
      }
      int32 at = 0;
      ParamValue value = 0;
      for (; point < points; ++point) {
        if (volume->getPoint(point, at, value) != kResultOk || at > i) break;
        fromFrame = at;
        fromValue = value;
      }
      double gain = fromValue;
      if (point < points && volume->getPoint(point, at, value) == kResultOk && at > i)
        gain = fromValue + (value - fromValue) * (i - fromFrame) / (at - fromFrame);
      double sum = 0;
      for (auto& voice : voices_) {
        if (!voice.on) continue;
        if (voice.n >= 0) sum += voice.level * std::sin(voice.step * voice.n);
        ++voice.n;
      }
      left[i] = right[i] = static_cast<float>(gain * sum);
    }
    for (; next < count; ++next) { // at or past the block's end: keep them anyway
      Event e{};
      if (events->getEvent(next, e) == kResultOk) handle(e);
    }
    volume_ = fromValue;
    for (; point < points; ++point) {
      int32 at = 0;
      ParamValue value = 0;
      if (volume->getPoint(point, at, value) == kResultOk) volume_ = value;
    }
    data.outputs[0].silenceFlags = 0;
    return kResultOk;
  }

private:
  struct Voice {
    bool on = false;
    int16 channel = 0, pitch = 0;
    double level = 0, step = 0;
    std::int64_t n = 0; // frames since the note-on, less the latency
  };

  static IParamValueQueue* volumeQueue(IParameterChanges* changes) {
    if (!changes) return nullptr;
    for (int32 i = 0; i < changes->getParameterCount(); ++i) {
      IParamValueQueue* queue = changes->getParameterData(i);
      if (queue && queue->getParameterId() == kVolume) return queue;
    }
    return nullptr;
  }

  void handle(const Event& e) {
    if (e.type == Event::kNoteOnEvent && e.noteOn.velocity > 0) {
      for (auto& voice : voices_) {
        if (voice.on) continue;
        const double f = 440.0 * std::pow(2.0, (e.noteOn.pitch - 69) / 12.0);
        voice = {true, e.noteOn.channel, e.noteOn.pitch, e.noteOn.velocity * 0.25,
                 2.0 * 3.141592653589793 * f / rate_, -MODULAR_FIXTURE_LATENCY};
        return;
      }
    } else if (e.type == Event::kNoteOffEvent || e.type == Event::kNoteOnEvent) {
      const bool off = e.type == Event::kNoteOffEvent;
      const int16 channel = off ? e.noteOff.channel : e.noteOn.channel;
      const int16 pitch = off ? e.noteOff.pitch : e.noteOn.pitch;
      for (auto& voice : voices_)
        if (voice.on && voice.channel == channel && voice.pitch == pitch) {
          voice.on = false; // voices are taken in order, so this is the oldest
          return;
        }
    }
  }

  double rate_ = 48000;
  ParamValue volume_ = 1;
  Voice voices_[kVoices];
};

class Controller : public EditController, public IMidiMapping {
public:
  static FUnknown* create(void*) { return static_cast<IEditController*>(new Controller); }

  tresult PLUGIN_API initialize(FUnknown* context) override {
    const tresult result = EditController::initialize(context);
    if (result != kResultOk) return result;
    parameters.addParameter(STR16("Volume"), nullptr, 0, 1.0, ParameterInfo::kCanAutomate,
                            kVolume);
    return kResultOk;
  }

  tresult receiveText(const char8* text) override {
    if (std::string_view(text) == kActivated) {
      seen.notified = GetCurrentThreadId();
      ++seen.messages;
    }
    return kResultOk;
  }

  tresult PLUGIN_API getMidiControllerAssignment(int32 busIndex, int16 /*channel*/,
                                                 CtrlNumber controller,
                                                 ParamID& id) override {
    if (busIndex != 0 || controller != kCtrlVolume) return kResultFalse;
    id = kVolume;
    return kResultTrue;
  }

  OBJ_METHODS(Controller, EditController)
  DEFINE_INTERFACES
    DEF_INTERFACE(IMidiMapping)
  END_DEFINE_INTERFACES(EditController)
  REFCOUNT_METHODS(EditController)
};

} // namespace

// The thread probe's report, as test_daw_plugin.cpp reads it; with `reset` set it
// clears the record after reporting it.
struct ModularFixtureThreadReport {
  unsigned long setup, activate, process, deactivate, notified;
  int messages;
};

extern "C" __declspec(dllexport) void ModularFixtureThreads(ModularFixtureThreadReport* out,
                                                            int reset) {
  *out = {seen.setup, seen.activate, seen.process, seen.deactivate, seen.notified,
          seen.messages};
  if (!reset) return;
  for (auto* thread : {&seen.setup, &seen.activate, &seen.process, &seen.deactivate,
                       &seen.notified})
    *thread = 0;
  seen.messages = 0;
}

bool InitModule() { return true; }
bool DeinitModule() { return true; }

BEGIN_FACTORY_DEF("Modular tests", "", "")
DEF_CLASS2(INLINE_UID_FROM_FUID(kProcessorUID), PClassInfo::kManyInstances,
           kVstAudioEffectClass, FIXTURE_NAME, Vst::kDistributable, FIXTURE_CATEGORY,
           "0.0.1", kVstVersionString, Processor::create)
DEF_CLASS2(INLINE_UID_FROM_FUID(kControllerUID), PClassInfo::kManyInstances,
           kVstComponentControllerClass, FIXTURE_NAME " Controller", 0, "", "0.0.1",
           kVstVersionString, Controller::create)
END_FACTORY
