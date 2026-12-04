# 01: Guard the falsifier and pin version 2

**What to build:** the two guards the rest of the walking skeleton needs before it starts.

**Project owner.** If anyone spells a DAW word such as "track" or "clip" in the workspace,
the build fails, as it already does for the kernel. That is the first of the two checks of
the claim's falsifier in the [spec](../spec.md).

**User.** A graph file written by today's Save is kept in the repository as a fixture, so
that every later version of the file format can be shown to open it.

This is prefactoring: it changes no behaviour.

**Blocked by:** None (can start immediately).

**Status:** done

- [x] A fixture written by the current Save, in `MODULAR_GRAPH 2`, is committed beside the
      version 1 fixture. It was produced by the real Save, not typed by hand, and it holds
      at least two wired nodes with positions.
- [x] A test opens the version 2 fixture and checks every node, port, wire and position
      against literal values, as the version 1 fixture's test does.
- [x] The media-word check covers the workspace as well as the kernel, with the same word
      list.
- [x] The check matches whole words, so "temporary" no longer counts as "tempo". The
      kernel's result is unchanged by this: it still passes, and a planted media word in
      either layer still fails it.
- [x] The check still strips comments before matching, as today.
- [x] The docs that describe the purity check say it covers both layers.
- [x] The full suite passes on Windows, and the web presets' CI job is unaffected.

## Comments

**2026-12-04 — implemented.** Branch `claude/skeleton-01-falsifier-guard-675aa1`, cut from
`origin/main` at `d518526`.

- *Fixture.* `tests/fixtures/graph-version-2.modular` (1,126 bytes) was written by
  `saveGraphFile` at `d518526` from a throwaway authoring test case that was not kept: start
  and stop triggers into a MIDI block, a sine synth, a constant and a mono gain, and a
  two-input mixer whose first input stays unwired; six wires, negative and fractional
  positions, and a deleted node so `NEXT` is above every id. Opening it and saving it again
  with the same code reproduced it byte for byte. The existing `.gitattributes` rule exempts
  it from line-ending conversion; `tests/fixtures/README.md` records its provenance. The
  test does not assert the byte-for-byte round trip, because version 3's writer will change
  what Save writes.
- *Test.* "a graph saved by version 2 opens with its nodes ports wires and positions" checks
  the header, `NEXT`, every node's id and kind, every port's id, name and type, every wire
  and every position against literal values. Red with the fixture moved away, green with it.
- *Purity check.* `scripts/check_kernel_purity.cmake` now globs `kernel/` and `workspace/`
  with the same word list. After stripping comments as before, it drops escape letters
  (`"\ntrack"`), splits code into lowercase words at punctuation, digits and camelCase
  boundaries (`MidiBlock`, `MIDIPort`, `track_count`, `channel2Clip`), and fails on a listed
  word or its plural (`tracks`, `pitches`). `temporary`, the workspace's only hit under the
  old substring rule, now passes; the kernel still passes. The script and CTest names
  (`kernel_purity`) are kept so the roadmap's and older specs' references stay true.
- *Self-test.* New CTest `purity_check` (`tests/test_purity_check.cmake`) runs the real
  script on planted sources in fresh copies of both layers: every listed word alone, in
  identifiers, plurals, strings and after escapes fails and names the file and line;
  `temporary`, `notebook`, `synthesis` and the like pass; words in `//`, inline and
  multi-line block comments pass. It was red against the old script, and red again on the
  escape case before that fix.
- *Docs.* `docs/project-foundations.md`, `docs/windows.md`, `docs/web.md` and
  `docs/graph-persistence.md` say the check covers both layers; graph persistence names the
  version 2 fixture and its test.
- *Known limit.* Whole-word matching lets through other forms the old substring rule
  caught: `tracking`, `clipped`, `synthesizer`, lowercase run-ons such as `midifile`, and
  all-caps run-ons such as `NOTEON`. The spec chose whole words; a stem list would be a
  later decision if one of these ever appears.

**2026-12-04 — review.** `/code-review` ran on both axes over `git diff origin/main...HEAD`
at `fc41982`, with a clean working tree.

- Standards, fixed: two unwrapped lines in `docs/graph-persistence.md` and an awkward
  sentence there; the version 2 test's name now says what it checks; an unescaped `.` in
  the self-test's regex.
- Standards, kept:
  - **possible Mysterious Name:** `kernel_purity` and `check_kernel_purity.cmake` now cover
    the workspace too. Renaming touches the roadmap and older specs that cite them; the
    docs say what they cover.
  - **possible Duplicated Code:** the version 2 test repeats the version 1 test's port and
    wire loops, and the self-test repeats the script's word list. The fixture tests are
    kept side by side as literal records; the self-test's copy is deliberate, so that a
    word dropped from the script fails the self-test.
- Spec: nothing missing and no wrong requirement. Fixed: an escape sequence hid a word
  (`"\ntrack"` passed). Kept and recorded above: other word forms pass, and the plural
  rule and the `purity_check` test go slightly beyond the ticket's wording. The fixture's
  "real Save" provenance rests on the README's record and the byte-for-byte round trip.

**2026-12-04 — checks after the review fixes.** `scripts/build_windows.ps1` passed 13/13
CTest entries in Debug and in Release, `desktop` tests included, with `kernel_purity` and
`purity_check` among them. `python scripts/check_docs.py`: 0 problems. `git diff --check`:
clean. The web preset was not built locally; the new `purity_check` entry is a plain
`cmake -P` script, like `kernel_purity`, and the PR's `web` CI job runs it.
