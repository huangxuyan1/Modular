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

**Status:** done

**Behaviour** (decided by the hub; the user may revise)

- [x] The soundfont node does not change. The soundfont-node spec says "Level is a gain
      node's job", and the web build and midishare depend on the node's sound as it is.
- [x] `soundFontInstrument` adds a level stage inside the instrument supernode: a gain
      node after the soundfont node, its gain fed by a value source.
- [x] Its value is set when the sound is chosen (`track add`, `track sound`), from the
      chosen preset: the preset's loudest note at velocity 127 should peak near −6 dBFS.
      It is computed from the preset's zones (sample peak, `initialAttenuation`, the
      default modulators at velocity 127 with CC7 at 100), never by rendering. It is
      deterministic and cheap, and per preset.
- [x] Middle C at velocity 100 is about −10 dBFS, and the two files are within about
      3 dB of each other.
- [x] An audition sounds at the level its track plays at.
- [x] The track fader's range stays −inf to +6 dB, and 0 dB is the instrument's normal
      level.
- [x] An instrument saved without the level opens and plays as it was. Choosing its sound
      again gives it the level. The rules and problems (ADR-0006) and Save/Open accept
      both shapes.
- [x] No limiter. The bounce peak of a dense passage on several tracks is reported, to
      show the headroom.

**Proof**

- [x] Tests of the level computation on the test soundfonts in `tests/SoundFontTestFiles.h`.
- [x] The instrument's shape, before and after `track sound`.
- [x] Save, Open and the same bytes.
- [x] Golden bounces updated where the level changes them, each listed in the PR. No
      DAW bounce is stored as golden bytes; two tests that compared an old project's
      bounce with the same song made today now set today's level stages to a gain of 1
      first (`test_daw_mixer.cpp`, `test_daw_transport.cpp`), and the instrument's node
      count in `test_daw_session.cpp` is 5.
- [x] `docs/daw.md`'s instrument shape, and `docs/daw-gui.md` if anything visible changes.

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
  between MSVC's Debug and Release and Emscripten, all but never reaches the saved
  project or a bounce: only a level within that last place of a twentieth of a
  decibel could round apart. The value source holds the gain of that rounded level
  (`soundFontGain`), as `track volume`'s source does (`gainOf`, now shared by both).
  The node's portable maths (`nodes/src/SoundFontMaths.h`) is private to the node, so
  the app does not use it.
- **At most +40 dB** (`kMostLevel`), so a preset of near-silent samples is not raised
  into noise. In both files only SGM's 0:121 (breath noise) reaches it. A preset that
  sounds nothing at velocity 127 keeps 0 dB. A preset louder than -6 dBFS is turned
  down: FluidR3's quietest level is -8.2 dB (0:83), SGM's -4.9 dB (128:56).
- **When it is found.** `track add` finds it inside the template, which runs apart from
  the project; `track sound` finds it in the command's first part, before the project
  changes, so while playing only the exchange falls between two blocks (ADR-0011).
  `track sound` to a preset the file lacks is now refused there, with the same error
  text, rather than inside the batch.
- **Where it lives.** `soundFontLevel` and `soundFontGain` in
  `apps/daw/InstrumentLevel.h`. The stage in `Project.cpp`: one `levelStageWith`
  builds it, in `soundFontInstrument` on a plain graph and in `addLevelStage` through
  the workspace's edit calls, and `levelPlaceOf` finds it by its wires alone, read
  upstream from the instrument's audio output as a strip is. The strip's helpers for
  both, `feeder` and the plain and journal edits, moved from `Mixer.cpp` to
  `Wiring.h`. `track sound`'s part is in `setTrackSound` (`Edits.cpp`). The stage's
  nodes are added after the instrument's boundaries, so the instrument's face keeps
  the port ids it had.
- **Old projects are not changed at Open.** Unlike a strip, which the first mixer
  command gives every track, a level stage comes only with `track sound` on that track,
  since adding one changes what is heard. An instrument of any other shape, whose
  soundfont node does not feed its audio output directly, is left without one.
- **An audition** passes its track's gain to `renderKey` (`instrumentGainOf`: the
  stage's, or 1 without one), so the key sounds as the track plays it; it does not
  find the level again.
- **What an old project shows.** An instrument saved before level stages opens with
  no problem listed, the same views and fader readouts, and the same sound, bounce
  and audition as before, quiet. `track sound` on that track gives it the stage, in
  the command's batch; `undo` takes it back.
- **Nothing visible names the level.** The views, `mixer` and the window show the
  fader's value only; its 0 dB is the instrument's level.

## Delivery record

**Built.** Branch `claude/nice-cannon-ac2950`, from `origin/main` at `f2f35be`.

- *The level* (`apps/daw/InstrumentLevel.{h,cpp}`, plain C++ on `SoundFont`'s public
  zones). `soundFontLevel(font, preset)` in decibels, `soundFontGain` the gain a stage
  holds for it, and the constants `kInstrumentPeak` (-6 dBFS) and `kMostLevel`
  (+40 dB).
- *The stage* (`Project.cpp`). `soundFontInstrument` builds MIDI in, soundfont node,
  level gain and audio out, with the level source on the gain; the bytes form finds
  the gain itself, the parsed form (the audition's) takes one. `levelPlaceOf` and
  `instrumentGainOf` find it by its wires; `addLevelStage` gives an old instrument
  one. `Wiring.h` holds what it shares with the strip.
- *`track sound`* (`Session.cpp`, `Edits.cpp`). The gain is found in the command's
  first part; `setTrackSound` takes it, sets the stage as one setting change or gives
  an instrument made before stages one.
- *The audition* (`Audition.cpp`, `Session.cpp`). `renderKey` takes its track's gain.
- *The mixer* (`Mixer.cpp`). `gainOf`, decibels to a value source's gain, and
  `setValueSource`, a value source's setting change, now shared by the strip's
  controls and the level stage.
- *Docs.* `docs/daw.md`: the instrument's shape, the `track sound` row and a new
  section, "The instrument's level". `docs/daw-gui.md`: the fader's 0 dB.
  `CONTEXT.md`: **Level stage**.

**Measured** (release `daw_cli --script` bounces at 48 kHz, preset 0:0, track volume
0 dB, notes of 2 beats, before on `main` and after on this branch):

| | middle C, velocity 100 | C major chord, velocity 100 | middle C, velocity 127 |
|---|---|---|---|
| `FluidR3_GM.sf2` level +12.2 dB (peak) | -22.8 → **-10.6** dBFS | -16.8 → -4.6 dBFS | -18.5 → -6.3 dBFS |
| `FluidR3_GM.sf2` (RMS) | -38.6 → -26.4 dBFS | | |
| `SGM-V2.01.sf2` level +23.4 dB (peak) | -34.8 → **-11.4** dBFS | -29.2 → -5.8 dBFS | -30.4 → -7.0 dBFS |

Middle C at velocity 100 lands 0.8 dB apart on the two files. Every preset of both
files: FluidR3's 188 levels run from -8.2 to +31.9 dB, SGM's 173 from -4.9 to +40.0
(0:121 at the cap); the slowest preset takes 4 ms on FluidR3 and 8 ms on SGM, Release.

**Headroom, no limiter** (bounce peak, two bars):

| passage | `FluidR3_GM.sf2` | `SGM-V2.01.sf2` |
|---|---|---|
| typical: piano triads and bass at velocity 100, strings at 90, drums (kick, snare, hat) | -5.6 → -1.0 dBFS, nothing clipped | -7.9 → -2.8 dBFS, nothing clipped |
| dense: five-note piano chords at 110, strings, brass, bass at 120, drums at 127 | 0 dBFS → 0 dBFS, 18 → 381 samples clipped | 0 dBFS → 0 dBFS, 22 → 73 samples clipped |

The levels in these passages: piano +12.2 (FluidR3) and +23.4 dB (SGM); strings -1.8
and +11.2; brass -1.8 and +10.3; bass +1.2 and +3.2; the drum kit -1.8 on both. So
FluidR3's drums, strings and brass come down a little and its piano comes up; on SGM
everything but the drums comes up. A dense song can pass full scale at 0 dB on every
fader, as the dense passage already did on `main`.

**Determinism.** The same five tracks on both files, saved by the Debug and the
Release `daw_cli`, are the same bytes.

**Red and green.** The tests were written first against a stub `soundFontLevel` that
returned 0 dB and a template without a stage: the mixer tests failed 10 test cases (28
assertions), each for the missing level or stage. With the code they pass, and so does
every other suite once the two old-project comparisons set today's stages to 1.

**Checks.** `scripts/build_windows.ps1 -ExcludeDesktop` in Debug and in Release, all
25 headless tests each; `check_docs.py`, `git diff --check`,
`check_public_content.py`, `check_line_length.py origin/main HEAD`. The desktop
graph-editor tests were not run; nothing here touches the graph editor. **Nobody has
listened to it**: the levels above are measured peaks, and how the piano sits against
the other tracks is for the user's ear.

## Review

**2026-12-09, `/code-review`** over `git diff origin/main...HEAD`, Standards and Spec in
parallel sub-agents.

*Standards.* One documented breach, fixed: an `int` key indexed the keys' array, where
`docs/project-foundations.md` asks for `std::size_t`. Judgement calls fixed: the stage
was built twice, once on a plain graph and once through the edit calls, and matched
with its own one-wire helper beside the strip's `feeder`; now one `levelStageWith`
builds it through `PlainEdit` or `JournalEdit` and `levelPlaceOf` reads it upstream
with `feeder`, all three moved from `Mixer.cpp` to `Wiring.h`, and `addLevelStage`
gives an old instrument one. "Level" named both decibels and a gain: the gains are now
`gain` (`instrumentGainOf`, `renderKey`, `setTrackSound`, `soundFontInstrument`), and
`soundFontGain` replaces the two copies of `gainOf(soundFontLevel(...))`.
`LevelPlace::gain`, never read, is gone. `kLoudest` meant two things and is now
`kVelocity` and `kTopValue`; `concave` is `concaveCentibels`. The level clamps every
generator but the cutoff, as the node does. The claim "the same in every build" was
too strong for `std::log10`, `std::pow` and `std::sin`; the header, `docs/daw.md` and
this ticket now say the rounding all but removes the last-place difference. The
glossary's "nothing is measured" was wrong; it now says no rendering is measured.
Declined: moving the zone-gain maths into the soundfont node (the hub kept the node
unchanged; the header now says a change to the node's voice gain is a change here);
`PresetNumber` in place of `bank, program` (the existing signatures' style);
`gainOf` and `setValueSource` living in `Mixer.h` (the mixer owns value sources on
value wires and decibels to gain, which the stage follows).

*Spec.* No missing or wrong behaviour; the level maths and every test expectation
check out against the node's note-on. Fixed: the ticket now says what an old project
shows; the determinism claim (as above); `docs/daw.md` gives the measured -10.6 and
-11.4 dBFS. Recorded as beyond the brief, in "Decided here": the 40 dB cap and 0 dB for
a silent preset, the pan, resonance and zone velocity read beside the hub's inputs,
the shared mixer helpers, and `track sound` refusing a missing preset in its first
part.
