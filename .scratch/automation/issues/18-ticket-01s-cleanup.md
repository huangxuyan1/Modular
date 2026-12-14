# 18: Ticket 01's cleanup: one arity for two value nodes, one reader of typed values

**What to build:** the two duplications ticket 01's review declined until the tickets
beside it had landed. The sum node repeats the any-set node's arity code, and the mixer
commands read their values apart from the control table, with a second copy of the
decimal reader. See [ticket 01](01-controls-the-table-the-chain-controls-and-set.md)'s
review record ("Declined:" under Standards and under Spec) and the [spec](../spec.md):
"Controls" and "Commands".

**Script author.** Nothing I type, read or hear changes. Every command takes and refuses
what it did, in the same words, and every project saves and bounces the same bytes. The
next node with any number of value inputs, and the next command that reads a control's
value, has one place to start from.

**Blocked by:** 02 (Value steps in the kernel), which was changing the mixer nodes'
header, and 04 (A clip's controllers by command), which was editing `Session.cpp`
beside the mixer's value parsing. Both have merged. Runs beside 11, which touches only
the window.

**Status:** ready-for-agent

**Suggested model:** Opus.

**Asked for by the user** on 2026-12-14, approving this cleanup ticket: "start the
cleanup".

**The sum and the any-set node**

- [ ] The sum (`ValueNodes.h`) and the any-set node (`MixerNodes.h`) share one
      implementation of their variable arity: any number of value inputs all named
      `in`, in an order the node keeps; one value output, `out`; `in(i)`,
      `inputCount()` and `appendInput()`; a removed input forgotten, and an undone
      removal put back where it was. Each node keeps only its own `process()`.
- [ ] Their codecs share one way to save and open such a node, whose saved input list
      supplies its arity, order, ids and names. `modular.any-set/1` and `modular.sum/1`
      save and open the same bytes as before.

**A typed value**

- [ ] One reader of a typed decimal number, beside `wholeNumber` in `Project.h`: digits
      first, or a minus and digits, read to the end of the text, within a double's
      range. `Session.cpp`'s and `Controls.cpp`'s copies of `decimal` go.
- [ ] `track volume` and `track pan` read their values through the control table's
      rows, as `set` does. `parseVolume` and `parsePan` go, and with them
      `Session.cpp`'s copy of the two ranges.
- [ ] The pan row says what its ends mean, "full left" and "full right", and the mixer
      commands' refusal names them as before:
      `pan: must be from -1, full left, to 1, full right: 2`. `set` keeps
      `pan: must be from -1 to 1: 2`.
- [ ] Copies of the same reading added by the tickets since 01 read through the shared
      reader: ticket 06's curve tension (`parseTension` in `LaneCommands.cpp`), which
      repeats `decimal` line for line.
- [ ] No behaviour changes. Every command accepts and refuses exactly what it did, with
      the same reply and error words. `view`, `controls`, `mixer` and the saved files
      print and save the same bytes, and the older-project fixture
      (`tests/fixtures/before-automation/`) opens and bounces the same.

**Left as they are**, each for its reason:

- The event merge and the mix node (`BasicNodes.h`) keep their own input bookkeeping.
  The any-set node's arity was copied from the event merge's, but the merge's inputs are
  events of one subtype and the mix node's are numbered audio ports resized by
  `configure`. This ticket shares the code between the two value nodes only.
- Ticket 17's `mod attack` and `mod release` read a time differently: digits first with
  no minus and no exponent, so `1e3` and `-0` are refused, in a range that is the
  follower node's, not a control's. Folding it in would give the shared reader two
  options for one caller.
- Tickets 05, 07 and 09 read no value of their own. An instrument's controls and a
  modulator's depth and rate are rows of the table, read by `parseControlValue`.
- Ticket 04's controller values (`parseValue` in `ControllerCommands.cpp`) are whole
  numbers in a controller's range, neither a decimal nor a row's range.
- `parseTempo`, `parseBars` and `parseBeats` in `Session.cpp` predate ticket 01 and read
  the older form, digits first with no minus. Ticket 08 made `parseTempo` read its
  range from `tempoKind`, so the tempo's range has one home already. The beat in a bar
  that `parsePosition` reads (`Bars.cpp`, moved there by ticket 03) is the same older
  form.
- The window's `wordValue` (`apps/daw_gui/LaneEdits.cpp`, ticket 10) reads back, for a
  preview, a value word the window wrote itself, and refuses nothing. The window's
  files are outside this ticket, and ticket 11 is open there.
- The number-list readers (`parseNoteNumbers`, `parsePointNumbers`,
  `parseModulatorNumbers`, the controllers' `parseNumbers`), which tickets 06 and 07
  noted as copies of each other, read lists of whole numbers, not values.
- `track mute` and `track solo` take an optional `on` or `off` and refuse anything else
  with their usage. Solo is no control, so this is the mixer's own syntax, not a copy
  of a row's flag reading. `help`'s line for `track pan` keeps its own words.

**Proof**

- [ ] The existing tests pass unchanged.
- [ ] Session tests for the edge cases that now go through shared code and had no test
      of their own. For `track volume` and `track pan`: each end of the range, a value
      past it, `-inf`, an exponent form, extra digits, a number too large for a double
      and a trailing letter, each reply or refusal in its exact words, each refusal
      changing nothing. For a curve's tension: -1 and 1 taken, an exponent form taken,
      and `+0.5` and `-inf` refused.
- [ ] `docs/node-io.md` (the two nodes' shared arity) and `docs/daw.md` (where the mixer
      commands' values are read) follow.
- [ ] Test data is made up.
