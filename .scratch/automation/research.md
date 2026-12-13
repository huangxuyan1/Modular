# Automation and modulation in DAWs, plugin standards, VCV Rack and SoundFont

Research only. Nothing here is a recommendation for Modular. Sources were read on
2026-12-10. Modulation as its own layer is not only an Ableton idea: Bitwig, REAPER,
Cubase (14.0 help onward), CLAP, VCV Rack and the SoundFont format all have one. The products
differ in where modulation lives and how it combines with the parameter. Almost every
product treats automation as an absolute value over time; modulation, where it exists, is
an offset or a scale applied on top of that value. Several products also offer *relative
automation* (Bitwig clip automation, Logic Relative and Trim, Cubase Trim, Studio One Trim,
Live clip modulation envelopes), which blurs the line between the two. MIDI controllers sit
in a third place. Depending on the product they are MIDI data in clips, automation data,
values the host maps onto parameters, modulation sources, or (for the SoundFont sustain
pedal) a rule about when notes end.

## Sources

Each tag is cited inline as `[tag]`. "Sections read" names what I actually read.

| tag | what, sections read | URL |
|---|---|---|
| `[AL-auto]` | Live 12 Reference Manual, ch. 25 Automation and Editing Envelopes (25.1–25.5) | https://www.ableton.com/en/manual/automation-and-editing-envelopes/ |
| `[AL-clipenv]` | Live 12 manual, ch. 27 Clip Envelopes | https://www.ableton.com/en/manual/clip-envelopes/ |
| `[AL-m4l]` | Live 12 manual, ch. 33 Max for Live Devices: 33.2.2 Envelope Follower, 33.2.3 LFO, 33.2.4 Shaper, 33.3.1 Envelope MIDI, 33.3.2 Expression Control, 33.3.6 Shaper MIDI | https://www.ableton.com/en/live-manual/12/max-for-live-devices/ |
| `[AL-mpe]` | Live 12 manual, Editing MPE | https://www.ableton.com/en/live-manual/12/editing-mpe/ |
| `[AL-inst]` | Live 12 manual, ch. 31 Instrument Reference: 31.3.6 Drift Mod, 31.8.6 Meld Matrix, 31.13.5 Wavetable Matrix, 31.13.7 Wavetable MIDI | https://www.ableton.com/en/manual/live-instrument-reference/ |
| `[AL-rn]` | Live 12 release notes (latest listed: 12.4.16, 2026-10-30) | https://www.ableton.com/en/release-notes/live-12/ |
| `[BW-auto]` | Bitwig Studio user guide (labelled 5.3), ch. 9 Automation | https://www.bitwig.com/userguide/latest/automation |
| `[BW-autoed]` | Bitwig guide, The Automation Editor Panel (clip editing mode, relative automation) | https://www.bitwig.com/userguide/latest/the_automation_editor_panel/ |
| `[BW-mod]` | Bitwig guide, The Unified Modulation System | https://www.bitwig.com/userguide/latest/the_unified_modulation_system |
| `[BW-modlist]` | Bitwig guide, Modulators (device list); On Grid Signals → Working with Modulators | https://www.bitwig.com/userguide/latest/modulator/ ; https://www.bitwig.com/userguide/latest/on_grid_signals/ |
| `[BW-notes]` | Bitwig guide, ch. 11 Working with Note Events (note expressions) | https://www.bitwig.com/userguide/latest/working_with_note_events |
| `[BW-6.0]` | Bitwig Studio 6.0 release notes (released 2026-03-11) | https://downloads.bitwig.com/6.0/Release-Notes-6.0.html |
| `[FL-clip]` | FL Studio online manual, Automation Clips (Playlist) | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist_automationclip.htm |
| `[FL-event]` | FL manual, Event Editor; Mouse & Controller Recording | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/automation_eventeditor.htm ; …/html/recording_automation.htm |
| `[FL-link]` | FL manual, Linking & Using External Hardware Controllers (Remote control settings); Automation mapping formula | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/automation_linking.htm ; …/html/automation_form.htm |
| `[FL-int]` | FL manual, Linking & Using Internal Controller Sources | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/automation_internal.htm |
| `[FL-plug]` | FL manual, plug-in pages: Fruity Peak Controller, Fruity Formula Controller, Patcher | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Peak%20Controller.htm ; …/plugins/Fruity%20Formula%20Controller.htm ; …/plugins/Patcher.htm |
| `[LP-auto]` | Logic Pro for Mac User Guide (picker lists 13.0 as current): Automation overview; Record live automation; Automation settings | https://support.apple.com/guide/logicpro/automation-overview-lgcpb1a1ea03/mac ; …/record-live-automation-lgcpb1a6c15d/mac ; …/automation-settings-lgcp8aa8f24b/mac |
| `[LP-modes]` | Logic guide, Choose automation modes | https://support.apple.com/guide/logicpro/choose-automation-modes-lgcpb1a6ab26/mac |
| `[LP-regtrk]` | Logic guide, Track automation vs. region automation; Automation/MIDI area in the Piano Roll Editor | https://support.apple.com/guide/logicpro/track-automation-vs-region-automation-lgcp967649d0/mac ; …/automationmidi-area-in-the-piano-roll-editor-lgcpa90a61bf/mac |
| `[LP-audio]` | Logic guide, General Audio settings (Sample Accurate Automation) | https://support.apple.com/guide/logicpro/lgcp0ed343a9/mac |
| `[LP-modul]` | Logic guide, Modulator overview; Modulator LFO; Modulator envelope | https://support.apple.com/guide/logicpro/lgce105de089/mac ; …/lgce33e350b8/mac ; …/lgce38ab43ef/mac |
| `[LP-mpe]` | Logic guide, Use MPE with software instruments | https://support.apple.com/guide/logicpro/use-mpe-with-software-instruments-lgcp8f599497/mac |
| `[RP-api]` | REAPER ReaScript API docs: GetSetAutomationItemInfo, TrackFX_GetNamedConfigParm (`param.X.*`), GetSetMediaTrackInfo (`I_AUTOMODE`), MIDI_GetAllEvts, InsertEnvelopePoint | https://www.reaper.fm/sdk/reascript/reascripthelp.html |
| `[RP-new]` | REAPER changelog, entries cited by version | https://www.reaper.fm/whatsnew.txt |
| `[CB-modes]` | Cubase Pro 15.0 help: Automation Modes; Trim | https://www.steinberg.help/r/cubase-pro/15.0/en/cubase_nuendo/topics/automation/automation_automation_modes_c.html ; …/automation/automation_trim_c.html |
| `[CB-mods]` | Cubase Pro 15.0 help: Modulators; Adding Modulators; LFO; New Features | https://www.steinberg.help/r/cubase-pro/15.0/en/cubase_nuendo/topics/modulators/modulators_c.html ; …/modulators/modulator_adding_t.html ; …/modulators/lfo_modulator_r.html ; …/new_features/new_features.html |
| `[CB-mods14]` | Cubase Pro 14.0 help, Modulation Connections on Control Panels; Nuendo 14.0 help (shared topic), Modulator Control Panel | https://www.steinberg.help/r/cubase-pro/14.0/en/cubase_nuendo/topics/modulators/modulation_connections_in_panels_r.html ; https://www.steinberg.help/r/nuendo/14.0/en/cubase_nuendo/topics/modulators/modulator_panel_r.html |
| `[CB-cc]` | Cubase Pro 15.0 help: Continuous Controllers and MIDI Automation; MIDI Controller Automation Setup Dialog; Automation Merge Modes | https://www.steinberg.help/r/cubase-pro/15.0/en/cubase_nuendo/topics/midi_editors/midi_editors_continuous_controllers_and_midi_automation_c.html ; …/midi_editors_midi_controller_automation_setup_r.html ; …/midi_editors_automation_merge_modes_r.html |
| `[CB-old]` | Older help, seen through search excerpts: Cubase AI 10, MIDI Part Data vs. Track Automation; Cubase Pro 10.5, Extracting MIDI Automation | https://steinberg.help/cubase_ai/v10/en/cubase_nuendo/topics/automation/automation_midi_part_data_vs_track_automation_c.html ; https://archive.steinberg.help/cubase_pro/v10.5/en/cubase_nuendo/topics/midi_processing/midi_processing_midi_automation_extract_t.html |
| `[FS-auto]` | Fender Studio Pro 8.2 manual (Studio One's manual address redirects here): Automation Types; Automation Modes; Editing Automation Curves | https://fenderstudiopromanual.fender.com/en/Content/Automation_Topics/Automation_Types.htm ; …/Automation_Modes.htm ; …/Editing_Automation_Envelopes.htm |
| `[FS-part]` | Fender Studio Pro manual: Instrument Part Automation; Automation with Hardware Controllers; Multi Instruments | https://fenderstudiopromanual.fender.com/en/Content/Automation_Topics/Instrument_Part_Automation.htm ; …/Control_Link_Topics/Automation_with_Hardware.htm ; …/Built-In_Instruments_Topics/Multi_Instruments.htm |
| `[VST3-param]` | VST 3 Developer Portal, Parameters and Automation | https://steinbergmedia.github.io/vst3_dev_portal/pages/Technical+Documentation/Parameters+Automation/Index.html |
| `[VST3-hdr]` | `vst3_pluginterfaces` master: `vst/ivstparameterchanges.h`, `vst/ivsteditcontroller.h`, `vst/ivstnoteexpression.h` | https://raw.githubusercontent.com/steinbergmedia/vst3_pluginterfaces/master/vst/ |
| `[VST3-midi]` | VST 3 Developer Portal, About MIDI in VST 3; Version 3.8.0 (2025-10-20) | https://steinbergmedia.github.io/vst3_dev_portal/pages/Technical+Documentation/About+MIDI/Index.html ; …/pages/Versions/Version+3.8.0.html |
| `[CLAP]` | `free-audio/clap` main (1.2.11 per `version.h`): `include/clap/events.h`, `ext/params.h` (overview, scenarios I–VI, flags), `ext/param-indication.h` | https://raw.githubusercontent.com/free-audio/clap/main/include/clap/ |
| `[AU-doc]` | Apple Developer Documentation, Audio Toolbox: AUParameterEvent, AURenderEventType, AudioUnitParameterEvent, AudioUnitScheduleParameters, AUScheduleParameterBlock, scheduleParameterBlock, AUParameterAutomationEventType | https://developer.apple.com/documentation/audiotoolbox/auparameterevent (and sibling pages) |
| `[VCV-man]` | VCV Rack manual: Voltage Standards; Plugin Development Tutorial; Core | https://vcvrack.com/manual/VoltageStandards ; https://vcvrack.com/manual/PluginDevelopmentTutorial ; https://vcvrack.com/manual/Core |
| `[VCV-free]` | VCV Free modules page (VCO, VCF, Delay, CV Mix, 8vert, VCA) | https://vcvrack.com/Free |
| `[SF2]` | SoundFont Technical Specification 2.04 (document dated 2006-02-03): §8.2–8.5, §9.2, §9.5. Copy hosted by polyphone.io, not E-mu | https://polyphone.io/doc/files/sf_specifications_v2.04.pdf |

Not read: the REAPER User Guide PDF (v7.86, 28 MB, over the fetch tool's 10 MB limit; I
did not download it to disk), Apple's SDK headers (docs pages only), Max/MSP and Reaktor.
One secondary source is used and labelled: a Fender user-feedback forum.

---

## 1. Ableton Live 12

Current release: 12.4.16, 2026-10-30 `[AL-rn]`.

**Automation.**

- *Where.* Arrangement track envelopes, shown over clips or in lanes `[AL-auto 25.1, 25.5]`.
  Session automation is stored in clips and becomes track automation when the clips are
  recorded or copied into the Arrangement `[AL-auto 25.2]`. Arrangement clips hold no
  automation in Clip View, only modulation `[AL-clipenv]`.
- *Targets.* Almost every mixer and device control; song tempo too `[AL-auto 25.5.8]`.
  Sends are not named on that page; clip modulation of sends is documented `[AL-clipenv]`.
- *Data.* Breakpoints with optional curves; grid-wide drawn steps; shape presets (periodic
  waves, ramps, ADSR); a discrete axis for switches `[AL-auto 25.5.1–25.5.5]`.
- *Absolute.* Automation sets the control's value at each point `[AL-clipenv]`.
- *Writing.* Automation Arm plus recording. Mouse input acts like touch; MIDI controller
  input acts like latch until the loop end `[AL-auto 25.2.1]`.
- *Moving an automated control* outside recording overrides it and turns its LED off. A
  Re-Enable Automation button restores all; a context-menu item restores one; relaunching a
  Session clip re-enables its automation `[AL-auto 25.4]`.
- *Time resolution.* Not documented.

**Clip envelopes: automation versus modulation.**

- A Session clip envelope is automation or modulation, chosen by a toggle. An Arrangement
  clip envelope is modulation only `[AL-clipenv]`.
- Modulation does not set a value; it changes the current value relatively. So both can act
  on one parameter: the manual's example is a rising modulation over an automated fade-out
  `[AL-clipenv]`.
- The rule depends on the target `[AL-clipenv]`: clip gain is a percentage of the slider
  (it can only reduce); track volume has its own stage after the fader; sends are a relative
  percentage that cannot exceed the knob; pan depth depends on the knob's position; audio
  transpose is added and clipped to ±48 semitones; device modulation can never set an
  absolute value.
- Automation draws red; modulation draws blue and shows as a blue arc on knobs
  `[AL-clipenv]`.
- An unlinked envelope has its own loop length and can serve as an LFO `[AL-clipenv]`.

**Max for Live modulators.**

- LFO, Shaper and Envelope Follower (audio effects); Envelope MIDI, Shaper MIDI and
  Expression Control (MIDI effects). Each maps to up to eight parameters `[AL-m4l]`.
- **Live distinguishes two modes.** A Mod toggle picks Modulation (default) or Remote
  Control. In Modulation, the target stays adjustable and the output applies relative to
  it, with a polarity and an amount. In Remote Control, the device alone sets the value, the
  target cannot be moved by hand, and Min/Max scale the range. Expression Control calls the
  choice Modulate or Remote Control `[AL-m4l]`.
- Depth (or Amount) and Offset shape the output `[AL-m4l]`.
- One instance per track. The MIDI variants retrigger from notes; nothing describes
  per-voice output `[AL-m4l]`.
- Not documented in the sections read: interaction with automation on the mapped
  parameter; update rate.

**MIDI controllers in clips.** A MIDI clip's envelope chooser has a "MIDI Ctrl" category
(controllers up to 119, plus entries such as pitch bend). Recorded or imported controller
data appears there `[AL-clipenv]`. It is MIDI data for the instrument, separate from device
automation. Live's instruments read some controllers as modulation sources: Wavetable's
MIDI tab offers Velocity, Note, Pitch Bend, Aftertouch, Mod Wheel and Random, and the manual
suggests clip envelopes when no hardware controller exists `[AL-inst 31.13.7]`.

**MPE.** Expression lives on each note: Pitch, Slide, Pressure, Velocity and Release
Velocity, edited as per-note breakpoint envelopes that move with the note `[AL-mpe]`. The
chapter does not relate it to clip envelopes or automation `[AL-mpe]`. Instruments use it
in their own matrices: Drift offers Pressure and Slide, Meld offers MPE pitch bend and slide
`[AL-inst 31.3.6, 31.8.6]`. In Wavetable's matrix a target is either additive (the sum of
sources is added to the current value) or multiplicative (the product scales it)
`[AL-inst 31.13.5]`.

## 2. Bitwig Studio

The online guide is labelled 5.3. Bitwig 6.0 shipped on 2026-03-11 and changed automation
`[BW-6.0]`. I found no 6.x guide, so 6.x behaviour comes from release notes only.

**Automation.**

- *Where.* Track automation in Arranger lanes: one lane follows the last-touched
  parameter; fixed lanes can be added `[BW-auto]`. Clip automation attaches to a clip; all
  Launcher automation is clip automation `[BW-autoed]`. 6.0 adds automation clips: blocks
  that follow or lock to a parent clip; recording can target them or track automation
  `[BW-6.0]`.
- *Targets.* Mixer and device parameters, including nested devices. MIDI lanes carry pitch
  bend, channel pressure and CC `[BW-auto]`. Transport parameters (tempo, key, scale, time
  signature, groove) since 6.0 `[BW-6.0]`.
- *Data.* Breakpoints with a curve per segment `[BW-auto]`. 6.0 adds hold points, a seeded
  random spread per point, and stepped drawing `[BW-6.0]`.
- *Absolute or relative.* Track automation is absolute `[BW-auto]`. Clip automation has
  three kinds that coexist on one parameter: absolute (real units), additive (shifts by up to
  ±50 % of the range) and multiplicative (scales from 100 % to 0 %). Absolute sets the base,
  additive offsets it, multiplicative applies last. The guide calls relative automation a
  form of modulation `[BW-autoed]`. The 6.0 notes do not mention these kinds.
- *Write modes.* Latch, Touch, Write `[BW-auto]`. 6.0: one Automation Write button for
  Arranger and Launcher, overdub, and Touch stops at touch-off `[BW-6.0]`.
- *Moving an automated control* overrides it until Restore Automation Control `[BW-auto]`.
- *Time resolution.* Not documented for automation.

**Modulation.**

- *Where.* Modulator devices in slots of a device's Modulators pane, and on tracks including
  group and master; the master track reaches transport controls such as tempo `[BW-mod]`.
  Some instruments have built-in sources `[BW-mod]`.
- *How it combines.* Each connection has an amount relative to the parameter's current
  value; the range may pass the parameter's limits; the knob stays usable and shifts the
  modulated range `[BW-mod]`. Each connection has a transfer function (linear, positives,
  negatives, absolute, toward zero, exponential, logarithmic). Another source can scale one
  connection's depth, after the transfer function `[BW-mod]`.
- *With automation.* The order is not stated. A level indicator that moves apart from the
  control shows modulation `[BW-autoed]`.
- *Per voice.* Sources are monophonic or polyphonic (one signal per note); a Per-Voice
  option makes an LFO polyphonic; nested devices get polyphonic sources summed to mono; CLAP
  plug-ins may accept polyphonic modulation; voice stacking layers up to 16 voices per note
  `[BW-mod]`.
- *Rate.* All modulators are mono and run at the project sample rate; Grid signals are
  stereo at four times the rate. An Audio Rate modulator turns audio into an unaveraged
  control `[BW-modlist]`.
- *Saved or recorded.* No recording of modulator output and no modulation lane described.
- *Controllers.* The MIDI modulator extracts CC, pressure or pitch bend from the device's
  input as a source. The Expressions modulator extracts velocity, release velocity, timbre
  and pressure, polyphonically `[BW-modlist]`.
- 6.0: phase and pitch-class targets wrap instead of clipping when modulated `[BW-6.0]`.

**Note expressions.** Per note in the clip: velocity, chance, gain, pan, timbre, pressure
and micro-pitch. Timbre and pressure are modulation sources; micro-pitch works with Bitwig
instruments and CLAP plug-ins. Expressions act inside the instrument, early in the chain;
track automation acts at the mixer. So gain expression and volume automation are separate
stages, and pan expression ignores pan automation `[BW-notes]`.

## 3. FL Studio

The online manual states no version.

**Automation clips.**

- *Where.* A separate clip type: a generator in a Channel, placed on the Playlist,
  independent of patterns `[FL-clip, FL-event]`.
- *Targets.* Any linked control in FL or a plug-in. One clip can drive several controls; one
  control can follow several clips `[FL-clip]`.
- *Data.* Points from 0 to 1 with a tension per segment; segment types such as single and
  double curve, hold, stairs, pulse, wave and half sine; Min and Max knobs rescale the
  output `[FL-clip]`.
- *Built-in LFO.* With Multiply on, the clip's LFO scales the envelope; off, it is added
  `[FL-clip]`.
- *Start value.* The control's value at creation is restored at song start `[FL-clip]`.
- *Notes* can trigger a clip, which then automates while held `[FL-clip]`.
- *Recording.* A clip cannot be recorded into. Live movements become event data, convertible
  later, because live recording yields too many points (384 per bar at 96 PPQ) `[FL-event]`.
- *Absolute or relative; moving an automated control.* Not stated in the pages read.

**Event editor.** Event data belongs to a pattern, any number of sets per pattern, values
0–100 %, time bounded by the project PPQ. Tools include interpolation, Scale Levels and an
LFO tool; data can become an automation clip `[FL-event]`.

**Link to controller.** The Remote control settings dialog links a control to a MIDI port,
channel and CC, or to an internal controller. The mapping formula takes one variable,
Input, default 1:1, with Linear (absolute) and Incremental (relative, for endless encoders)
presets. It offers a smoothing time and Remove Conflicts, which replaces existing links
`[FL-link]`. The examples imply a 0–1 input range; that is my inference `[FL-link]`.

**Internal controllers as the modulation story.**

- Listed sources: automation clips, Control Surface, Event Editor, Envelope, Formula,
  Keyboard and Peak Controllers, X-Y and X-Y-Z, Touch Controllers, Transmitter, VFX Envelope,
  ZGameEditor Visualizer `[FL-int]`. No "Fruity LFO" is listed; LFOs sit inside Peak
  Controller and automation clips.
- Peak Controller: output from input level, its LFO, or both; Base sets the lowest output;
  Volume spans −200 % to +200 %; outputs Peak, LFO and Peak+LFO `[FL-plug]`.
- Formula Controller: knobs a, b, c, song time, tempo and more; output clipped to 0–1.
  Patcher routes parameter connections between plug-ins `[FL-plug]`.
- *How it combines.* Each source emits a value shaped inside the source (Base, Min/Max,
  formula). No page read describes an offset applied at the target `[FL-int, FL-plug]`.
- *Per voice.* Only VFX Envelope is described as per voice `[FL-int]`.
- *Controllers.* Hardware CC reaches parameters through links; recorded movements become
  event data `[FL-link, FL-event]`.

## 4. Logic Pro

Current Mac guide; its version picker lists 13.0 first.

**Track automation.**

- Every track has volume and pan curves; plug-in parameters can be added `[LP-auto]`. Track
  automation stays put when regions move `[LP-regtrk]`.
- *Modes* `[LP-modes]`. Read plays automation and blocks control changes. Touch writes while
  held, then follows the curve. Latch keeps the new value after release. Write erases as the
  playhead passes. Trim offsets existing Volume, Pan or Send automation by the fader's
  movement, with Touch or Latch. Relative writes a second curve that offsets the main one,
  for Volume, Pan and Send only; both stay editable, and consolidating them leaves playback
  unchanged. Off exists too (named in the key commands).
- Writing happens only during playback or recording `[LP-auto]`.
- *Data.* Points; Option-drag gives stepped or curved segments `[LP-auto]`.
- *Time resolution.* A Sample Accurate Automation setting: Off, Volume/Pan/Sends, or those
  plus plug-in parameters. Off is less precise; not every Audio Unit supports it
  `[LP-audio]`.

**Region automation.**

- Lives in the region, moves and copies with it, and is lost on re-recording. Suited to
  instrument parameters; on instrument tracks it can carry MIDI data for single notes
  `[LP-regtrk]`.
- It replaced MIDI Draw; old MIDI Draw data loads as region automation. The Piano Roll's
  Automation/MIDI area shows track automation, region automation or MIDI controller data
  `[LP-regtrk]`.
- Mix > Convert Automation converts between track and region automation `[LP-regtrk]`.
- A track can hold both kinds `[LP-regtrk]`; which wins on one parameter is not stated.
- Region automation is recorded into regions even in Read mode, by default `[LP-modes]`.
- CC in regions are MIDI events: cutting a region can insert CC, aftertouch or pitch bend
  events at the cut `[LP-auto]`.

**Modulator MIDI FX and other modulation.**

- A MIDI FX plug-in with one LFO and one Delay/Attack/Hold/Release envelope. Each outputs a
  CC, aftertouch, pitch bend, or a learned plug-in parameter in the same channel strip.
  Output Level and Offset scale and shift it; a steps setting gives sample-and-hold steps;
  Free, Single and Multi trigger modes respond to note-ons `[LP-modul]`.
- It emits one stream, not one per voice. How the output combines with the target or its
  automation is not stated `[LP-modul]`.
- Logic's instruments (ES2, Alchemy, Sampler, Retro Synth, Sculpture) have their own
  modulation routers; their pages exist but I did not read them.
- MPE uses MIDI Mono mode: each note and its controllers on their own channel, up to 15
  notes `[LP-mpe]`.

## 5. REAPER

The User Guide was not read (see Sources). Claims rest on the API docs and the changelog,
so this section is thinner.

**Envelopes.**

- *Where.* Track envelopes, take envelopes, and automation items. Take FX automation and
  parameter modulation exist since 5.0 `[RP-new]`.
- *Automation items* (since 5.50) hold portions of an envelope; they can be pooled, looped
  and play at their own rate. Each instance has a baseline (0–1) and an amplitude (−1 to 1)
  `[RP-api, RP-new]`. Items mask the underlying envelope; overlapping items all affect
  playback; since 7.06 a per-FX-envelope option sets how overlaps combine `[RP-new]`.
- *Data.* Each point has a shape and a tension `[RP-api]`.
- *Modes.* Track mode values: trim/off, read, touch, write, latch `[RP-api]`. "Automation
  off" was renamed trim/read in 1.810; Latch Preview arrived in 5.22 `[RP-new]`. I did not
  reach the guide's definitions.
- *Time resolution.* Sample-accurate for plug-ins that support it: VST3 and JSFX since 5.0,
  ReaControlMIDI since 5.75, ReaEQ and wet/dry since 7.70. Since 7.16 a preference sets the
  automation rate for interpolation with such plug-ins. Version 0.61 sent one value per
  block `[RP-new]`.

**Parameter modulation and MIDI link.** Settings live on each FX parameter `[RP-api]`:
global (active, baseline, visible); LFO (shape, speed, strength, direction, phase, tempo
sync, free-running); audio control signal (strength, direction, attack, release, dB range,
channel); link (scale, offset, and a source that is another FX parameter or a MIDI
message). History: LFO and audio control since 2.4; parameter linking since 3.35; track MIDI
events as a source since 5.11. Since 7.0, modulation inside an FX container uses the
parent's modulation or automation as its baseline `[RP-new]`.

- *With an envelope on the same parameter.* Not confirmed from a primary text; the
  container entry is the closest statement.
- *Saved or shown.* Saved with track templates and FX chains; the envelope control panel
  shows when it is active (both 3.06). The API exposes an envelope context for a parameter
  that has modulation but no points (6.71) `[RP-new]`. It is not written as an envelope.
- *Per voice.* Nothing suggests it.
- *MIDI learn* per parameter has absolute and relative modes and soft takeover `[RP-api]`.

**CC in MIDI items.** Since 6.0 the MIDI editor draws CC lanes as linear or curved
envelopes like track envelopes; a CC64 lane exists since 6.01 `[RP-new]`. Each CC event
stores a shape: linear, slow start/end, fast start, fast end or bezier `[RP-api]`.
ReaControlMIDI exposes controller values as automatable parameters, so an envelope can
produce CC `[RP-new 3.12, 4.30]`.

## 6. Cubase

Cubase Pro 15.0 help; its New Features list runs to 15.0.20 `[CB-mods]`.

**Automation.**

- *Where.* Automation tracks under each track `[CB-cc]`.
- *Modes.* One global mode: Touch, Auto-Latch or Cross-Over. All write as soon as a control
  is touched during playback with Write on; they differ in when writing stops `[CB-modes]`.
- *Trim.* A separate trim curve offsets the kept original, for channel volume and cue send
  level only. The Trim page notes bezier curve support `[CB-modes]`.
- *Moving a control in read-only mode; time resolution.* Not described in the pages read.

**Controllers in parts versus automation lanes.**

- A controller is either part data (a MIDI part's controller lane) or automation-track
  data `[CB-cc]`.
- The CC Automation Setup dialog sets, globally and per controller, where new controller
  data is recorded and the playback merge mode. "Record Destination on conflict" picks MIDI
  part or automation track when both Record and Write Automation are on `[CB-cc]`. Older help
  (Cubase AI 10) tied the destination to the track's Read Automation state `[CB-old]`; the
  15.0 pages read do not repeat that rule.
- *Merge modes* `[CB-cc]`: Replace 1 (part data wins inside the part); Replace 2 (part data
  starts at its first event and holds afterwards); Average (the mean); Modulation (the track
  curve scales the part data up or down). They apply only to controllers recordable both
  ways.
- Extract MIDI Automation moves continuous controllers to automation tracks; aftertouch,
  pitch bend and SysEx cannot be converted `[CB-old]`.

**Modulators.**

- In the 14.0 help; 15.0 added Random, Attack Decay, Morph LFO, Wavefold LFO, Crossfader
  and Sample & Hold. Others: LFO, Envelope Follower, Step Modulator, Shaper, Macro Knob,
  ModScripter `[CB-mods]`.
- *Where.* The lower zone's Modulators tab, up to 8 per track; audio-related tracks only;
  only parameters on the same track. Targets: instrument and effect parameters, channel
  settings, MixConsole parameters, other modulators `[CB-mods]`.
- *Connection.* A depth and a polarity: unipolar 0 to +1, bipolar −1 to +1 `[CB-mods14]`.
  Whether this acts around the set or automated value is not stated.
- *Saved or recorded.* Output cannot be written as automation, so it cannot be exported
  (the manual cites Dolby Atmos) `[CB-mods]`. A modulator's own parameters can be
  automated: its panel has Read and Write buttons; the LFO names Hold and Retrigger as
  automatable `[CB-mods14, CB-mods]`.
- *Per voice.* Not stated. The LFO can retrigger from MIDI notes `[CB-mods]`.

## 7. Studio One (Fender Studio Pro)

The Studio One manual address now redirects to the Fender Studio Pro manual, version 8.2,
which does not mention the old name.

- *Where.* Track automation curves on audio and instrument tracks; Automation Tracks that
  hold curves for any track or plug-in; and Part automation `[FS-auto]`.
- *Modes.* Auto Off, Read, Touch, Latch, Write and Trim. Trim adds a volume trim curve that
  merges with volume automation, manually or automatically `[FS-auto]`.
- *Data.* Points with a bend per segment. Paint shapes: freehand, line, parabola, square,
  triangle, saw, sine. Transform and Range tools rescale or move selections `[FS-auto]`.
- *Part automation.* Stored in instrument parts and moves with them. Targets the connected
  instrument's parameters; default lanes are Velocity, Modulation, Pitch Bend and
  Aftertouch; values show as percent, MIDI or MIDI 2.0. It has no modes; recording may
  overwrite it at any time `[FS-part]`. Precedence against track automation is not stated.
- *Modulation.* The pages read show no general modulator for parameters. Multi Instruments
  have Macro Controls, knobs mapped to plug-in controls `[FS-part]`. Secondary: Fender's
  feedback forum has user requests for a mappable LFO, which suggests none exists.

## 8. Plugin standards

### VST3

- *Parameters.* A 32-bit ID and a normalized double, 0 to 1. Flags include `kCanAutomate`,
  `kIsReadOnly`, `kIsHidden`, `kIsBypass` `[VST3-param, VST3-hdr]`.
- *Transport.* `IParameterChanges` holds one `IParamValueQueue` per changed parameter, each a
  sorted list of (sample offset, value) points; a parameter appears once `[VST3-param]`. The
  host implements both, and they are mandatory `[VST3-hdr]`.
- *Interpolation* `[VST3-hdr]`. The host approximates curves by straight segments; each point
  ends a segment begun at the previous point. A point at offset 0 may be omitted. A flat
  stretch is one point, then empty queues. A continuing slope sends the block's last value,
  read as position −1 in the next block. A jump is two points on adjacent samples.
- The host must allow sample-accurate reconstruction `[VST3-param]`.
- *Gestures.* `beginEdit`, `performEdit`, `endEdit` bracket user edits; the host records from
  them. No automated parameter may change another `[VST3-param]`.
- *MIDI CC.* Not delivered as events. CC, channel pressure and pitch bend become parameters
  via `IMidiMapping`, which the edit controller implements and the host queries per bus,
  channel and controller `[VST3-hdr, VST3-midi]`. 3.8.0 adds `IMidiMapping2` and
  `IMidiLearn2` for MIDI 2.0 and moves to the MIT licence `[VST3-midi]`.
- *Modulation.* None apart from automation in the headers and pages read.
- *Note Expression.* Per-note values by note ID: volume, pan, tuning, vibrato, expression,
  brightness, text, phoneme, custom; normalized. Type flags: bipolar, one-shot, absolute (as
  opposed to an offset), associated parameter ID `[VST3-hdr]`. MPE and MIDI 2.0 per-note
  controllers map onto it; the host translates `[VST3-midi]`.

### CLAP (1.2.11)

- *Two events.* `CLAP_EVENT_PARAM_VALUE` sets a value; `CLAP_EVENT_PARAM_MOD` sets a
  modulation amount. The heard value is stated as `param_value + param_mod` `[CLAP]`.
- *Targeting.* Both carry port, channel, key and note ID, each set or −1 as a wildcard
  `[CLAP]`.
- *Mono and poly together.* A voice with both a global and a polyphonic value or modulation
  uses only the polyphonic one, which already includes the monophonic part `[CLAP]`.
- *Flags.* `IS_AUTOMATABLE` and `IS_MODULATABLE`, each with per note ID, key, channel and port
  variants `[CLAP]`.
- *Saved or recorded.* Hosts should store automation as plain values and modulation amounts
  as plain-value deltas. A plug-in can ask the host to clear a parameter's automations or
  modulations `[CLAP]`. Whether hosts record modulation is not addressed.
- *Gestures.* Begin and end events are optional but help recording and override. A change
  caused by MIDI CC carries `CLAP_EVENT_DONT_RECORD`, so the host records the CC, not both
  `[CLAP]`.
- *Timing.* Events carry a sample offset. I found no interpolation rule for parameter events.
- *Indication.* The host can tell the plug-in a parameter's automation is absent, present,
  playing, recording or overridden `[CLAP param-indication.h]`.
- *Note expressions.* Sample-accurate statements of value, not cumulative, acting as offsets
  from the voice default; tuning is relative semitones `[CLAP]`.
- *MIDI.* Raw MIDI events exist. A plug-in's own CC mapping reports value events flagged not
  to record `[CLAP params.h scenario V]`.

### Audio Unit (v2 and v3)

- *v2.* `AudioUnitScheduleParameters` takes immediate events (a value at a buffer offset) or
  ramped events (linear over N samples, start to end value), for the current render call;
  a ramp is rescheduled each render while it lasts `[AU-doc]`.
- *v3.* `AUParameterEvent` carries a sample time, a ramp length in frames (0 = immediate), an
  address and a value (the ramp's end value). `scheduleParameterBlock` is bridged to the v2
  call; a non-rampable parameter ignores a nonzero ramp `[AU-doc]`.
- *Gestures.* `AUParameterAutomationEventType` has value, touch and release cases, without
  further text `[AU-doc]`.
- *MIDI.* Render events include MIDI and SysEx, so controllers reach an AU as MIDI `[AU-doc]`.
- *Modulation.* None found.

## 9. VCV Rack (modular reference)

- *Rate.* `process()` runs once per audio frame, and each cable adds one sample of delay
  `[VCV-man]`. So CV is read at audio rate; no single sentence says so.
- *Levels.* Audio ±5 V; CV 0–10 V or ±5 V; pitch 1 V per octave `[VCV-man]`.
- *Knob plus CV.* The tutorial adds the knob value to the input voltage `[VCV-man]`. In the
  Fundamental modules a knob sets the base and a CV scaled by an attenuverter is added (VCO
  FM, VCF cutoff, Delay time); 8vert scales inputs from −1 to 1; VCA's CV sets gain directly
  `[VCV-free]`.
- *Per voice.* A cable carries up to 16 channels; the primary input's channel count sets the
  engines, and a mono secondary input is copied to all `[VCV-man]`.
- *Controllers.* MIDI-CV outputs pitch, gate, velocity, aftertouch, pitch wheel and mod
  wheel; MIDI-CC turns each CC into 0–10 V; MIDI-Map binds a CC directly to a knob. Sustain
  is not mentioned `[VCV-man]`.
- *Automation.* Not covered by the pages read.

## 10. SoundFont 2.04 modulators

Modulators arrived in revision 2.01 (1997); 2.04 (2002) added 24-bit samples `[SF2 0.1]`.

- *What a modulator is.* A record of primary source, destination generator, amount, amount
  source and transform `[SF2 8.2–8.3]`. The destination is the generator value plus the sum
  of modulators, each contributing Transform(amount × Map(primary) × Map(secondary))
  `[SF2 9.5.1]`.
- *Sources.* Mapped to 0..1 or −1..1 by polarity, direction and type (linear, concave,
  convex, switch) `[SF2 8.2.2–8.2.4]`. The general palette: velocity, key number, poly
  pressure, channel pressure, pitch wheel, pitch wheel sensitivity, link. Any MIDI CC is
  allowed except 0, 6, 32, 38, 98–101 and 120–127; 33–63 are kept for LSBs `[SF2 8.2.1]`.
  MIDI values are to be translated into the model, which also allows sources such as a
  software LFO `[SF2 9.5.1]`.
- *Units and hierarchy.* Amounts are in perceptually additive units. An identical modulator
  (same source, destination, amount source, transform) at instrument level replaces a
  default or global one; at preset level it adds `[SF2 9.5.1]`. Generators are absolute at
  instrument level and relative at preset level `[SF2 8.5]`.
- *Per voice.* Velocity and key come from the note-on that started the sound; CCs and channel
  pressure are channel-wide `[SF2 8.2.1]`.
- *Default modulators (§8.4)*, implicit at instrument level; a file must supersede or negate
  them to remove them `[SF2 8.4]`:
  1. velocity → initial attenuation, 960 cB, concave, inverted;
  2. velocity → filter cutoff, −2400 cents;
  3. channel pressure → vibrato LFO pitch depth, 50 cents;
  4. CC1 → vibrato LFO pitch depth, 50 cents;
  5. CC7 → initial attenuation, 960 cB, concave;
  6. CC10 → pan, 1000 tenths of a percent (the record names initial attenuation as the
     destination while the text describes pan; it looks like an erratum);
  7. CC11 → initial attenuation, 960 cB, concave;
  8. CC91 → reverb send, 200 tenths of a percent;
  9. CC93 → chorus send, 200 tenths of a percent;
  10. pitch wheel → initial pitch, 12700 cents, scaled by pitch wheel sensitivity.
- *Sustain is not a modulator.* §9.2 lists MIDI functions whose response comes from the MIDI
  specification, outside SoundFont, and says they may not be modulator sources. CC64 sustain
  is on at 64 or above: notes in the key-on state stay on, their key-offs are stored, and
  the stored key-offs run when sustain goes off. CC66 soft changes new notes (typically
  attenuation and cutoff); CC67 sostenuto holds only notes already down; CC120, 121 and 123
  cover sound-off, reset and notes-off `[SF2 9.2]`. So sustain is a rule about note
  lifetime, not a value added to a generator. §8.2.1's illegal-source list omits 64–67,
  which conflicts with §9.2.

---

## Comparison

| Product | Where automation lives | Absolute or relative | Where modulation lives | Modulation vs automation | Per voice | Controllers vs automation |
|---|---|---|---|---|---|---|
| Ableton Live 12 | Arrangement track lanes; Session clips | Absolute; clip modulation envelopes relative | Clip modulation envelopes; M4L modulator devices; instrument matrices | Clip modulation and M4L Modulation act relative to the value; M4L Remote Control replaces it | M4L: no; instrument matrices and MPE: per note | CC as MIDI Ctrl clip envelopes (MIDI data), separate from automation |
| Bitwig 5.3 / 6.0 | Track lanes; clip automation; automation clips (6.0) | Track absolute; clip automation absolute, additive or multiplicative | Modulator slots on devices, tracks, master | Amount relative to current value; order with automation not stated | Yes: poly modulators, voice stacking, CLAP poly mod | CC as MIDI lanes in automation; MIDI and Expressions modulators as sources |
| FL Studio | Automation clips (own clip type); event data in patterns | Not stated; values 0–1 | Internal controllers (Peak, Formula, Envelope, …) linked to targets | Source emits the value; no target offset documented; clip LFO adds or multiplies | Only VFX Envelope | Hardware CC linked to controls; recorded as event data |
| Logic Pro | Track lanes; region automation | Absolute; Trim and Relative for volume, pan, sends | Modulator MIDI FX; instrument routers | Modulator emits a CC or parameter value; combination not stated | No (Modulator); MPE per channel | CC live in regions as region automation (ex MIDI Draw) |
| REAPER | Track and take envelopes; automation items | Absolute; items have baseline and amplitude | On each FX parameter (LFO, audio signal, link) | Baseline plus modulation; envelope interplay unconfirmed | No sign | CC lanes in MIDI items; MIDI link can drive parameters |
| Cubase 15 | Automation tracks | Absolute; Trim for volume and cue sends | Track modulators (lower zone), in 14.0 and 15.0 help | Depth and polarity per connection; base not stated; output never becomes automation | Not stated | CC as part data or automation track; merge modes incl. "Modulation" |
| Studio One / Fender Studio Pro 8.2 | Track curves; Automation Tracks; Part automation | Absolute; Trim for volume | None found (Macro Controls only) | n/a | n/a | Part automation lanes for Modulation, Pitch Bend, Aftertouch |
| VST3 | Host side; sent as point queues | Absolute normalized | None in the API | n/a | Note expression per note, not parameters | CC, pressure, pitch bend mapped to parameters via IMidiMapping |
| CLAP 1.2 | Host side; sent as value events | Absolute plain values | Host modulators sent as PARAM_MOD | Heard value = value + mod | Yes: per note ID, key, channel, port | Raw MIDI, or plug-in CC mapping flagged don't-record |
| Audio Unit | Host side; immediate or ramped events | Absolute | None found | n/a | No | MIDI events reach the plug-in |
| VCV Rack | Not in pages read | Knob absolute | Any module output, via cable | Knob + attenuverted CV, summed | Yes: up to 16 channels per cable | MIDI-CC to CV; MIDI-Map to knobs |
| SoundFont 2.04 | n/a (instrument file) | Generators: instrument absolute, preset relative | Modulator records in the file | Generator + sum of modulators | Yes; sources per note or per channel | CCs are modulator sources; sustain is a note-lifetime rule |

## The design axes

Independent choices, and where each product sits.

1. **Modulation as an offset on top of the value, or a replacement for it.**
   - Offset or scale on top: Live clip modulation and M4L Modulation mode; Bitwig
     modulators and additive/multiplicative clip automation; Logic Relative and Trim;
     Cubase Trim and the CC merge mode "Modulation"; Studio One Trim; CLAP; VCV Rack;
     SoundFont; the LFO in an FL automation clip.
   - Replacement: Live M4L Remote Control; automation itself in every DAW; FL linked
     controllers, as far as documented; Logic's Modulator, which emits a CC or a value.
   - Not settled by the sources: REAPER envelope against parameter modulation; the base
     value of Cubase modulators.
2. **Where the modulator lives.**
   - Inside the target instrument: Live's Wavetable, Drift and Meld; Logic's instrument
     routers; SoundFont modulators.
   - A separate unit mapped onto the parameter: Live M4L modulators, Bitwig modulators, FL
     internal controllers, Logic Modulator, Cubase modulators, VCV modules via cables.
   - Attached to the parameter itself: REAPER parameter modulation; Live clip modulation
     envelopes; Bitwig relative clip automation.
   - In the plug-in boundary: only CLAP has a modulation event; VST3 and AU have none.
3. **Control rate or audio rate.**
   - Sample rate or sample-accurate, documented: Bitwig modulators, VCV Rack, REAPER (for
     supporting plug-ins), CLAP event offsets, VST3 reconstruction, AU ramps, Logic
     (optional setting).
   - Grid-based: FL event data at the project PPQ.
   - Not documented: Live, FL controllers, Cubase, Studio One.
4. **Per voice or per track.**
   - Per voice: Bitwig poly modulators and voice stacking; CLAP per-note targeting; VCV
     polyphonic cables; SoundFont; instrument-internal matrices; FL VFX Envelope.
   - Per note, but not as parameter modulation: VST3 note expression, Live MPE, Bitwig and
     CLAP note expressions.
   - Per track or device: Live M4L modulators, Logic Modulator, REAPER parameter modulation,
     FL controllers, VST3 and AU parameters; Cubase not stated.
5. **Whether controllers in clips are automation.**
   - Automation data: Cubase (when routed to the automation track), Logic region
     automation, Studio One part automation, Bitwig MIDI lanes, FL event data via links.
   - MIDI data beside automation: Live MIDI Ctrl envelopes, REAPER CC lanes, Cubase part
     data. Cubase alone documents how both stores combine (merge modes).
   - Mapped by the host onto parameters: VST3 `IMidiMapping`, FL links, VCV MIDI-Map,
     REAPER MIDI link and learn.
   - Modulation sources: Bitwig MIDI and Expressions modulators, VCV MIDI-CC and MIDI-CV,
     SoundFont modulators, Live instruments' MIDI tabs.
   - Note-lifetime rules: SoundFont sustain and sostenuto.
6. **Whether modulation is saved, recorded or drawn.**
   - Drawn data in the project: Live clip modulation envelopes, Bitwig relative
     automation, Logic Relative curves, Cubase and Studio One trim curves.
   - Routing saved, output never recorded: Cubase (stated), REAPER (saved with chains and
     templates), CLAP (hosts store amounts as deltas).
   - Not stated: Bitwig modulator output, Live M4L output.
7. **What touching an automated control does.** Live overrides until re-enabled; Bitwig
   overrides until restored; Logic, Cubase and Studio One decide by write mode, and Logic's
   Read blocks the change; CLAP lets a host tell the plug-in it is being overridden.

## Points that stayed uncertain

- **REAPER.** The User Guide (28 MB PDF) was over the fetch limit and was not downloaded.
  Unconfirmed: whether an envelope sets a parameter's modulation baseline; what Trim/Read
  and Latch Preview do; how take and track envelopes combine.
- **Live.** How Arrangement automation meets an M4L modulator in Modulation mode; whether
  clip modulation envelopes can be recorded from performance; M4L update rate; automation
  time resolution.
- **Bitwig.** Whether absolute, additive and multiplicative clip automation survive in 6.x
  (the 6.0 notes are silent; the guide says 5.3); the order of modulators and automation;
  whether modulator output can be recorded.
- **FL Studio.** Whether a linked controller replaces or adds to the target; what moving an
  automated control does; precedence between clips and event data on one control. No
  plug-in named "Fruity LFO" was found. The manual states no version.
- **Logic Pro.** Which wins when track and region automation target one parameter; how the
  Modulator's output combines with automation. Instrument modulation routers not read.
- **Cubase.** Whether modulators act around the set or automated value; per-voice
  behaviour; read-only behaviour. The Read Automation rule for CC destination comes from
  Cubase AI 10 help, and the Extract MIDI Automation limits from 10.5 help. Whether
  modulators first shipped in 14: the 13.0 help page redirected to a PDF I did not read.
- **Studio One.** Absence of modulation rests on the pages read and a secondary forum.
- **VST3.** "No modulation concept" means none in the headers and pages read; no sentence
  says so.
- **CLAP.** The headers do not say whether hosts record modulation. The unit of the
  `PARAM_MOD` amount is implied (plain-value delta) by host advice, not stated on the event.
  No interpolation rule for parameter events was found.
- **Audio Unit.** Read through Apple's docs pages, not the SDK headers. The gesture enum has
  no prose. No modulation concept found.
- **VCV Rack.** Audio-rate CV is inferred from per-sample `process()` and cable delay.
- **SoundFont.** The copy read is hosted by polyphone.io, not E-mu. §8.4.6 names the wrong
  destination for CC10. §8.2.1 and §9.2 disagree on whether CC64–67 may be sources.
- **Not covered:** Max/MSP and Reaktor.
