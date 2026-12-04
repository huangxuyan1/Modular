# 05: Mixer nodes

**What to build:** the small primitives a track's strip is made of. See the [spec](../spec.md): "The
mixer". No DAW word is needed here: these are nodes-layer primitives.

**App author.** I can wire a value source into a gain, a pan node and a gate, feed
several flags into a node that says whether any is set, and read a level meter between
blocks.

**Blocked by:** None (can start immediately).

**Status:** done

**Behaviour**

- [x] A value source: one value output holding a number set between blocks, written every
      block.
- [x] The gain node smooths a change of its gain over a few milliseconds, defined in time,
      so the result does not depend on the block size. A render starts at its value with
      no ramp. Existing renders through a constant gain are unchanged.
- [x] A pan node: stereo in, stereo out, a balance from full left to full right on a value
      input, smoothed like the gain.
- [x] The pieces of the gate: a node whose output says whether any of its value inputs is
      set, with variable arity as the mix node has; and a node that works out "sounds"
      from mute, solo and any-solo and feeds a gain.
- [x] A level meter: audio through unchanged, and the peak since it was last read,
      readable between blocks.
- [x] Each has a codec: round trip and every malformed-content refusal.

**Proof**

- [x] Node tests: gain and pan by samples; the smoothing identical at four block sizes
      with odd or prime change frames; the gate's truth table by samples; the any-set node
      at several arities; the meter's peak.
- [x] The milestone, grouped and nested renders and the existing node tests are unchanged.
- [x] `docs/node-io.md` and `docs/graph-persistence.md` describe the new nodes and codecs.

## Comments

**2026-12-04 — implemented.** Branch `claude/gui-05-mixer-nodes-60ddab`, cut from
`origin/main` at `de7eaed`.

Node-level decisions, made here as the ticket delegates them:

- *The value source is `ConstFloatNode`.* It already writes its value every block and
  has a codec in `primitiveCodecs()`; a second node would do the same job. Its comment
  no longer says it is editable only without an Engine: it may be set between two
  blocks while one runs, never beside `process()`, as the spec's "Editing while
  playing" rule says. Its setter still refuses a non-finite value.
- *Smoothing* is a straight line over 5 ms, counted in time (240 frames at 48 kHz),
  moved one frame at a time (`nodes/include/modular/nodes/ValueRamp.h`), shared by the
  gain and the pan node. A change mid-ramp starts a full ramp from where the last one
  reached. Each `prepare()` starts at the input's value with no ramp; at rest the node
  multiplies by the value itself, so constant-gain renders are bit-identical. A value
  that is not finite, or the first change away from one, is taken at once.
  Value inputs are latched per block, so a change lands on a block boundary; block-size
  invariance holds for changes on the same frames, which is what the tests pin. A
  frame-accurate automation lane later would need a kernel change to value wires.
- *Pan* is a linear stereo balance: left of centre the right channel falls to silence
  and the left passes untouched, and the reverse; the centre is bit-for-bit
  pass-through. Out of range is held at the ends; a non-number is the centre.
- *Flags*: set means a value of at least 0.5 (`flagIsSet`); the flag nodes write 1 or 0.
- *Any-set arity* follows the event merge rather than `MixNode`'s `configure()`:
  inputs all named `in`, `appendInput()`, any input removable unless wired, zero
  allowed. A track's solo input comes and goes from the middle, which `configure()`
  cannot do; the ticket's "as the mix node has" is read as "variable arity".
- *The gate* is `MuteSoloGateNode`: `sounds = !mute && (!anySolo || solo)`, unwired it
  sounds, and it feeds a gain so a mute is a 5 ms fade.
- *The meter* is `LevelMeterNode(channels)`: audio through, `takePeak()` returns the
  largest magnitude on any channel since the last call and resets; each `prepare()`
  starts it at zero, and it is never saved.
- *Codecs* are behind a new `mixerCodecs()`, outside `primitiveCodecs()` for the
  soundfont codec's reason: `modular.pan/1`, `modular.any-set/1`,
  `modular.mute-solo-gate/1` (all empty) and `modular.level-meter/1` (channel count).
  `modular.gain/1` and `modular.const-float/1` are unchanged.

Proof: `tests/test_mixer_nodes.cpp` (`mixer_node_tests`, 27 cases): gain and pan by
samples; ramp length in time at 48 and 96 kHz; mid-ramp retargeting; smoothing identical
at block sizes 1, 7, 64 and 509 with change frames 97, 211, 1009, 1013 and 2003; a fresh
Engine starts with no ramp; the gate's truth table; any-set at arities 0, 1, 2 and 5 with
append and middle removal; the meter's peak and pass-through; each codec's round trip,
playback after reopen, malformed settings and content, every port retyped, derived types
and wrong port sets on Save. Red first: against port-only stubs the gain-smoothing and
pan cases failed; the non-finite ramp case failed (NaN) before its fix.

**2026-12-04 — review.** `/code-review` ran on both axes over `git diff origin/main...HEAD`
at `3b17f7d`.

- Standards: no hard violation. Fixed: a ramp to or from a non-finite gain gave NaN for
  5 ms (now taken at once, with a test); `isSet` renamed `flagIsSet`; the mixer codecs
  no longer capture a local into a static table. Kept: `PortType::value(subtype::Float)`
  repeated in `MixerNodes.h` and the gain's frame-outer loop, both small.
- Spec: nothing missing. Recorded above: any-set follows the event merge's arity, the
  flag threshold, the pan's clamp, and block-latched value inputs. The existing render
  tests are covered by the full suite below.


**2026-12-04 — checks.** At the review fixes: `scripts/build_windows.ps1` full suite,
21/21 in Debug and 21/21 in Release, desktop tests included. One earlier Debug run failed
`soundfont_extract` once while five other sessions were building; it passed alone on
rerun and in both final runs. `check_docs.py`, `check_line_length.py`,
`check_public_content.py` and `git diff --check` pass.
