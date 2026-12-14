#include "modular/nodes/AudioOutputNode.h"

#include <AudioToolbox/AudioToolbox.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <string>

// The macOS default output: a Core Audio output queue, fed the blocks as the WinMM
// node feeds its device (AudioOutputNode.cpp). Eight buffers go round; a block waits for
// the device to give back the buffer it takes, which sets the pace, and the queue's own
// thread gives each one back once played.
namespace modular::nodes {
namespace {
constexpr std::uint32_t kTimeout = 1;
constexpr std::uint32_t kStartFailed = 2;
constexpr std::uint32_t kWriteFailed = 3;
constexpr std::uint32_t kDropFailed = 4;

void check(OSStatus status, const char* operation) {
  if (status != noErr)
    throw std::invalid_argument(std::string("audio output: ") + operation +
                                " failed (Core Audio " + std::to_string(status) + ")");
}
} // namespace

struct AudioOutputNode::Impl {
  struct Buffer {
    AudioQueueBufferRef ref = nullptr;
    bool pending = false; // enqueued and not yet given back; under the mutex
  };

  AudioQueueRef queue = nullptr;
  std::array<Buffer, 8> buffers;
  std::size_t next = 0;
  std::uint32_t max_frames = 0;
  std::chrono::milliseconds timeout{};
  bool started = false;
  std::atomic<OSStatus> status{noErr}; // the call that failed, for the message
  std::mutex mutex;
  std::condition_variable returned;

  // On the queue's thread: the device is done with a buffer.
  static void done(void* self, AudioQueueRef, AudioQueueBufferRef ref) {
    auto& impl = *static_cast<Impl*>(self);
    {
      const std::lock_guard lock(impl.mutex);
      for (auto& buffer : impl.buffers)
        if (buffer.ref == ref) buffer.pending = false;
    }
    impl.returned.notify_all();
  }

  ~Impl() {
    if (queue) {
      // Stopping at once gives every buffer back; disposing frees them.
      AudioQueueStop(queue, true);
      AudioQueueDispose(queue, true);
    }
  }

  bool wait(const Buffer& buffer) {
    std::unique_lock lock(mutex);
    return returned.wait_for(lock, timeout, [&] { return !buffer.pending; });
  }

  // Stops the queue at once, which gives back what it held unplayed; the next buffer
  // enqueued starts it again.
  bool stop() {
    if (started) {
      const OSStatus stopped = AudioQueueStop(queue, true);
      if (stopped != noErr) {
        status.store(stopped);
        return false;
      }
      started = false;
    }
    const std::lock_guard lock(mutex);
    for (auto& buffer : buffers) buffer.pending = false;
    return true;
  }

  std::size_t pending() {
    const std::lock_guard lock(mutex);
    return static_cast<std::size_t>(std::count_if(
        buffers.begin(), buffers.end(), [](const Buffer& b) { return b.pending; }));
  }
};

AudioOutputNode::AudioOutputNode(Graph& graph, std::uint32_t channels)
    : Node(graph), channels_(channels) {
  if (channels != 1 && channels != 2)
    throw std::invalid_argument("audio output: requires mono or stereo");
  in_ = addInput(PortType::audio(channels), "in");
}

AudioOutputNode::~AudioOutputNode() = default;

void AudioOutputNode::release() noexcept { impl_.reset(); }

void AudioOutputNode::setChannels(Graph& graph, NodeId self, std::uint32_t channels) {
  if (channels != 1 && channels != 2)
    throw std::invalid_argument("audio output: requires mono or stereo");
  const std::array changes{PortTypeChange{in_, PortType::audio(channels)}};
  setPortTypes(graph, self, changes);
  channels_ = channels;
}

void AudioOutputNode::prepare(const PrepareInfo& info) {
  if (!std::isfinite(info.sampleRate) || info.sampleRate < 1000 ||
      info.sampleRate > 384000 || std::floor(info.sampleRate) != info.sampleRate)
    throw std::invalid_argument(
        "audio output: requires an integer rate from 1000 to 384000");
  if (info.maxBlockFrames == 0 || info.maxBlockFrames > info.sampleRate)
    throw std::invalid_argument(
        "audio output: block size must be between one frame and one second");

  impl_.reset();
  error_.store(0);
  auto state = std::make_unique<Impl>();
  state->max_frames = info.maxBlockFrames;
  state->timeout = std::chrono::milliseconds(
      static_cast<long long>(std::ceil(1000 * state->buffers.size() *
                                       info.maxBlockFrames / info.sampleRate)) + 2000);

  // Interleaved 32-bit float, which the queue converts to the device's own format
  // and rate.
  AudioStreamBasicDescription format{};
  format.mSampleRate = info.sampleRate;
  format.mFormatID = kAudioFormatLinearPCM;
  format.mFormatFlags = kLinearPCMFormatFlagIsFloat | kLinearPCMFormatFlagIsPacked;
  format.mBytesPerPacket = channels_ * sizeof(float);
  format.mFramesPerPacket = 1;
  format.mBytesPerFrame = channels_ * sizeof(float);
  format.mChannelsPerFrame = channels_;
  format.mBitsPerChannel = 32;
  // No run loop: the queue gives buffers back on a thread of its own.
  check(AudioQueueNewOutput(&format, &Impl::done, state.get(), nullptr, nullptr, 0,
                            &state->queue),
        "open");
  const auto bytes =
      static_cast<UInt32>(info.maxBlockFrames * channels_ * sizeof(float));
  for (auto& buffer : state->buffers)
    check(AudioQueueAllocateBuffer(state->queue, bytes, &buffer.ref), "prepare");
  impl_ = std::move(state);
}

void AudioOutputNode::process(ProcessContext& ctx) {
  assert(impl_ && ctx.numFrames() <= impl_->max_frames);
  if (failed() || ctx.numFrames() == 0) return;
  auto& buffer = impl_->buffers[impl_->next];
  if (!impl_->wait(buffer)) {
    error_.store(kTimeout);
    return;
  }
  const auto input = ctx.audioIn(in_);
  auto* samples = static_cast<float*>(buffer.ref->mAudioData);
  for (std::uint32_t frame = 0; frame < ctx.numFrames(); ++frame) {
    for (std::uint32_t channel = 0; channel < channels_; ++channel) {
      const float sample = input.channels[channel][frame];
      samples[static_cast<std::size_t>(frame) * channels_ + channel] =
          std::isfinite(sample) ? std::clamp(sample, -1.0f, 1.0f) : 0.0f;
    }
  }
  buffer.ref->mAudioDataByteSize =
      static_cast<UInt32>(ctx.numFrames() * channels_ * sizeof(float));
  {
    // Pending before the queue has it, since it may give it back at once.
    const std::lock_guard lock(impl_->mutex);
    buffer.pending = true;
  }
  if (const OSStatus queued =
          AudioQueueEnqueueBuffer(impl_->queue, buffer.ref, 0, nullptr);
      queued != noErr) {
    {
      const std::lock_guard lock(impl_->mutex);
      buffer.pending = false;
    }
    impl_->status.store(queued);
    error_.store(kWriteFailed);
    return;
  }
  if (!impl_->started) {
    if (const OSStatus started = AudioQueueStart(impl_->queue, nullptr);
        started != noErr) {
      impl_->status.store(started);
      error_.store(kStartFailed);
      return;
    }
    impl_->started = true;
  }
  impl_->next = (impl_->next + 1) % impl_->buffers.size();
}

bool AudioOutputNode::drain() {
  if (failed()) return false;
  if (!impl_) return true;
  for (auto& buffer : impl_->buffers) {
    if (!impl_->wait(buffer)) {
      error_.store(kTimeout);
      return false;
    }
  }
  return true;
}

std::size_t AudioOutputNode::drop() {
  if (failed() || !impl_) return 0;
  const auto dropped = impl_->pending();
  if (!impl_->stop()) {
    error_.store(kDropFailed);
    return 0;
  }
  return dropped;
}

std::size_t AudioOutputNode::queued() const {
  if (!impl_) return 0;
  return impl_->pending();
}

std::string AudioOutputNode::errorMessage() const {
  const auto error = error_.load();
  if (error == 0) return {};
  if (error == kTimeout) return "audio output: device did not return a buffer in time";
  const std::string status =
      impl_ ? " (Core Audio " + std::to_string(impl_->status.load()) + ")" : "";
  if (error == kStartFailed) return "audio output: starting the device failed" + status;
  if (error == kDropFailed)
    return "audio output: dropping the queued audio failed" + status;
  return "audio output: write failed" + status;
}

} // namespace modular::nodes
