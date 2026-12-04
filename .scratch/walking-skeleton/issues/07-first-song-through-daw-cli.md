# 07: First song through `daw_cli`

**What to build:** the first end-to-end song: a new DAW app whose project is nothing but an
authored graph. See the [spec](../spec.md): "The main output and how sound leaves",
"Project and track shape", "The DAW session and the program", "Views" and "Bounce".

**Musician.** I start `daw_cli`, type `new`, set a `tempo`, `track add` two tracks that
each play a soundfont, `clip import` MIDI files onto them at chosen bars, read `tracks`
and `arrangement`, and `bounce` the song to a WAV file. I never wire anything.

**Project owner.** Everything I see is read from the graph and its annotations each time.
A track is a supernode that declares the Track role; its instrument is a supernode that
declares the Instrument role around the soundfont node; a clip is one node inside its
track. No list of tracks exists anywhere.

Saving, the rule checks, Play and the remaining commands come in tickets 08 to 11.

**Blocked by:** 02 (Annotations and file format version 3), 05 (Clips come from MIDI files
and are saved), 06 (Node warnings and linked soundfonts).

**Status:** done

**Main output**

- [x] A main output node exists in the nodes layer: stereo audio in, no output, no device.
      Whatever runs the engine reads each block from it. It has a codec.
- [x] The web render behaves exactly as before, whether or not it shares this node.

**Templates and roles**

- [x] A new project holds a timer, a mix node and a main output, wired mix to output.
- [x] `makeTrack` adds one supernode holding a transport input, an event merge node, an
      instrument and a stereo audio output, wires the timer into it and it into the mix
      node, and writes `daw.role`, `daw.name` and `daw.order`.
- [x] The instrument is an argument of `makeTrack`. The soundfont instrument is a
      supernode declaring the Instrument role, with one MIDI input and one audio output,
      holding one linked soundfont node.
- [x] Importing a clip adds one clip node directly inside the track, from the transport
      input to a new merge input, named by a `daw.name` annotation.
- [x] The words "track" and "clip" appear only in the app. Ticket 01's check passes.

**Session and program**

- [x] A session runs a command given as text and returns the text to print. `daw_cli` is a
      prompt around it: one command per line, plain text back.
- [x] `new`, `tempo`, `track add` (with an optional preset), `clip import` (with an
      optional position and name), `tracks`, `arrangement` and `bounce` work.
- [x] A track is named by its name or its number. A position is a bar or `bar:beat`,
      counted from 1. A failed command prints one line starting `error:` and changes
      nothing.

**Views**

- [x] `tracks` lists each track's number, name, instrument and clip count. `arrangement`
      prints the tempo, each track, and each clip's number, name, start, length in bars
      and the seconds its start falls at.
- [x] Tracks are found by asking the graph each time and sorted by their own order
      annotation, with ticket 06's fallback.
- [x] A clip at bar 9 reads 15 seconds at tempo 128 and 30 seconds at tempo 64, and no
      clip data changed between the two.
- [x] The layout is fixed in this ticket and held by tests that compare it character by
      character.

**Bounce**

- [x] `bounce` writes a stereo 16-bit WAV at 48,000 Hz from beat 0 to the end of the last
      clip plus the ring-out rule the web render uses.
- [x] The bytes are the same at several engine block sizes and with no sound card.
- [x] The bounced graph is the authored graph: nothing is added, removed or swapped.
- [x] It prints how many samples it clipped, if any. An empty project gives an empty WAV
      with a valid header.

**Tests and docs**

- [x] Session tests drive commands as text and use soundfonts and MIDI data they build
      themselves. The repository ships no soundfont.
- [x] A new doc describes the DAW app; the foundations doc's layer list names it.
- [x] The full suite passes on Windows, and the app builds on the other platforms CI
      covers.

## Record

**2026-12-04, implementation.** Branch `claude/skeleton-07-first-song-daw-cli-5a91a1`.

**How it was built.**

- *Main output.* `MainOutputNode` (`nodes/include/modular/nodes/MainOutputNode.h`):
  one `audio<2>` input, no output, no device. `prepare()` sizes two buffers to the
  maximum block; `process()` copies the block; `frames()`, `left()` and `right()` show
  it until the next block. Codec `modular.main-output/1` behind a new
  `mainOutputCodecs()`, outside `primitiveCodecs()` for the soundfont codec's reason.
  `main_output_tests` covers the node at several block sizes and the codec.
- *Web render.* Unchanged: it keeps its own `StereoSinkNode`, so "behaves exactly as
  before" holds trivially, and `web_core_tests` with its golden clips passes.
- *App.* `apps/daw/` is a library, `modular_daw` (`Project`, `Views`, `Bounce`,
  `Session`), and `daw_cli` (`main.cpp`) around it. `Project` holds the roles and keys,
  `newProject`, `makeTrack`, `soundFontInstrument`, `importClip` and the queries the
  views and commands ask. Nothing is kept beside the graph.
- *Tests.* `daw_tests` (`tests/test_daw_session.cpp`, 20 cases) drives the session with
  command text and writes the soundfonts and MIDI files it builds into a folder of its
  own. Docs: new `docs/daw.md`; `docs/project-foundations.md` names `apps/daw/` in the
  layer list and the related contracts; `docs/node-io.md` and
  `docs/graph-persistence.md` describe the node and its codec; `docs/windows.md` names
  the two new test targets.

**Decided here** (app or node policy the spec left to this ticket):

- *Failed commands change nothing.* A template builds what can fail apart from the
  project: the track's inner graph, and the instrument's inside it, are built as
  separate `Graph`s and moved into their supernodes only once complete. The clip node
  checks its start and file before anything is wired. If a later step still throws,
  `makeTrack` and `importClip` take back what they did.
- *The instrument template returns a supernode and its ports; `makeTrack` writes the
  Instrument role on it.* The role belongs to the track's shape, so a later instrument
  template needs no DAW annotation code of its own.
- *Session.* It starts with a new project, so `new` is optional at the prompt. Words
  are split on spaces; double quotes keep spaces and nothing is escaped, so a Windows
  path reads as typed. `daw_cli` prints `daw> ` and ends with its input; `quit`, the
  unsaved-changes notice and `--script` stay with tickets 08 and 11.
- *Commands.* `track add <name> <soundfont file> [preset]`, the preset `program` or
  `bank:program`, 0:0 by default. `clip import <track> <MIDI file> [position] [name]`,
  at bar 1 by default and named after the file's stem. `tempo` with no argument
  prints the tempo; a set tempo lies from 1 to 1000 beats per minute, so a bounce's
  length always counts. A track number is used only when no track has that name.
- *Views.* The layout in `docs/daw.md`, held by tests character by character. A
  soundfont instrument prints its file's name alone, not the path, so the view does not
  change when the project moves, and the user's folders never appear. A clip's number
  is its place in its track by start, then by addition. Seconds and fractional beats
  are rounded to a thousandth half away from zero, by integer arithmetic rather than
  `printf`, so every build prints the same digits.
- *Track order.* Ticket 06's fallback as roadmap issue 06 states it: numbered tracks by
  number, equal numbers by addition, and tracks with no readable `daw.order` after them.
  A new track takes one more than the highest number, or 1.
- *Bounce.* `renderSong` runs the project's own Engine on the authored graph at
  48,000 Hz, 512 frames a block (a session option, so tests vary it), from beat 0 to
  the latest `start + length` of any clip node in the graph, plus the web render's
  ring-out rule with its constants. It plays the timer from beat 0 and afterwards stops
  it and sets it back to where it was, playing or not. It prints `bounced N frames
  (S s) to <file>` and, if any, `clipped K samples`: samples beyond full scale, which
  the WAV writer clamps. A song too long for a WAV's 32-bit sizes is refused before
  rendering.
- *Error texts* start with a context, as the foundations' message style asks:
  `track:`, `clip:`, `position:`, `preset:`, `tempo:`, `file:`, `bounce:`, `command:`,
  and `usage:` for a malformed command.

**Ticket 03 dependency.** The clip's name and the instrument's role are annotations on
nodes inside a track, which needs the path-keyed annotations of ticket 03 (PR 55),
not yet on `main` when this ticket was built. This branch merged that PR's branch to
build; PR 55 then landed on `main` as `08a453c`, `origin/main` was merged here, and the
net diff is this ticket's alone.

**Red and green, honestly.** The main output tests ran red against a stub first (an
out-of-range span assertion) and then green. The session tests were written before the
app code, but the app was written before the first build (it waited for ticket 03's
API), and all 20 cases passed on that build. To show the tests can fail, three
behaviours were broken on purpose and restored: the order sort (the order case failed),
the timer's restore after bounce (the playhead case failed) and the ring-out trim (the
WAV case failed). The review fixes' new error texts ran red against the old
expectations before the tests were updated.

**Checks.** On `c3bb2f5`: `scripts/build_windows.ps1` in Debug and in Release, desktop
editor tests included, 16 of 16 each (`daw_tests` 20 cases, `main_output_tests` 8).
`kernel_purity` passes, so no DAW word reached the kernel or the workspace. The real
`daw_cli` was run by hand with piped commands: views, an error line and an empty
bounce with a 44-byte WAV. After the review fixes, on `fc02163`: Debug and Release
again 16 of 16 each.

## Review

**2026-12-04, `/code-review`** over `git diff
origin/claude/skeleton-03-save-supernodes-2f57a6...HEAD` at `c3bb2f5` (the branch's own
work, without ticket 03's merged commits), on its two axes.

*Standards.* Fixed: error texts without a context prefix; `dynamic_cast` to a reference
let a non-supernode track id escape as `std::bad_cast` (now `track: not a supernode`);
`makeTrack` grew the mix and `importClip` added the clip before steps that could still
throw (both now take back their steps); the number parser was written twice (one
`wholeNumber` in `Project.h`); usage texts were spelled twice; the view walked the
track's instrument to its soundfont node itself (now `soundFontOf` in `Project`);
`formatMillis` formats seconds, so it is `formatThousandths`. Declined: `Session` sits
beside CONTEXT.md's "graph session" of the GUI app, but it is the app's own class and
`docs/daw.md` names it; the role annotation alone makes a track in `tracks()` until
ticket 09 adds the Track check there.

*Spec.* Every checklist item implemented and shown by a test. Added after the review: a
bounce to a path that cannot be written is one `error:` line and changes nothing.
Noted as beyond the ticket's letter and kept: the tempo range and the WAV-size refusal,
each explained above. The `daw> ` prompt would leak into script output; ticket 11
should print it only at an interactive prompt.

**Left open.**

- The rollback branches in `makeTrack` and `importClip` run only when a step after the
  first change throws, which in practice is running out of memory; no test reaches them.
- Bounce holds the whole song in memory before writing it, as the web render does. A
  very long song costs memory; streaming the WAV is a later saving.
- `tracks()` trusts the role annotation; the Track and Instrument checks, and a generic
  line for what the views do not recognize, are ticket 09's.
