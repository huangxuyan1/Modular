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
//
// Its own window: a child window of the class "ModularTestSynthWindow", 320 x 120 when
// it opens, which a person may resize to any size from 200 x 100 up (a smaller one is
// taken as that). At a size w x h it has three areas, each a rectangle from its left
// and top up to, not including, its right and bottom:
//   Level   x 10 to w - 10, y 10 to 40. A press at x begins an edit of Level and sets
//           it to (x - 10) / (w - 21), clamped to 0 to 1; each move while pressed sets
//           it again when that changes it; the release ends the edit. So a drag is
//           beginEdit, performEdit for each value and endEdit, as real plugins do.
//           Removed mid-drag, it leaves the edit open, as a careless plugin may.
//   Change  x 10 to w / 2 - 5, y 50 to 80. A click is a change that is no param, as a
//           sample loaded: the controller says it is dirty (setDirty).
//   Grow    x w / 2 + 5 to w - 10, y 50 to 80. A click asks the host for 40 more pixels
//           of height (IPlugFrame::resizeView).
// The hook ModularFixtureWindowFails(1), exported by this bundle alone, makes the
// window refuse to attach, as one that will not open; 0 lets it attach again.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "Fixture.h"
#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioeffect.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

extern "C" IMAGE_DOS_HEADER __ImageBase; // this bundle's own module

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

// Set by ModularFixtureWindowFails: while set, the window refuses to attach.
std::atomic<bool> windowFails{false};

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

// The plugin's own window, as the header lays it out: a child window of the host's,
// whose presses edit Level, say the plugin is dirty, or ask the host to grow it.
class Window : public EditorView {
public:
  static constexpr int32 kWidth = 320, kHeight = 120, kMinWidth = 200, kMinHeight = 100;
  static constexpr wchar_t kClass[] = L"ModularTestSynthWindow";

  explicit Window(EditController* controller) : EditorView(controller) {
    rect = ViewRect(0, 0, kWidth, kHeight);
  }

  tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override {
    return FIDStringsEqual(type, kPlatformTypeHWND) ? kResultTrue : kResultFalse;
  }

  tresult PLUGIN_API attached(void* parent, FIDString type) override {
    if (windowFails || !parent) return kResultFalse;
    registerClass();
    hwnd_ = CreateWindowExW(0, kClass, L"Test Synth", WS_CHILD | WS_VISIBLE, 0, 0,
                            rect.getWidth(), rect.getHeight(), static_cast<HWND>(parent),
                            nullptr, module(), this);
    if (!hwnd_) return kResultFalse;
    return EditorView::attached(parent, type);
  }

  tresult PLUGIN_API removed() override {
    if (dragging_) { // the edit left open, for the host to end
      dragging_ = false;
      if (GetCapture() == hwnd_) ReleaseCapture();
    }
    if (hwnd_) DestroyWindow(hwnd_);
    hwnd_ = nullptr;
    UnregisterClassW(kClass, module()); // fails, harmlessly, while another is open
    return EditorView::removed();
  }

  tresult PLUGIN_API canResize() override { return kResultTrue; }

  tresult PLUGIN_API checkSizeConstraint(ViewRect* asked) override {
    if (!asked) return kInvalidArgument;
    asked->right = asked->left + std::max(asked->getWidth(), kMinWidth);
    asked->bottom = asked->top + std::max(asked->getHeight(), kMinHeight);
    return kResultTrue;
  }

  tresult PLUGIN_API onSize(ViewRect* size) override {
    const tresult result = EditorView::onSize(size);
    if (hwnd_)
      SetWindowPos(hwnd_, nullptr, 0, 0, rect.getWidth(), rect.getHeight(),
                   SWP_NOZORDER | SWP_NOACTIVATE);
    return result;
  }

  static void unregisterClass() { UnregisterClassW(kClass, module()); }

private:
  static HINSTANCE module() { return reinterpret_cast<HINSTANCE>(&__ImageBase); }

  static void registerClass() {
    WNDCLASSW type{};
    type.lpfnWndProc = &Window::message;
    type.hInstance = module();
    type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    type.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    type.lpszClassName = kClass;
    RegisterClassW(&type); // fails, harmlessly, while one is registered
  }

  static LRESULT CALLBACK message(HWND hwnd, UINT id, WPARAM w, LPARAM l) {
    if (id == WM_NCCREATE)
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(
                                                 reinterpret_cast<CREATESTRUCTW*>(l)
                                                     ->lpCreateParams));
    auto* self = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, id, w, l);
    const int x = static_cast<short>(LOWORD(l)), y = static_cast<short>(HIWORD(l));
    switch (id) {
    case WM_LBUTTONDOWN: self->press(x, y); return 0;
    case WM_MOUSEMOVE:
      if (self->dragging_) self->level(x);
      return 0;
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED: self->endDrag(); return 0;
    case WM_PAINT: self->paint(); return 0;
    case WM_NCDESTROY: SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0); break;
    }
    return DefWindowProcW(hwnd, id, w, l);
  }

  EditController& controller() { return *getController(); }
  int32 width() const { return rect.getWidth(); }

  void press(int x, int y) {
    const int32 w = width();
    if (y >= 10 && y < 40 && x >= 10 && x < w - 10) {
      dragging_ = true;
      last_ = -1;
      SetCapture(hwnd_);
      controller().beginEdit(pLevel);
      level(x);
    } else if (y >= 50 && y < 80 && x >= 10 && x < w / 2 - 5) {
      controller().setDirty(true);
    } else if (y >= 50 && y < 80 && x >= w / 2 + 5 && x < w - 10 && plugFrame) {
      ViewRect grown = rect;
      grown.bottom += 40;
      plugFrame->resizeView(this, &grown);
    }
  }

  void level(int x) {
    const double value =
        std::clamp(static_cast<double>(x - 10) / (width() - 21), 0.0, 1.0);
    if (value == last_) return;
    last_ = value;
    controller().setParamNormalized(pLevel, value);
    controller().performEdit(pLevel, value);
    InvalidateRect(hwnd_, nullptr, TRUE);
  }

  void endDrag() {
    if (!dragging_) return;
    dragging_ = false; // first: releasing the capture comes back here
    controller().endEdit(pLevel);
    if (GetCapture() == hwnd_) ReleaseCapture();
  }

  void paint() {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd_, &ps);
    const int32 w = width();
    const RECT bar{10, 10, w - 10, 40}, change{10, 50, w / 2 - 5, 80},
        grow{w / 2 + 5, 50, w - 10, 80};
    RECT filled = bar;
    filled.right = bar.left + static_cast<LONG>((bar.right - bar.left) *
                                                controller().getParamNormalized(pLevel));
    FillRect(dc, &filled, GetSysColorBrush(COLOR_HIGHLIGHT));
    for (const RECT& area : {bar, change, grow})
      FrameRect(dc, &area, GetSysColorBrush(COLOR_WINDOWTEXT));
    SetBkMode(dc, TRANSPARENT);
    RECT text = change;
    DrawTextW(dc, L"Change", -1, &text, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    text = grow;
    DrawTextW(dc, L"Grow", -1, &text, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    text = bar;
    DrawTextW(dc, L"Level", -1, &text, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    EndPaint(hwnd_, &ps);
  }

  HWND hwnd_ = nullptr;
  bool dragging_ = false;
  double last_ = -1;
};

class Controller : public EditController, public IMidiMapping {
public:
  static FUnknown* create(void*) { return static_cast<IEditController*>(new Controller); }

  IPlugView* PLUGIN_API createView(FIDString name) override {
    return FIDStringsEqual(name, ViewType::kEditor) ? new Window(this) : nullptr;
  }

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

extern "C" __declspec(dllexport) void ModularFixtureWindowFails(int on) {
  windowFails = on != 0;
}

bool InitModule() { return true; }
bool DeinitModule() {
  Window::unregisterClass();
  return true;
}

BEGIN_FACTORY_DEF("Modular Tests", "", "")
DEF_CLASS2(INLINE_UID_FROM_FUID(kProcessorUID), PClassInfo::kManyInstances,
           kVstAudioEffectClass, "Test Synth", Vst::kDistributable, "Instrument|Synth",
           "1.0.0", kVstVersionString, Processor::create)
DEF_CLASS2(INLINE_UID_FROM_FUID(kControllerUID), PClassInfo::kManyInstances,
           kVstComponentControllerClass, "Test Synth Controller", 0, "", "1.0.0",
           kVstVersionString, Controller::create)
END_FACTORY
