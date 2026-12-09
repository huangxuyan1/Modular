# 28: Soundfont instruments play at a normal level

**What to build:** a level stage inside every soundfont instrument, a gain node after the
soundfont node, set when the sound is chosen so that the preset plays at a normal DAW
level. See the [spec](../spec.md): "The mixer". A finding from the user's by-hand check on
2026-12-09: the soundfont piano was still quiet with the track's fader at its top, +6 dB.

The hub measured release `daw_cli --script` bounces at 48 kHz, preset 0:0, track volume
0 dB, notes of 2 beats:

| | middle C, velocity 100 | C major chord, velocity 100 | middle C, velocity 127 |
|---|---|---|---|
| `FluidR3_GM.sf2` (peak) | −22.8 dBFS | −16.8 dBFS | −18.5 dBFS |
| `FluidR3_GM.sf2` (RMS) | −38.6 dBFS | | |
| `SGM-V2.01.sf2` (peak) | −34.8 dBFS | −29.2 dBFS | −30.4 dBFS |

FluidR3's piano loses 14 dB to its zones' `initialAttenuation` of 140 cB, 4.2 dB to CC7
held at 100 and 4.2 dB to velocity 100. General MIDI banks keep this headroom for 16
channels in one synth; a DAW track is one instrument with its own fader.

**Musician.** A soundfont track plays at a normal level with its fader at 0 dB, and the
fader's range is enough to balance it.

**Blocked by:** none.

**Status:** ready-for-agent

**Behaviour** (decided by the hub; the user may revise)

- [ ] The soundfont node does not change. The soundfont-node spec says "Level is a gain
      node's job", and the web build and midishare depend on the node's sound as it is.
- [ ] `soundFontInstrument` adds a level stage inside the instrument supernode: a gain
      node after the soundfont node, its gain fed by a value source.
- [ ] Its value is set when the sound is chosen (`track add`, `track sound`), from the
      chosen preset: the preset's loudest note at velocity 127 should peak near −6 dBFS.
      It is computed from the preset's zones (sample peak, `initialAttenuation`, the
      default modulators at velocity 127 with CC7 at 100), never by rendering. It is
      deterministic and cheap, and per preset.
- [ ] Middle C at velocity 100 is about −10 dBFS, and the two files are within about
      3 dB of each other.
- [ ] An audition sounds at the level its track plays at.
- [ ] The track fader's range stays −inf to +6 dB, and 0 dB is the instrument's normal
      level.
- [ ] An instrument saved without the level opens and plays as it was. Choosing its sound
      again gives it the level. The rules and problems (ADR-0006) and Save/Open accept
      both shapes.
- [ ] No limiter. The bounce peak of a dense passage on several tracks is reported, to
      show the headroom.

**Proof**

- [ ] Tests of the level computation on the test soundfonts in `tests/SoundFontTestFiles.h`.
- [ ] The instrument's shape, before and after `track sound`.
- [ ] Save, Open and the same bytes.
- [ ] Golden bounces updated where the level changes them, each listed in the PR.
- [ ] `docs/daw.md`'s instrument shape, and `docs/daw-gui.md` if anything visible changes.

## Decided here (app policy)

- **What the level reads, beyond the hub's list.** Besides the sample peak,
  `initialAttenuation` and the default modulators at velocity 127 with CC7 at 100, the
  level reads three more things a note-on of the soundfont node applies to its gain:
  a zone's own `velocity` generator, which the default velocity modulator reads in the
  note's place; the gain at DC its resonance (`initialFilterQ`) costs; and its pan's
  equal-power share of each side, so a centred mono zone counts 3 dB down on each
  side and a stereo pair counts each side's own zone. Every generator is clamped as
  the node clamps it, and the sample peak is read over the points the zone plays
  (`SoundFont::place`), not the whole sample.
- **Zones on one key add, keys do not.** For each key, each side is the sum of the
  peaks of the zones the key plays at velocity 127; the loudest side of the loudest key
  decides. A sum of peaks is an upper bound: layers that do not peak together, such as
  a pad's detuned copies, make the preset play a little lower than -6 dBFS, never
  higher from one note.
- **Not read:** the file's own modulators, the envelopes, the filter's cutoff and the
  LFOs. A file whose own modulators change a note at velocity 127 plays off the
  target by that much. The envelopes peak at full level, so they only make a note
  quieter than the level assumes; a resonant filter or the modulation LFO's volume
  term can make one a little louder.
- **Rounded to a tenth of a decibel**, so a maths library's last place, which differs
  between MSVC's Debug and Release and Emscripten, never reaches the saved project or a
  bounce. The value source holds the gain of that rounded level, as `track volume`'s
  source does (`gainOf`, now shared by both).
- **At most +40 dB** (`kMostLevel`), so a preset of near-silent samples is not raised
  into noise. In both files only SGM's 0:121 (breath noise) reaches it. A preset that
  sounds nothing at velocity 127 keeps 0 dB. A preset louder than -6 dBFS is turned
  down: FluidR3's quietest level is -8.2 dB (0:83), SGM's -4.9 dB (128:56).
- **When it is found.** `track add` finds it inside the template, which runs apart from
  the project; `track sound` finds it in the command's first part, before the project
  changes, so while playing only the exchange falls between two blocks (ADR-0011).
  `track sound` to a preset the file lacks is now refused there, with the same error
  text, rather than inside the batch.
- **Where it lives.** `soundFontLevel` in `apps/daw/InstrumentLevel.h`; the stage in
  `soundFontInstrument` (`Project.cpp`), found by `levelPlaceOf` by its wires alone
  (the gain node the soundfont node alone feeds, feeding the instrument's audio
  output, with a value source on its gain); `track sound`'s part in `setTrackSound`
  (`Edits.cpp`). The stage's nodes are added after the instrument's boundaries, so
  the instrument's face keeps the port ids it had.
- **Old projects are not changed at Open.** Unlike a strip, which the first mixer
  command gives every track, a level stage comes only with `track sound` on that track,
  since adding one changes what is heard. An instrument of any other shape, whose
  soundfont node does not feed its audio output directly, is left without one.
- **An audition** passes its track's gain to `renderKey` (`instrumentLevelOf`: the
  stage's, or 1 without one), so the key sounds as the track plays it; it does not
  find the level again.
- **Nothing visible names the level.** The views, `mixer` and the window show the
  fader's value only; its 0 dB is the instrument's level.
