// PROTOTYPE, throwaway. A tiny deterministic VST3 instrument of Modular's own, the
// fixture research section 4.1 recommends: one sine per held note, no GUI, no params.
//
// Sample n of a note (counted from its note-on frame) is
//   velocity * 0.25 * sin(2 * pi * f * n / rate),  f = 440 * 2^((pitch - 69) / 12),
// computed from the integer n in double, so the output does not depend on where the
// host cuts its blocks. A note-off stops the note at its frame, with no release.
// Both channels carry the same signal.
//
// Built twice: as an instrument ("Instrument|Synth"), and with
// MODULAR_FIXTURE_EFFECT_ONLY as a module whose only class is an effect ("Fx"), to
// check what the node does with a module that holds no instrument.

#include <cmath>
#include <cstdint>

#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/vsttypes.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "public.sdk/source/vst/vsteditcontroller.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

#ifdef MODULAR_FIXTURE_EFFECT_ONLY
const FUID kProcessorUID(0x6D6F6475, 0x6C617246, 0x58303031, 0x00000001);
const FUID kControllerUID(0x6D6F6475, 0x6C617246, 0x58303031, 0x00000002);
#define FIXTURE_NAME "Modular Test Effect"
#define FIXTURE_CATEGORY "Fx"
#else
const FUID kProcessorUID(0x6D6F6475, 0x6C617253, 0x494E4531, 0x00000001);
const FUID kControllerUID(0x6D6F6475, 0x6C617253, 0x494E4531, 0x00000002);
#define FIXTURE_NAME "Modular Test Sine"
#define FIXTURE_CATEGORY "Instrument|Synth"
#endif

constexpr int kVoices = 16;

class SineProcessor : public AudioEffect {
public:
  SineProcessor() { setControllerClass(kControllerUID); }

  static FUnknown* create(void*) { return static_cast<IAudioProcessor*>(new SineProcessor); }

  tresult PLUGIN_API initialize(FUnknown* context) override {
    const tresult result = AudioEffect::initialize(context);
    if (result != kResultOk) return result;
#ifndef MODULAR_FIXTURE_EFFECT_ONLY
    addEventInput(STR16("MIDI In"), 16);
#else
    addAudioInput(STR16("In"), SpeakerArr::kStereo);
#endif
    addAudioOutput(STR16("Out"), SpeakerArr::kStereo);
    return kResultOk;
  }

  tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
                                        SpeakerArrangement* outputs, int32 numOuts) override {
    // Stereo out only.
    if (numOuts == 1 && outputs[0] == SpeakerArr::kStereo)
      return AudioEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
    return kResultFalse;
  }

  tresult PLUGIN_API canProcessSampleSize(int32 size) override {
    return size == kSample32 ? kResultTrue : kResultFalse;
  }

  tresult PLUGIN_API setupProcessing(ProcessSetup& setup) override {
    rate_ = setup.sampleRate;
    return AudioEffect::setupProcessing(setup);
  }

  tresult PLUGIN_API setActive(TBool state) override {
    for (auto& voice : voices_) voice = {};
    // Thread probe: tell the controller, as plugins commonly do here. The host's
    // connection proxy decides whether the message arrives; getTailSamples() reports
    // what happened (1 delivered, 2 refused, 3 no message could be made).
    if (state) {
      probe_ = 3;
      if (auto* message = allocateMessage()) {
        message->setMessageID("activated");
        probe_ = sendMessage(message) == kResultOk ? 1 : 2;
        message->release();
      }
    }
    return AudioEffect::setActive(state);
  }

  uint32 PLUGIN_API getTailSamples() override { return probe_; }

  tresult PLUGIN_API process(ProcessData& data) override {
    if (data.numOutputs < 1 || data.outputs[0].numChannels < 2) return kResultOk;
    float* left = data.outputs[0].channelBuffers32[0];
    float* right = data.outputs[0].channelBuffers32[1];
    const int32 frames = data.numSamples;
    IEventList* events = data.inputEvents;
    const int32 count = events ? events->getEventCount() : 0;
    int32 next = 0;
    for (int32 i = 0; i < frames; ++i) {
      while (next < count) {
        Event e{};
        if (events->getEvent(next, e) != kResultOk) { ++next; continue; }
        if (e.sampleOffset > i) break;
        handle(e);
        ++next;
      }
      double sum = 0;
      for (auto& voice : voices_) {
        if (!voice.on) continue;
        sum += voice.level * std::sin(voice.step * static_cast<double>(voice.n));
        ++voice.n;
      }
      left[i] = right[i] = static_cast<float>(sum);
    }
    while (next < count) { // events at or past the block's end: keep them anyway
      Event e{};
      if (events->getEvent(next++, e) == kResultOk) handle(e);
    }
    data.outputs[0].silenceFlags = 0;
    return kResultOk;
  }

private:
  struct Voice {
    bool on = false;
    int16 channel = 0, pitch = 0;
    double level = 0, step = 0;
    std::uint64_t n = 0;
  };

  void handle(const Event& e) {
    if (e.type == Event::kNoteOnEvent && e.noteOn.velocity > 0) {
      for (auto& voice : voices_) {
        if (voice.on) continue;
        const double f = 440.0 * std::pow(2.0, (e.noteOn.pitch - 69) / 12.0);
        voice = {true, e.noteOn.channel, e.noteOn.pitch, e.noteOn.velocity * 0.25,
                 2.0 * 3.141592653589793 * f / rate_, 0};
        return;
      }
    } else if (e.type == Event::kNoteOffEvent ||
               (e.type == Event::kNoteOnEvent && e.noteOn.velocity == 0)) {
      const int16 channel = e.type == Event::kNoteOffEvent ? e.noteOff.channel : e.noteOn.channel;
      const int16 pitch = e.type == Event::kNoteOffEvent ? e.noteOff.pitch : e.noteOn.pitch;
      for (auto& voice : voices_)
        if (voice.on && voice.channel == channel && voice.pitch == pitch) {
          voice.on = false;
          return; // oldest-matching first: voices are taken in order
        }
    }
  }

  double rate_ = 48000;
  uint32 probe_ = 0;
  Voice voices_[kVoices];
};

class SineController : public EditController {
public:
  static FUnknown* create(void*) { return static_cast<IEditController*>(new SineController); }
  tresult PLUGIN_API notify(IMessage*) override { return kResultOk; }
};

} // namespace

bool InitModule() { return true; }
bool DeinitModule() { return true; }

BEGIN_FACTORY_DEF("Modular prototype", "", "")
DEF_CLASS2(INLINE_UID_FROM_FUID(kProcessorUID), PClassInfo::kManyInstances, kVstAudioEffectClass,
           FIXTURE_NAME, Vst::kDistributable, FIXTURE_CATEGORY, "0.0.1", kVstVersionString,
           SineProcessor::create)
DEF_CLASS2(INLINE_UID_FROM_FUID(kControllerUID), PClassInfo::kManyInstances,
           kVstComponentControllerClass, FIXTURE_NAME " Controller", 0, "", "0.0.1",
           kVstVersionString, SineController::create)
END_FACTORY
