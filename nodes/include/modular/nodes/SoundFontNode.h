#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "modular/Graph.h"
#include "modular/Node.h"
#include "Payloads.h"
#include "SoundFont.h"

namespace modular::nodes {

// A SoundFont 2 instrument: notes on one event<midi> input, stereo on one
// audio<2> output. It owns the loaded file as its stored content and plays one
// preset of it on every MIDI channel, from a fixed pool of internal voices.
//
// A voice is one sounding sample: every instrument zone a note matches plays
// as its own mono voice, placed by its pan. Its generators are its zone's plus
// its modulators' outputs (the default ones and the file's), evaluated at its
// note-on. A note-off starts a voice's release and frees nothing; a voice
// ends by itself, when its envelope has fallen 96 dB after its attack or its
// sample has run out with no loop left. A note in an exclusive class ends
// every other sounding voice of that class, each fading out over 6 ms. When
// too few voices are free, a note-on takes whole notes, released before held
// and oldest first, each fading out the same way. A key struck again starts a
// new note beside the old one, and its note-offs end its held notes oldest
// first, whatever has become of their voices.
//
// Controls. A node follows no controller unless its builder asks for control
// inputs: every controller is then held at General MIDI's power-on value, a
// voice's modulators are fixed for its life, and the sustain pedal does
// nothing. A node built with control inputs has seven value inputs, a sustain
// pedal and six controllers (Control, below), and follows them, each step
// from its own frame (Buffers.h):
//
//   - While the pedal is on, a note-off that finds a held note is held: the
//     note keeps sounding, and counts as held when the pool takes notes. On
//     the frame the pedal goes off every held note-off runs, in the order
//     they came (SoundFont 2.04, section 9.2).
//   - The six controllers are the sources of every modulator that reads them,
//     the default ones and the file's. When one steps, each sounding voice
//     whose modulators read it works its generators out again and plays on
//     from them: its pitch, filter and depths from that frame, its level and
//     its place over ValueRamp's 5 ms from that frame, as the mixer's gain
//     moves. A stage of an envelope takes its time and level when it begins,
//     so one already begun keeps them, and an LFO keeps its delay.
//   - On one frame the controllers come first, then the pedal, then the
//     MIDI, so a note-on or a note-off sees that frame's values.
//
// Such a node ignores controllers in its MIDI, as every node does: a
// controller reaches it only through its inputs. An input left unwired reads
// zero, as every value input does, which is silence for the volume.
//
// The node holds its file one of two ways. Loaded whole, the file is its stored
// content. Linked, the node also remembers where the file is, and a graph saves
// that place; a linked node whose file is lost stays in the graph, silent, and
// says so in warnings(). A node never given a file refuses to prepare.
//
// Loading parses the whole file at authoring time. prepare() never reads the
// file again: it resets the pool for the sample rate, so a fresh Engine on the
// same graph renders from a clean start. Each note-on derives its voices at
// that rate.
class SoundFontNode : public Node {
public:
  static constexpr std::uint32_t kDefaultVoiceLimit = 256;

  // What a node does about the pedal and the controllers: hold each at its
  // power-on value, or follow its control inputs.
  enum class Controls : std::uint8_t { kHeld, kInputs };

  // The control inputs, in their order among the node's inputs after `midi`.
  // Each is a float value. A value past a controller's range is held at its
  // end, a value need not be whole, and a non-number is the resting value.
  enum class Control : std::uint8_t {
    kSustain,    // `sustain`: a flag, on from one half
    kModWheel,   // `mod-wheel`, CC1: 0 to 127, resting at 0
    kVolume,     // `volume`, CC7: 0 to 127, resting at 100
    kPan,        // `pan`, CC10: 0 to 127, resting at 64
    kExpression, // `expression`, CC11: 0 to 127, resting at 127
    kPitchBend,  // `pitch-bend`: -8192 to 8191, resting at 0
    kPressure,   // `pressure`, channel pressure: 0 to 127, resting at 0
  };
  static constexpr std::size_t kControlCount = 7;
  static_assert(static_cast<std::size_t>(Control::kPressure) + 1 == kControlCount);

  explicit SoundFontNode(Graph& graph, Controls controls = Controls::kHeld);
  SoundFontNode(Graph& graph, SoundFont soundFont, Controls controls = Controls::kHeld);

  PortId midiIn() const { return midi_; }
  PortId out() const { return out_; }

  bool hasControlInputs() const { return controls_ == Controls::kInputs; }
  // A control's input, or kNoPort on a node without control inputs.
  PortId controlIn(Control control) const {
    return control_ins_[static_cast<std::size_t>(control)];
  }

  bool ready() const { return sound_font_.has_value(); }
  // The loaded file, its bytes the node's stored content. Throws while empty.
  const SoundFont& soundFont() const {
    if (!ready()) throw std::invalid_argument("soundfont: load a soundfont first");
    return *sound_font_;
  }
  // Edit-only. A failed load throws and keeps the previous content. A load
  // selects the file's lowest preset and keeps the voice limit, and ends any
  // link: the node then owns the file whole.
  void load(std::span<const std::uint8_t> bytes);
  void load(const std::filesystem::path& path);

  // A linked node remembers where its file is, so a graph can save that place
  // in the file's stead (ADR-0007). The node never opens the file itself: its
  // caller reads it and hands over the bytes.
  bool linked() const { return link_.has_value(); }
  // Where the linked file is, as the node was told. Throws while not linked.
  const std::filesystem::path& linkedFile() const {
    if (!linked()) throw std::invalid_argument("soundfont: no linked file");
    return link_->file;
  }
  // Edit-only. As load(bytes), with the node then linked to `file`. A failed
  // load throws and keeps the previous content and link.
  void loadLinked(std::filesystem::path file, std::span<const std::uint8_t> bytes);
  // The same with the file already parsed, so the slow part can be done apart
  // from the node, and before a graph that is running is touched.
  void loadLinked(std::filesystem::path file, SoundFont soundFont);
  // Edit-only; what Open uses. Links the node to `file` and to the preset that
  // was wanted, whatever has become of the file. `bytes` are the file's, or
  // nothing when it could not be read. With bytes that parse and hold the
  // preset the node is ready. Otherwise it is not ready but still prepares,
  // renders silence, keeps reporting that preset as its own and says why in
  // warnings().
  void restoreLink(std::filesystem::path file,
                   std::optional<std::span<const std::uint8_t>> bytes,
                   std::uint16_t bank, std::uint16_t program);
  // One warning while the node is linked to a file it cannot play, naming the
  // file: "soundfont: cannot find sounds/piano.sf2". Authored state only.
  std::vector<std::string> warnings() const override;
  // What the loaded file uses that the node ignores or skips, built at load,
  // each kind once; empty while the node is empty. process() never reads it.
  std::span<const std::string> ignored() const {
    if (!ready()) return {};
    return sound_font_->ignored();
  }

  // The selected preset; zero while the node is empty, and the wanted preset
  // while a linked file cannot be played.
  std::uint16_t bank() const { return preset_.bank; }
  std::uint16_t program() const { return preset_.program; }
  // Edit-only. Throws for a preset the loaded file lacks.
  void setPreset(std::uint16_t bank, std::uint16_t program);

  std::uint32_t voiceLimit() const { return voice_limit_; }
  // Edit-only. Accepts 1 to 65535.
  void setVoiceLimit(std::uint32_t limit);

  void prepare(const PrepareInfo& info) override;
  void process(ProcessContext& ctx) override;

private:
  enum class Stage : std::uint8_t {
    kDelay, kAttack, kHold, kDecay, kSustain, kRelease, kOff
  };

  // How many frames an envelope's timed stages last, derived at a note-on.
  struct Timeline {
    std::uint64_t delay = 0, attack = 0, hold = 0;
    std::uint64_t decay = 0; // frames from the peak to the sustain or the end
    bool decayEnds = false;  // the decay ends the envelope instead of sustaining
    double sustain = 1;      // the level the decay falls to
  };

  // Where an envelope is. Both envelopes share their stages' timing; they
  // differ in how their decay and release move the level.
  struct Envelope {
    Timeline timeline;
    Stage stage = Stage::kDelay;
    std::uint64_t frame = 0;         // frames into the stage
    std::uint64_t releaseFrames = 0; // the release's length, from its start
    double level = 0; // in decay, sustain and release: the volume's level for
                      // the next frame, or the modulation's at the release start
    // Passes over finished stages, so the stage holds the next frame. False
    // once the envelope is off.
    bool settle();
    void release(double from, std::uint64_t frames);
  };

  // A low-frequency oscillator, the specification's triangle: 0 through its
  // delay, then up from 0 to 1, down to -1 and back to 0 every period.
  struct Lfo {
    std::uint64_t delay = 0; // frames left before it starts
    double step = 0;         // periods per frame
    double phase = 0;        // where it is in its period, from 0 to 1
    double value() const;    // this frame's
    void advance();          // to the next frame
  };

  // The voice's two-pole low-pass, a state-variable filter whose coefficients
  // follow the cutoff in whole cents.
  struct Filter {
    std::optional<std::int64_t> cents; // the cutoff the coefficients are for
    double a1 = 0, a2 = 0, a3 = 0;
    double state1 = 0, state2 = 0;
    void tune(std::int64_t cutoff, double rate, double damping);
    double step(double in);
  };

  // One zone of the selected preset, with the modulators a note evaluates on
  // it: the default ones no instrument modulator replaces, then the
  // instrument's, then the preset's. Choosing the preset makes them, at
  // authoring time, so prepare() allocates nothing for them.
  struct PlayedZone {
    SoundFont::Zone zone;
    std::vector<SoundFont::Modulator> modulators;
    std::uint8_t reads = 0; // the controllers its modulators read, a bit each
  };

  // A zone's generators for a note under the controllers in force: the
  // zone's own plus its modulators' outputs, within their ranges. The pitch
  // wheel's default modulator moves the pitch itself, which is no generator.
  struct Generated {
    SoundFont::Values generators{};
    double pitch = 0; // cents
  };

  // A level that moves to a new value in a straight line, a frame at a time,
  // and is that value exactly once there.
  struct Glide {
    double value = 0, target = 0, step = 0;
    std::uint32_t left = 0; // frames still to move
    void jump(double to);
    void move(double to, std::uint32_t frames);
    void advance();
  };

  // A voice's gain and its place between the channels, which a controller
  // moves together.
  struct Mix {
    // The gain of the voice's total attenuation (initialAttenuation plus its
    // modulators, clamped), times the filter's at DC.
    Glide gain;
    Glide left, right;   // its pan's gain in each channel
    bool moving = false; // one of them may be on its way
    void jump(double toGain, double toLeft, double toRight);
    void move(double toGain, double toLeft, double toRight, std::uint32_t frames);
    void advance();
  };

  // A sounding sample. Its note-on derives what it plays from its zone's
  // generators plus its modulators' outputs for the note. They are fixed for
  // its life unless the node has control inputs and a controller they read
  // steps (shape()).
  struct Voice {
    bool active = false;
    bool held = false;
    bool sustained = false; // its note-off came and the pedal holds it
    bool looping = false;
    std::uint64_t note = 0;    // its note-on's number in stream order
    std::uint64_t ordinal = 0; // which of its key's note-ons started it
    std::uint64_t noteOff = 0; // its note-off's number, once it has come
    std::uint8_t channel = 0, key = 0;
    // What its generators are worked out from: its zone among those of the
    // choice of preset it began under, and the key and velocity its
    // modulators read.
    std::size_t zone = 0;
    std::uint32_t selection = 0;
    std::uint8_t zoneKey = 0, zoneVelocity = 0;
    std::uint8_t exclusiveClass = 0; // 0 for none
    // An ended voice's frames left to fade out, its next frame's gain being
    // fadeLeft over the fade's length; 0 for a voice that is not fading.
    std::uint32_t fadeLeft = 0;
    // Its points: the first it plays, in the sample data, and from there the
    // count it plays and its loop.
    std::uint32_t start = 0;
    std::size_t points = 0, loopStart = 0, loopEnd = 0;
    bool loopsInRelease = false; // its loop lasts through its release
    double rateRatio = 1;        // its sample's rate over the graph's
    Mix mix;
    double damping = 0; // the filter's 1 / Q
    double releaseFramesPerDb = 0, releaseFactor = 1;
    double modReleaseFrames = 0; // the modulation release's, for a full change
    // What the envelopes and LFOs move, at their full level: cents of pitch
    // and cutoff, and centibels of volume.
    double modEnvToPitch = 0, modLfoToPitch = 0, vibLfoToPitch = 0;
    double modEnvToFilterFc = 0, modLfoToFilterFc = 0, modLfoToVolume = 0;
    bool pitchMoves = false; // an envelope or an LFO moves the pitch
    Envelope volume, modulation;
    double decayFactor = 1;    // the volume's fall per frame in its decay
    double modDecayFrames = 0; // the modulation decay's frames for a full change
    Lfo modLfo, vibLfo;
    // Cents from the zone's root, scaled and tuned, before modulation.
    double pitch = 0;
    double position = 0, increment = 0;
    // Cents: initialFilterFc plus its modulators, before the modulation
    // envelope and LFO.
    double baseCutoff = 0;
    Filter filter;
  };

  // One place in the pool: its voice and, beside it, the last voice ended
  // early there, taken or ended by its exclusive class, while that one fades
  // out. The tail does not count against the voice limit.
  struct Slot {
    Voice voice, tail;
  };

  // One key's notes, a key being a channel and a key number. They are counted
  // whatever has become of their voices, so a note-off ends the note it
  // belongs to, the key's oldest held one, even when that note's voices have
  // already ended.
  struct KeyNotes {
    std::uint64_t noteOns = 0;  // its note-ons so far
    std::uint64_t noteOffs = 0; // its note-offs that found a held note
  };

  struct Selection {
    std::vector<PlayedZone> zones;
    std::uint32_t voicesPerNote;
  };

  void adopt(SoundFont soundFont);
  Selection prepareSelection(std::vector<SoundFont::Zone> zones) const;
  void select(SoundFont::PresetNumber preset, Selection&& selection) noexcept;
  void follow(const ProcessContext& ctx, std::uint32_t frame);
  void noteOn(std::uint8_t channel, std::uint8_t key, std::uint8_t velocity);
  void noteOff(std::uint8_t channel, std::uint8_t key);
  void start(Voice& voice, std::size_t zone, std::uint8_t key,
             std::uint8_t velocity) const;
  Generated generate(const PlayedZone& played, int key, int velocity) const;
  void shape(Voice& voice, const PlayedZone& played, const Generated& generated,
             bool sounding) const;
  std::size_t takeNote();
  void fadeOut(Slot& slot) const;
  static void startRelease(Voice& voice);
  void render(Voice& voice, float* left, float* right, std::uint32_t from,
              std::uint32_t to) const;
  static bool sounds(Voice& voice);
  static double volume(const Voice& voice);
  static double modulation(const Voice& voice);

  PortId midi_ = kNoPort, out_ = kNoPort;
  Controls controls_ = Controls::kHeld;
  std::array<PortId, kControlCount> control_ins_{}; // kNoPort without inputs
  // Where a linked node's file is and, while it cannot be played, why not.
  struct Link {
    std::filesystem::path file;
    std::string trouble; // the warning; empty while the file plays
  };

  std::optional<SoundFont> sound_font_;
  std::optional<Link> link_;
  SoundFont::PresetNumber preset_;
  std::vector<PlayedZone> zones_;
  std::uint32_t voices_per_note_ = 0; // the most voices one note can start
  // How many times a preset has been chosen. A voice keeps the count it began
  // under, so a controller never works one out again from the zones of a
  // preset chosen since.
  std::uint32_t selections_ = 0;
  std::uint32_t voice_limit_ = kDefaultVoiceLimit;

  // Execution state, built by prepare().
  double rate_ = 0;
  std::uint32_t fade_frames_ = 1;  // an ended voice's fade, 6 ms
  std::uint32_t glide_frames_ = 1; // a sounding voice's way to a new level, 5 ms
  // The controllers in force, in Control's order after the pedal: General
  // MIDI's power-on values until an input says otherwise. The pitch wheel's
  // is counted from 0 to 16383, as a modulator reads it.
  std::array<double, kControlCount - 1> controllers_{};
  bool pedal_ = false;
  std::vector<Slot> slots_;    // the pool, one slot per voice of the limit
  std::vector<Voice> starting_; // a note's voices before they take slots
  std::vector<KeyNotes> keys_; // 16 channels of 128 keys
  std::uint64_t events_ = 0;   // note-ons and note-offs so far, which numbers each
};

} // namespace modular::nodes
