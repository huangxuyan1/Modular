// PROTOTYPE — throwaway probe for .scratch/roadmap/issues/08-realtime-callback-probe.md
//
// Question: does the block loop survive a real driver callback and a
// recompile mid-stream?
//
// The probe drives the *shipped* Engine from a WASAPI event-driven render loop
// in shared mode on the default output device, the canonical WASAPI callback
// shape: the audio engine signals an event once per device period and the
// thread fills whatever the buffer has room for. Mid-stream it makes the
// simplest structural edit the authoring API has today: Graph::addNode, an
// unwired node, so that nothing the edit itself means can be heard. It then
// builds a new Engine on the editing thread and swaps it in at a block
// boundary. Map ticket 07 has not defined an edit yet, so this is the edit
// measured here, not necessarily the one ticket 07 will define.
//
// The yardstick is the offline render: the same graph, built fresh and
// rendered in fixed blocks with no device. Block size is dispatch granularity,
// so a realtime capture that survived must equal that render bit for bit.
//
// Two builds, chosen by run.ps1:
//   shipped  kernel/src as it is on main.
//   control  PROBE_PATCHED: patched/ replaces Engine.h/.cpp so that a swap
//            does not re-prepare running nodes, the old Engine does not
//            release them, and the stream clock carries over. It isolates
//            what the shipped Engine lifecycle costs; it is not a design.
//
// Audio safety: a held three-note chord at about -32 dBFS, faded out at the
// end. Shared mode, so other applications keep playing and no device setting
// changes.
//
// Build/run: ./run.ps1

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <audioclient.h>
#include <avrt.h>
#include <dbghelp.h>
#include <mmdeviceapi.h>
#include <mmreg.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <string>
#include <thread>
#include <vector>

#include "modular/Engine.h"
#include "modular/Graph.h"
#include "modular/Node.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MidiNodes.h"

using namespace modular;
using namespace modular::nodes;

// ---------------------------------------------------------------------------
// Allocation hook. Every operator new in this executable (the kernel and the
// node headers are compiled in) is counted per thread. On the audio thread each
// allocation is also recorded with its stack, into storage reserved up front,
// so the hook itself never allocates.
// ---------------------------------------------------------------------------
namespace probe {

constexpr int kAudioThread = 1;
thread_local int t_tag = 0;
thread_local std::uint64_t t_allocs = 0, t_bytes = 0, t_frees = 0;

struct AllocRecord {
  std::uint32_t callback = 0;   // device callback index
  std::uint32_t generation = 0; // 0 = first Engine, 1 = after the swap
  std::uint32_t blockInGeneration = 0;
  std::uint32_t size = 0;
  std::uint16_t depth = 0;
  void* stack[28]{};
};
constexpr std::size_t kMaxAllocRecords = 4096;
AllocRecord g_allocRecords[kMaxAllocRecords];
std::atomic<std::uint32_t> g_allocRecordCount{0};
std::atomic<std::uint64_t> g_audioFrees{0};

// Owned by the audio thread; read by the hook on that same thread.
std::uint32_t g_callback = 0, g_generation = 0, g_blockInGeneration = 0;

inline void noteAlloc(std::size_t size) {
  ++t_allocs;
  t_bytes += size;
  if (t_tag != kAudioThread) return;
  const auto i = g_allocRecordCount.fetch_add(1, std::memory_order_relaxed);
  if (i >= kMaxAllocRecords) return;
  AllocRecord& r = g_allocRecords[i];
  r.callback = g_callback;
  r.generation = g_generation;
  r.blockInGeneration = g_blockInGeneration;
  r.size = static_cast<std::uint32_t>(size);
  r.depth = CaptureStackBackTrace(2, 28, r.stack, nullptr);
}

inline void noteFree() {
  ++t_frees;
  if (t_tag == kAudioThread) g_audioFrees.fetch_add(1, std::memory_order_relaxed);
}

} // namespace probe

void* operator new(std::size_t n) {
  probe::noteAlloc(n);
  if (void* p = std::malloc(n ? n : 1)) return p;
  throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
  probe::noteAlloc(n);
  if (void* p = std::malloc(n ? n : 1)) return p;
  throw std::bad_alloc();
}
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
  probe::noteAlloc(n);
  return std::malloc(n ? n : 1);
}
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept {
  probe::noteAlloc(n);
  return std::malloc(n ? n : 1);
}
void* operator new(std::size_t n, std::align_val_t a) {
  probe::noteAlloc(n);
  if (void* p = _aligned_malloc(n ? n : 1, static_cast<std::size_t>(a))) return p;
  throw std::bad_alloc();
}
void* operator new[](std::size_t n, std::align_val_t a) {
  probe::noteAlloc(n);
  if (void* p = _aligned_malloc(n ? n : 1, static_cast<std::size_t>(a))) return p;
  throw std::bad_alloc();
}
void operator delete(void* p) noexcept { if (p) { probe::noteFree(); std::free(p); } }
void operator delete[](void* p) noexcept { if (p) { probe::noteFree(); std::free(p); } }
void operator delete(void* p, std::size_t) noexcept { if (p) { probe::noteFree(); std::free(p); } }
void operator delete[](void* p, std::size_t) noexcept { if (p) { probe::noteFree(); std::free(p); } }
void operator delete(void* p, std::align_val_t) noexcept {
  if (p) { probe::noteFree(); _aligned_free(p); }
}
void operator delete[](void* p, std::align_val_t) noexcept {
  if (p) { probe::noteFree(); _aligned_free(p); }
}
void operator delete(void* p, std::size_t, std::align_val_t) noexcept {
  if (p) { probe::noteFree(); _aligned_free(p); }
}
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept {
  if (p) { probe::noteFree(); _aligned_free(p); }
}

namespace {

// ---------------------------------------------------------------------------
// The device boundary, in user space. It owns nothing of the device: the
// callback hands it this block's device buffer before each process(), and it
// marshals its input into it. It also copies the input, before any fade, into
// the whole-run capture the analysis compares with the offline render.
// prepare() and release() are the defaults, so a recompile cannot disturb it.
// ---------------------------------------------------------------------------
class DeviceBoundaryNode : public Node {
public:
  explicit DeviceBoundaryNode(Graph& graph) : Node(graph) {
    in_ = addInput(PortType::audio(1), "in");
  }
  PortId in() const { return in_; }

  float* device = nullptr;       // interleaved, deviceChannels wide
  std::uint32_t deviceChannels = 0;
  float* capture = nullptr;      // this block's frames in the run capture

  void process(ProcessContext& ctx) override {
    const float* in = ctx.audioIn(in_).channels[0];
    for (std::uint32_t i = 0; i < ctx.numFrames(); ++i) {
      capture[i] = in[i];
      for (std::uint32_t c = 0; c < deviceChannels; ++c)
        device[i * deviceChannels + c] = c < 2 ? in[i] : 0.0f;
    }
  }

private:
  PortId in_ = kNoPort;
};

template <class T>
T& at(Graph& g, NodeId id) { return static_cast<T&>(g.node(id)); }

// The probe's song: a held A-major chord, audible at about -32 dBFS, plus a
// silent arpeggio (gain 0) whose only job is steady event traffic, so that
// EventBuffer::push runs in every few blocks rather than only at the start.
// 19 primitives plus the boundary node: about the size of the render CLI's chain.
NodeId buildSong(Graph& g, double rate, bool realtime) {
  const auto frames = [rate](double seconds) {
    return static_cast<std::uint64_t>(std::llround(seconds * rate));
  };
  const auto trig = g.addNode<TriggerAtNode>(0);

  std::vector<MidiBlockNode::Entry> chord;
  for (std::uint8_t note : {57, 61, 64}) chord.push_back({0, MidiMsg{0x90, note, 100}});
  for (std::uint8_t note : {57, 61, 64}) chord.push_back({frames(3600), MidiMsg{0x80, note, 0}});
  const auto chordBlock = g.addNode<MidiBlockNode>(chord);
  const auto chordVoices = g.addNode<VoiceAllocatorNode>(3);
  const auto chordMix = g.addNode<MixNode>(3, 1);
  for (std::uint32_t v = 0; v < 3; ++v) {
    const auto synth = g.addNode<SineSynthNode>();
    g.connect(chordVoices, at<VoiceAllocatorNode>(g, chordVoices).voice(v),
              synth, at<SineSynthNode>(g, synth).midiIn());
    g.connect(synth, at<SineSynthNode>(g, synth).out(),
              chordMix, at<MixNode>(g, chordMix).in(v));
  }
  g.connect(trig, at<TriggerAtNode>(g, trig).trigger(),
            chordBlock, at<MidiBlockNode>(g, chordBlock).trigger());
  g.connect(chordBlock, at<MidiBlockNode>(g, chordBlock).midi(),
            chordVoices, at<VoiceAllocatorNode>(g, chordVoices).midiIn());

  std::vector<MidiBlockNode::Entry> arp;
  const std::uint8_t pitches[] = {69, 73, 76, 81};
  for (std::uint64_t k = 0; k < 960; ++k) {
    const std::uint8_t note = pitches[k % 4];
    arp.push_back({frames(0.125 * k), MidiMsg{0x90, note, 90}});
    arp.push_back({frames(0.125 * k + 0.1), MidiMsg{0x80, note, 0}});
  }
  const auto arpBlock = g.addNode<MidiBlockNode>(arp);
  const auto arpVoices = g.addNode<VoiceAllocatorNode>(4);
  const auto arpMix = g.addNode<MixNode>(4, 1);
  for (std::uint32_t v = 0; v < 4; ++v) {
    const auto synth = g.addNode<SineSynthNode>();
    g.connect(arpVoices, at<VoiceAllocatorNode>(g, arpVoices).voice(v),
              synth, at<SineSynthNode>(g, synth).midiIn());
    g.connect(synth, at<SineSynthNode>(g, synth).out(),
              arpMix, at<MixNode>(g, arpMix).in(v));
  }
  g.connect(trig, at<TriggerAtNode>(g, trig).trigger(),
            arpBlock, at<MidiBlockNode>(g, arpBlock).trigger());
  g.connect(arpBlock, at<MidiBlockNode>(g, arpBlock).midi(),
            arpVoices, at<VoiceAllocatorNode>(g, arpVoices).midiIn());
  const auto arpLevel = g.addNode<ConstFloatNode>(0.0f);
  const auto arpGain = g.addNode<GainNode>(1);
  g.connect(arpMix, at<MixNode>(g, arpMix).out(), arpGain, at<GainNode>(g, arpGain).in());
  g.connect(arpLevel, at<ConstFloatNode>(g, arpLevel).value(),
            arpGain, at<GainNode>(g, arpGain).gain());

  const auto outMix = g.addNode<MixNode>(2, 1);
  g.connect(chordMix, at<MixNode>(g, chordMix).out(), outMix, at<MixNode>(g, outMix).in(0));
  g.connect(arpGain, at<GainNode>(g, arpGain).out(), outMix, at<MixNode>(g, outMix).in(1));
  const auto level = g.addNode<ConstFloatNode>(0.015f);
  const auto master = g.addNode<GainNode>(1);
  g.connect(outMix, at<MixNode>(g, outMix).out(), master, at<GainNode>(g, master).in());
  g.connect(level, at<ConstFloatNode>(g, level).value(), master, at<GainNode>(g, master).gain());

  if (realtime) {
    const auto sink = g.addNode<DeviceBoundaryNode>();
    g.connect(master, at<GainNode>(g, master).out(), sink, at<DeviceBoundaryNode>(g, sink).in());
    return sink;
  }
  const auto sink = g.addNode<CaptureSinkNode>(1);
  g.connect(master, at<GainNode>(g, master).out(), sink, at<CaptureSinkNode>(g, sink).in());
  return sink;
}

std::vector<float> renderOffline(double rate, std::uint64_t frames, std::uint32_t block) {
  Graph g;
  const auto sink = buildSong(g, rate, false);
  Engine engine(g, rate, block);
  for (std::uint64_t done = 0; done < frames;) {
    const auto n = static_cast<std::uint32_t>(std::min<std::uint64_t>(block, frames - done));
    engine.process(n);
    done += n;
  }
  return at<CaptureSinkNode>(g, sink).samples();
}

// ---------------------------------------------------------------------------
// Timing and symbols
// ---------------------------------------------------------------------------
double g_qpcHz = 0;
std::int64_t qpc() {
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  return t.QuadPart;
}
double us(std::int64_t ticks) { return 1e6 * static_cast<double>(ticks) / g_qpcHz; }

std::string stripTemplates(const char* name) {
  std::string out;
  int depth = 0;
  for (const char* p = name; *p; ++p) {
    if (*p == '<') { if (depth++ == 0) out += "<>"; continue; }
    if (*p == '>') { if (depth > 0) --depth; continue; }
    if (depth == 0) out += *p;
  }
  return out;
}

// Function names at one return address, innermost inline frame first.
std::vector<std::string> framesAt(void* address) {
  std::vector<std::string> names;
  HANDLE process = GetCurrentProcess();
  const DWORD64 addr = reinterpret_cast<DWORD64>(address) - 1;
  alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 1024];
  auto* sym = reinterpret_cast<SYMBOL_INFO*>(buffer);
  const DWORD inlineCount = SymAddrIncludeInlineTrace(process, addr);
  if (inlineCount > 0) {
    DWORD context = 0, frameIndex = 0;
    if (SymQueryInlineTrace(process, addr, 0, addr, addr, &context, &frameIndex)) {
      for (DWORD i = 0; i < inlineCount; ++i) {
        std::memset(buffer, 0, sizeof(buffer));
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 1000;
        DWORD64 displacement = 0;
        if (SymFromInlineContext(process, addr, context + i, &displacement, sym))
          names.push_back(stripTemplates(sym->Name));
      }
    }
  }
  std::memset(buffer, 0, sizeof(buffer));
  sym->SizeOfStruct = sizeof(SYMBOL_INFO);
  sym->MaxNameLen = 1000;
  DWORD64 displacement = 0;
  names.push_back(SymFromAddr(process, addr, &displacement, sym) ? stripTemplates(sym->Name)
                                                                  : std::string("?"));
  return names;
}

// The chain from the allocating kernel/node call out to Engine::process,
// leaving out the allocator and standard-library frames in between.
std::string describeStack(const probe::AllocRecord& r) {
  std::vector<std::string> chain;
  for (std::uint16_t i = 0; i < r.depth; ++i) {
    bool reachedEngine = false;
    for (const std::string& name : framesAt(r.stack[i])) {
      if (name.rfind("modular::", 0) != 0) continue;
      if (chain.empty() || chain.back() != name) chain.push_back(name);
      if (name == "modular::Engine::process") reachedEngine = true;
    }
    if (reachedEngine) break;
  }
  std::string out;
  for (std::size_t i = 0; i < chain.size(); ++i) out += (i ? " <- " : "") + chain[i];
  return out.empty() ? std::string("(outside modular::)") : out;
}

// ---------------------------------------------------------------------------
// The realtime run
// ---------------------------------------------------------------------------
#define CHECK(expr)                                                              \
  do {                                                                           \
    const HRESULT hr_ = (expr);                                                  \
    if (FAILED(hr_)) {                                                           \
      std::printf("FAILED 0x%08lx: %s\n", static_cast<unsigned long>(hr_), #expr); \
      std::exit(2);                                                              \
    }                                                                            \
  } while (0)

const GUID kFloatSubtype = {0x00000003, 0x0000, 0x0010,
                            {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};

bool isFloat32(const WAVEFORMATEX* f) {
  if (f->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return f->wBitsPerSample == 32;
  if (f->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
    return reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(f)->SubFormat == kFloatSubtype &&
           f->wBitsPerSample == 32;
  return false;
}

struct CallbackRecord {
  std::int64_t wake = 0, beforeProcess = 0, afterProcess = 0, afterRelease = 0;
  std::uint32_t padding = 0, frames = 0, generation = 0;
};

struct Run {
  const char* name = "";
  std::uint32_t clientRate = 0; // 0: the device's mix rate; else the shared engine resamples
  bool split = false;           // split each callback into random sub-blocks, as a host does
  std::uint32_t swapDelay = 0;  // callbacks between compiling and publishing the new Engine
  double seconds = 6.0, editAt = 3.0;

  // results
  double rate = 0;
  std::uint32_t channels = 0, bufferFrames = 0, mixRate = 0;
  REFERENCE_TIME defaultPeriod = 0, minPeriod = 0, streamLatency = 0;
  std::vector<CallbackRecord> callbacks;
  std::vector<std::uint32_t> blockSizes; // process() calls per block size
  std::uint64_t blocks = 0;
  std::uint32_t callbacksAtEditStart = 0, callbacksAtCompiled = 0;
  std::vector<float> capture;
  std::uint64_t framesWritten = 0;
  std::uint32_t timeouts = 0, emptyWakes = 0;
  // edit
  std::int64_t tEditStart = 0, tAdded = 0, tCompiled = 0, tSwapped = 0, tDeleted = 0;
  std::uint64_t addAllocs = 0, addBytes = 0, compileAllocs = 0, compileBytes = 0,
                deleteFrees = 0;
  std::uint64_t framesAtEditStart = 0, framesAtCompiled = 0;
  std::uint32_t swapCallback = 0;
  std::uint64_t swapFrame = 0;
  std::int64_t swapQpc = 0;
  std::uint32_t allocRecordsBegin = 0, allocRecordsEnd = 0;
  std::uint64_t audioFrees = 0;
};

std::atomic<Engine*> g_pending{nullptr};
std::atomic<Engine*> g_retired{nullptr};
std::atomic<std::uint64_t> g_framesWritten{0};
std::atomic<std::uint32_t> g_callbacks{0};
std::atomic<bool> g_stop{false};

void runRealtime(Run& run) {
  CHECK(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
  IMMDeviceEnumerator* enumerator = nullptr;
  CHECK(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                         __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator)));
  IMMDevice* device = nullptr;
  CHECK(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device));
  IAudioClient* client = nullptr;
  CHECK(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                         reinterpret_cast<void**>(&client)));
  WAVEFORMATEX* mix = nullptr;
  CHECK(client->GetMixFormat(&mix));
  CHECK(client->GetDevicePeriod(&run.defaultPeriod, &run.minPeriod));
  run.mixRate = mix->nSamplesPerSec;
  run.channels = mix->nChannels;
  if (!isFloat32(mix)) {
    std::printf("mix format is not float32; the probe writes float32 only\n");
    std::exit(2);
  }

  WAVEFORMATEXTENSIBLE format{};
  std::memcpy(&format, mix, std::min<std::size_t>(sizeof(format), sizeof(WAVEFORMATEX) + mix->cbSize));
  DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
  if (run.clientRate != 0) {
    // Ask the shared-mode engine to resample: the frames it wants per
    // period then follow the rate ratio, not the period.
    format.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    format.Format.nSamplesPerSec = run.clientRate;
    format.Format.nBlockAlign = static_cast<WORD>(run.channels * 4);
    format.Format.nAvgBytesPerSec = format.Format.nSamplesPerSec * format.Format.nBlockAlign;
    format.Format.wBitsPerSample = 32;
    format.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    format.Samples.wValidBitsPerSample = 32;
    format.SubFormat = kFloatSubtype;
    if (mix->wFormatTag != WAVE_FORMAT_EXTENSIBLE)
      format.dwChannelMask = run.channels == 2 ? (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT) : 0;
    flags |= AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
  }
  run.rate = format.Format.nSamplesPerSec;
  CHECK(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 0, 0,
                           reinterpret_cast<WAVEFORMATEX*>(&format), nullptr));
  UINT32 bufferFrames = 0;
  CHECK(client->GetBufferSize(&bufferFrames));
  run.bufferFrames = bufferFrames;
  CHECK(client->GetStreamLatency(&run.streamLatency));
  IAudioRenderClient* render = nullptr;
  CHECK(client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&render)));
  HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  CHECK(client->SetEventHandle(ready));

  // Everything the callback touches is allocated before the stream starts.
  run.callbacks.assign(static_cast<std::size_t>((run.seconds + 2) * 1000), {});
  run.capture.assign(static_cast<std::size_t>((run.seconds + 2) * run.rate), 0.0f);
  run.blockSizes.assign(bufferFrames + 1, 0);
  g_callbacks.store(0);
  std::vector<float> overflow(bufferFrames, 0.0f);

  Graph graph;
  const auto sinkId = buildSong(graph, run.rate, true);
  auto& sink = at<DeviceBoundaryNode>(graph, sinkId);
  sink.deviceChannels = run.channels;
  Engine* first = new Engine(graph, run.rate, bufferFrames);
  g_pending.store(nullptr);
  g_retired.store(nullptr);
  g_framesWritten.store(0);
  g_stop.store(false);
  run.allocRecordsBegin = probe::g_allocRecordCount.load();
  const auto audioFreesBefore = probe::g_audioFrees.load();

  BYTE* data = nullptr;
  CHECK(render->GetBuffer(bufferFrames, &data));
  CHECK(render->ReleaseBuffer(bufferFrames, AUDCLNT_BUFFERFLAGS_SILENT));

  std::thread audio([&] {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    DWORD taskIndex = 0;
    HANDLE mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
    probe::t_tag = probe::kAudioThread;
    probe::g_generation = 0;
    probe::g_blockInGeneration = 0;
    Engine* current = first;
    const std::uint32_t fadeFrames = static_cast<std::uint32_t>(run.rate * 0.05);
    std::uint32_t faded = 0, silentAfterFade = 0;
    std::uint32_t cb = 0;
    std::uint64_t written = 0;
    std::uint64_t seed = 0x9E3779B97F4A7C15ull; // fixed: every run splits alike
    const auto rng = [&seed] {
      seed ^= seed << 13;
      seed ^= seed >> 7;
      seed ^= seed << 17;
      return seed;
    };
    client->Start();
    for (;;) {
      if (WaitForSingleObject(ready, 2000) != WAIT_OBJECT_0) { ++run.timeouts; break; }
      CallbackRecord rec;
      rec.wake = qpc();
      UINT32 padding = 0;
      client->GetCurrentPadding(&padding);
      const UINT32 frames = bufferFrames - padding;
      if (frames == 0) { ++run.emptyWakes; continue; }
      BYTE* buffer = nullptr;
      if (FAILED(render->GetBuffer(frames, &buffer))) break;

      // Block boundary: take the successor if the editing thread published one.
      if (Engine* next = g_pending.exchange(nullptr, std::memory_order_acq_rel)) {
#ifdef PROBE_PATCHED
        next->continueStreamTimeFrom(*current);
#endif
        g_retired.store(current, std::memory_order_release);
        current = next;
        ++probe::g_generation;
        probe::g_blockInGeneration = 0;
        run.swapCallback = cb;
        run.swapFrame = written;
        run.swapQpc = rec.wake;
      }
      probe::g_callback = cb;
      rec.beforeProcess = qpc();
      for (std::uint32_t done = 0; done < frames;) {
        std::uint32_t n = frames - done;
        if (run.split) n = 1 + static_cast<std::uint32_t>(rng() % n);
        sink.device = reinterpret_cast<float*>(buffer) + std::size_t(done) * run.channels;
        sink.capture = written + done + n <= run.capture.size()
                           ? run.capture.data() + written + done
                           : overflow.data();
        current->process(n);
        ++run.blockSizes[n];
        ++run.blocks;
        ++probe::g_blockInGeneration;
        done += n;
      }
      rec.afterProcess = qpc();

      if (g_stop.load(std::memory_order_relaxed)) {
        // Fade the device output only; the capture stays exact.
        float* out = reinterpret_cast<float*>(buffer);
        for (UINT32 i = 0; i < frames; ++i) {
          const float gain = faded >= fadeFrames ? 0.0f : 1.0f - float(faded) / fadeFrames;
          for (std::uint32_t c = 0; c < run.channels; ++c) out[i * run.channels + c] *= gain;
          if (faded < fadeFrames) ++faded;
        }
        if (faded >= fadeFrames) ++silentAfterFade;
      }
      render->ReleaseBuffer(frames, 0);
      rec.afterRelease = qpc();
      rec.padding = padding;
      rec.frames = frames;
      rec.generation = probe::g_generation;
      if (cb < run.callbacks.size()) run.callbacks[cb] = rec;
      ++cb;
      written += frames;
      g_framesWritten.store(written, std::memory_order_release);
      g_callbacks.store(cb, std::memory_order_release);
      if (silentAfterFade >= 4) break;
    }
    run.callbacks.resize(std::min<std::size_t>(cb, run.callbacks.size()));
    run.framesWritten = written;
    probe::t_tag = 0;
    if (mmcss) AvRevertMmThreadCharacteristics(mmcss);
    // The last Engine is handed back for deletion off this thread.
    g_retired.store(current, std::memory_order_release);
    CoUninitialize();
  });

  // --- the editing thread (this one) ---
  const auto waitFrames = [&](double seconds) {
    while (g_framesWritten.load(std::memory_order_acquire) < seconds * run.rate) Sleep(1);
  };
  waitFrames(run.editAt);
  run.framesAtEditStart = g_framesWritten.load();
  run.callbacksAtEditStart = g_callbacks.load();
  auto allocs0 = probe::t_allocs, bytes0 = probe::t_bytes;
  run.tEditStart = qpc();
  graph.addNode<GainNode>(1); // the edit: one unwired node
  run.tAdded = qpc();
  run.addAllocs = probe::t_allocs - allocs0;
  run.addBytes = probe::t_bytes - bytes0;
  allocs0 = probe::t_allocs;
  bytes0 = probe::t_bytes;
#ifdef PROBE_PATCHED
  Engine* next = new Engine(graph, run.rate, bufferFrames, *first);
#else
  Engine* next = new Engine(graph, run.rate, bufferFrames);
#endif
  run.tCompiled = qpc();
  run.framesAtCompiled = g_framesWritten.load();
  run.compileAllocs = probe::t_allocs - allocs0;
  run.compileBytes = probe::t_bytes - bytes0;
  run.callbacksAtCompiled = g_callbacks.load();
  // A delayed swap stands in for any time the old Engine keeps running after
  // the new one has prepared the nodes they share: a slow prepare(), or a
  // swap held back for a boundary.
  while (g_callbacks.load() < run.callbacksAtCompiled + run.swapDelay) Sleep(1);
  g_pending.store(next, std::memory_order_release);
  Engine* old = nullptr;
  while ((old = g_retired.exchange(nullptr, std::memory_order_acq_rel)) == nullptr) Sleep(0);
  run.tSwapped = qpc();
  const auto frees0 = probe::t_frees;
  delete old;
  run.tDeleted = qpc();
  run.deleteFrees = probe::t_frees - frees0;

  waitFrames(run.seconds);
  g_stop.store(true);
  audio.join();
  run.allocRecordsEnd = std::min<std::uint32_t>(probe::g_allocRecordCount.load(),
                                                probe::kMaxAllocRecords);
  run.audioFrees = probe::g_audioFrees.load() - audioFreesBefore;
  client->Stop();
  delete g_retired.exchange(nullptr);
  run.capture.resize(std::min<std::size_t>(run.framesWritten, run.capture.size()));

  render->Release();
  client->Release();
  CoTaskMemFree(mix);
  device->Release();
  enumerator->Release();
  CloseHandle(ready);
  CoUninitialize();
}

// ---------------------------------------------------------------------------
// Analysis
// ---------------------------------------------------------------------------
struct Stats { double min = 0, p50 = 0, p99 = 0, max = 0, mean = 0; };
Stats stats(std::vector<double> v) {
  Stats s;
  if (v.empty()) return s;
  std::sort(v.begin(), v.end());
  s.min = v.front();
  s.max = v.back();
  s.p50 = v[v.size() / 2];
  s.p99 = v[std::min(v.size() - 1, static_cast<std::size_t>(v.size() * 0.99))];
  double sum = 0;
  for (double x : v) sum += x;
  s.mean = sum / v.size();
  return s;
}

bool same(float a, float b) { return std::memcmp(&a, &b, sizeof(float)) == 0; }

// First frame in [from, to) where a[i] differs bitwise from b[i + shift].
std::int64_t firstMismatch(const std::vector<float>& a, const std::vector<float>& b,
                           std::size_t from, std::size_t to, std::int64_t shift) {
  for (std::size_t i = from; i < to; ++i) {
    const std::int64_t j = static_cast<std::int64_t>(i) + shift;
    if (j < 0 || j >= static_cast<std::int64_t>(b.size()) || !same(a[i], b[j]))
      return static_cast<std::int64_t>(i);
  }
  return -1;
}

void writeWav(const std::string& path, const std::vector<float>& mono, std::uint32_t rate) {
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return;
  const std::uint32_t bytes = static_cast<std::uint32_t>(mono.size() * 4);
  const std::uint32_t riff = 36 + bytes, fmtSize = 16, byteRate = rate * 4;
  const std::uint16_t tag = 3, ch = 1, align = 4, bits = 32;
  std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f);
  std::fwrite(&fmtSize, 4, 1, f); std::fwrite(&tag, 2, 1, f); std::fwrite(&ch, 2, 1, f);
  std::fwrite(&rate, 4, 1, f); std::fwrite(&byteRate, 4, 1, f); std::fwrite(&align, 2, 1, f);
  std::fwrite(&bits, 2, 1, f); std::fwrite("data", 1, 4, f); std::fwrite(&bytes, 4, 1, f);
  std::fwrite(mono.data(), 4, mono.size(), f);
  std::fclose(f);
}

void report(const Run& run, const std::string& outDir) {
  const double rate = run.rate;
  std::printf("\n=== run: %s ===\n", run.name);
  std::printf("device: shared mode, event-driven; mix format %u Hz x %u ch float32; "
              "stream %0.f Hz%s\n", run.mixRate, run.channels, rate,
              run.clientRate ? " (AUTOCONVERTPCM: the shared engine resamples)" : "");
  std::printf("device period: default %.2f ms, minimum %.2f ms; buffer %u frames (%.2f ms)%s%s\n",
              run.defaultPeriod / 1e4, run.minPeriod / 1e4, run.bufferFrames,
              1e3 * run.bufferFrames / rate, run.split ? "; each callback split at random" : "",
              run.swapDelay ? "; swap published 3 callbacks after the compile" : "");

  std::vector<double> slackMs, processUs, callbackUs, intervalMs;
  std::uint32_t starved = 0, late = 0;
  const double periodMs = run.defaultPeriod / 1e4;
  for (std::size_t i = 0; i < run.callbacks.size(); ++i) {
    const auto& c = run.callbacks[i];
    processUs.push_back(us(c.afterProcess - c.beforeProcess));
    callbackUs.push_back(us(c.afterRelease - c.wake));
    if (i > 0) { // the first wake follows the silent prefill, not a period
      slackMs.push_back(1e3 * c.padding / rate);
      const double gap = us(c.wake - run.callbacks[i - 1].wake) / 1e3;
      intervalMs.push_back(gap);
      if (gap > 1.5 * periodMs) ++late;
      if (c.padding == 0) ++starved;
    }
  }
  std::printf("callbacks: %zu, %llu frames, %llu process() calls; %u empty wakes, %u timeouts\n",
              run.callbacks.size(), static_cast<unsigned long long>(run.framesWritten),
              static_cast<unsigned long long>(run.blocks), run.emptyWakes, run.timeouts);
  std::uint32_t distinct = 0, smallest = 0, largest = 0;
  for (std::uint32_t s = 1; s < run.blockSizes.size(); ++s)
    if (run.blockSizes[s]) {
      ++distinct;
      if (!smallest) smallest = s;
      largest = s;
    }
  std::printf("block sizes: %u distinct, %u..%u frames", distinct, smallest, largest);
  if (distinct <= 8) {
    std::printf(" (size:count");
    for (std::uint32_t s = 1; s < run.blockSizes.size(); ++s)
      if (run.blockSizes[s]) std::printf(" %u:%u", s, run.blockSizes[s]);
    std::printf(")");
  }
  std::printf("\n");
  const Stats slack = stats(slackMs), proc = stats(processUs), cbs = stats(callbackUs),
              gaps = stats(intervalMs);
  std::printf("deadline (queued audio left at wake, ms, after the first): min %.3f  p50 %.3f  "
              "max %.3f\n", slack.min, slack.p50, slack.max);
  std::printf("wake interval (ms): min %.3f  p50 %.3f  p99 %.3f  max %.3f; late (>1.5 period) %u\n",
              gaps.min, gaps.p50, gaps.p99, gaps.max, late);
  std::printf("Engine::process per callback (us): p50 %.1f  p99 %.1f  max %.1f; whole callback "
              "(us): p50 %.1f  p99 %.1f  max %.1f\n", proc.p50, proc.p99, proc.max, cbs.p50,
              cbs.p99, cbs.max);
  std::printf("slowest callback used %.2f%% of the tightest deadline, %.2f%% of a period\n",
              100.0 * (cbs.max / 1e3) / std::max(slack.min, 1e-9),
              100.0 * (cbs.max / 1e3) / periodMs);
  std::printf("underruns (wake with nothing queued): %u\n", starved);
  std::uint32_t overlapping = 0;
  for (const auto& c : run.callbacks)
    if (c.beforeProcess < run.tCompiled && c.afterProcess > run.tAdded) ++overlapping;
  std::printf("callbacks running process() while the new Engine compiled: %u; callbacks between "
              "edit start and compile end: %u\n", overlapping,
              run.callbacksAtCompiled - run.callbacksAtEditStart);

  // The edit.
  const double editUs = us(run.tAdded - run.tEditStart), compileUs = us(run.tCompiled - run.tAdded);
  std::printf("edit: addNode %.1f us (%llu allocs, %llu B); new Engine %.1f us (%llu allocs, "
              "%llu B)\n", editUs, (unsigned long long)run.addAllocs,
              (unsigned long long)run.addBytes, compileUs, (unsigned long long)run.compileAllocs,
              (unsigned long long)run.compileBytes);
  std::printf("swap: published -> taken at callback %u after %.1f us; delete old Engine %.1f us "
              "(%llu frees, editing thread)\n", run.swapCallback, us(run.tSwapped - run.tCompiled),
              us(run.tDeleted - run.tSwapped), (unsigned long long)run.deleteFrees);
  std::printf("edit start -> new Engine audible: %.2f ms; swap at device frame %llu "
              "(stream %.3f s)\n", us(run.swapQpc - run.tEditStart) / 1e3,
              (unsigned long long)run.swapFrame, run.swapFrame / rate);

  // Allocation on the audio thread.
  const std::uint32_t n = run.allocRecordsEnd - run.allocRecordsBegin;
  std::printf("audio-thread allocations: %u (frees on the audio thread: %llu)\n", n,
              (unsigned long long)run.audioFrees);
  std::map<std::string, std::vector<const probe::AllocRecord*>> bySite;
  for (std::uint32_t i = run.allocRecordsBegin; i < run.allocRecordsEnd; ++i)
    bySite[describeStack(probe::g_allocRecords[i])].push_back(&probe::g_allocRecords[i]);
  for (const auto& [site, records] : bySite) {
    std::printf("  %3zu x %s\n", records.size(), site.c_str());
    std::string where;
    for (const auto* r : records) {
      char buf[64];
      std::snprintf(buf, sizeof buf, " g%u/b%u/%uB", r->generation, r->blockInGeneration, r->size);
      if (where.size() < 600) where += buf;
    }
    std::printf("        generation/block-in-generation/size:%s\n", where.c_str());
  }

  // Glitches: compare the capture, bit for bit, with the offline render.
  const auto ref = renderOffline(rate, run.capture.size() + 4096, 480);
  const auto& cap = run.capture;
  const auto mismatch = firstMismatch(cap, ref, 0, cap.size(), 0);
  std::printf("capture vs offline render (block 480), whole run: %s",
              mismatch < 0 ? "bit-identical\n" : "");
  if (mismatch >= 0) {
    std::printf("first difference at frame %lld (%.4f s; swap at %llu, %+lld frames from it)\n",
                (long long)mismatch, mismatch / rate, (unsigned long long)run.swapFrame,
                (long long)mismatch - (long long)run.swapFrame);
    const auto pre = firstMismatch(cap, ref, 0, run.swapFrame, 0);
    std::printf("  before the swap: %s", pre < 0 ? "bit-identical\n" : "");
    if (pre >= 0) {
      std::size_t zeros = 0;
      for (std::size_t i = pre; i < run.swapFrame; ++i) zeros += cap[i] == 0.0f;
      std::printf("differs from frame %lld: the last %llu frames (%.2f ms) of the old Engine, "
                  "%zu of them exact zeros\n", (long long)pre,
                  (unsigned long long)(run.swapFrame - pre), 1e3 * (run.swapFrame - pre) / rate,
                  zeros);
      std::printf("  frames written when the new Engine finished compiling: %llu (%+lld from "
                  "the first difference)\n", (unsigned long long)run.framesAtCompiled,
                  (long long)run.framesAtCompiled - (long long)pre);
    }
    const auto restart = firstMismatch(cap, ref, run.swapFrame, cap.size(),
                                       -static_cast<std::int64_t>(run.swapFrame));
    std::printf("  after the swap, compared with the render restarted from frame 0: %s\n",
                restart < 0 ? "bit-identical (the song starts again from its top)"
                            : "differs");
    const auto cont = firstMismatch(cap, ref, run.swapFrame, cap.size(), 0);
    std::printf("  after the swap, compared with the uninterrupted render: %s\n",
                cont < 0 ? "bit-identical" : "differs");
  }
  float maxStepRef = 0;
  for (std::size_t i = 1; i < std::min(ref.size(), cap.size()); ++i)
    maxStepRef = std::max(maxStepRef, std::fabs(ref[i] - ref[i - 1]));
  float maxStepSwap = 0;
  for (std::size_t i = run.swapFrame > 2400 ? run.swapFrame - 2400 : 1;
       i < std::min(cap.size(), run.swapFrame + 2400); ++i)
    maxStepSwap = std::max(maxStepSwap, std::fabs(cap[i] - cap[i - 1]));
  std::printf("largest sample-to-sample step: %.5f within 50 ms of the swap vs %.5f anywhere in "
              "the offline render\n", maxStepSwap, maxStepRef);
  writeWav(outDir + "\\capture-" + run.name + ".wav", cap, static_cast<std::uint32_t>(rate));
}

// Compile cost against graph size, offline: a chain of N gains.
void compileScaling(double rate, std::uint32_t block) {
  std::printf("\n=== compile cost vs graph size (offline, Engine construction, median of 5; 1 run above 5000 nodes) ===\n");
  for (std::uint32_t nodes : {21u, 210u, 2100u, 21000u}) {
    Graph g;
    const auto level = g.addNode<ConstFloatNode>(0.5f);
    NodeId prev = g.addNode<GainNode>(1);
    g.connect(level, at<ConstFloatNode>(g, level).value(), prev, at<GainNode>(g, prev).gain());
    for (std::uint32_t i = 2; i < nodes; ++i) {
      const auto gain = g.addNode<GainNode>(1);
      g.connect(prev, at<GainNode>(g, prev).out(), gain, at<GainNode>(g, gain).in());
      g.connect(level, at<ConstFloatNode>(g, level).value(), gain, at<GainNode>(g, gain).gain());
      prev = gain;
    }
    std::vector<double> times;
    std::uint64_t allocs = 0;
    double processUs = 0;
    const int reps = nodes > 5000 ? 1 : 5;
    for (int rep = 0; rep < reps; ++rep) {
      const auto a0 = probe::t_allocs;
      const auto t0 = qpc();
      Engine e(g, rate, block);
      times.push_back(us(qpc() - t0));
      allocs = probe::t_allocs - a0;
      e.process(block);
      const auto t1 = qpc();
      e.process(block);
      processUs = us(qpc() - t1);
    }
    const Stats s = stats(times);
    std::printf("%6u nodes: compile %9.1f us (%7llu allocs); one %u-frame block %8.1f us "
                "(real-time load %.0f%% of its %.2f ms)\n", nodes, s.p50,
                (unsigned long long)allocs, block,
                processUs, 100.0 * processUs / (1e6 * block / rate), 1e3 * block / rate);
  }
}

} // namespace

int main(int argc, char** argv) {
  LARGE_INTEGER f;
  QueryPerformanceFrequency(&f);
  g_qpcHz = static_cast<double>(f.QuadPart);
  const std::string outDir = argc > 1 ? argv[1] : ".";
  SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
  SymInitialize(GetCurrentProcess(), nullptr, TRUE);
#ifdef PROBE_PATCHED
  std::printf("build: CONTROL (patched Engine: no re-prepare, no release of handed-over nodes, "
              "stream clock carried over)\n");
#else
  std::printf("build: SHIPPED kernel\n");
#endif
  // 1. Blocks exactly as the device asks for them.
  Run mixRate;
  mixRate.name = "mix-rate";
  // 2. A stream rate the 10 ms period does not divide (22050 Hz: 220.5 frames
  //    per period), so the shared engine's resampler asks for varying counts.
  Run resampled;
  resampled.name = "resampled-22050";
  resampled.clientRate = 22050;
  // 3. Each callback split into random sub-blocks, 1 frame up to all of it,
  //    as a host splitting at automation points does: the worst case.
  Run split;
  split.name = "host-split";
  split.split = true;
  // 4. The new Engine published 3 callbacks after it compiled, so the old
  //    Engine keeps processing nodes the new one has already prepared.
  Run delayed;
  delayed.name = "delayed-swap";
  delayed.swapDelay = 3;
  for (Run* run : {&mixRate, &resampled, &split, &delayed}) {
    runRealtime(*run);
    report(*run, outDir);
  }
#ifndef PROBE_PATCHED
  compileScaling(mixRate.rate, mixRate.bufferFrames);
#endif
  return 0;
}
