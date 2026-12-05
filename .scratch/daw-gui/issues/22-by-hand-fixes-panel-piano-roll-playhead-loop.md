# 22: By-hand fixes: the bottom pane, the piano roll, the playhead and the loop

**What to build:** what the user found on their first try of the window by hand. See
the [spec](../spec.md): Gestures, "Notes and clips" and "The loop and the transport".

**Musician.** I drag the line above the bottom pane to make the piano roll, mixer and
console taller or shorter, and fold the pane away when I want the arrangement and
bring it back. The piano roll has buttons to zoom time and keys in and out, and each
octave's C is named on the keyboard however small the keys are. I press on the ruler
and the playhead is there; I drag and it follows. Dragging on the ruler never touches
the loop: the loop has a start handle and an end handle, each dragged on its own, and
only the **Loop** button switches it on or off.

**Blocked by:** 16 (The piano roll), 18 (The loop in the window), 19 (Close the claim).

**Status:** ready-for-agent

**Behaviour**

- [ ] The bottom pane has a splitter along its top edge: dragging it makes the pane
      taller or shorter, within limits that leave the arrangement and the pane usable.
      A button folds the pane to its tab row and brings it back; dragging the
      splitter of a folded pane opens it. Window layout only: it sends no command.
- [ ] The piano roll's bar has zoom buttons for time and for the keys, and **Fit**,
      which shows the clip whole again. The wheel shortcuts stay (Ctrl for time, Alt
      for keys) and the buttons' tooltips name them. At the time zoom's limit a 1/32
      grid step is wide enough to draw and drag a note.
- [ ] The keyboard names every octave's C with its octave (`C4` is key 60, middle C,
      as `keyName` and the docs already name it), at every key zoom: when a key's row
      is shorter than a line of text, the name stands over the C and the keys above
      it, right-aligned where the white keys show.
- [ ] A press on the ruler puts the playhead at the start of the beat under the
      pointer and dragging moves it along, beat by beat; letting go sends one
      `seek`. The playhead has a head on the ruler, and the whole ruler is its grip,
      except the loop's handles. Escape sends nothing.
- [ ] Dragging across the ruler never creates, sets or switches the loop. The loop has
      a start handle and an end handle in a strip along the ruler's top; each is
      dragged on its own, snapped to the grid, never past the other, and letting go
      sends one `loop <start> <end>`, which keeps the loop on or off. Only **Loop** in
      the transport bar switches it. With the loop off, the range and its handles are
      drawn dimmed and still move. A project whose transport is a bare timer shows
      the handles at the range a new loop gets, bar 1 to bar 5.

**Proof**

- [ ] Plain C++ tests: the frame with a pane dragged taller, shorter, past its limits
      and folded; zoom by button and the time zoom's limit against a 1/32 step; a
      label for each C on the keyboard at the fewest, start and most pixels per key,
      none overlapping; a ruler press and drag yielding one `seek` at the beat let go
      at; each loop handle yielding one `loop <start> <end>` with no switch word,
      snapped, kept apart, and nothing for a press that moved nothing; a press near a
      handle in the loop strip taking it, and the same press below the strip taking
      the playhead.
- [ ] Window tests on the null backend: the splitter dragged and the pane folded and
      opened, with no line sent; the zoom buttons changing the piano roll's zoom; a
      ruler drag sending one `seek` and no `loop`; both handles dragged and **Loop**
      switching the loop. Ticket 19's replay test sets the loop by its handles and
      stays byte-identical.
- [ ] `docs/daw-gui.md` follows; the drag-to-loop gesture of ticket 18 is gone from the
      code, the tests and the docs.

## Decided here (app policy)

- **The loop command.** `loop <start> <end>` already sets the range and keeps the
  switch (`docs/daw.md`, `tests/test_daw_transport.cpp`), so `daw_cli` needs nothing
  new; a handle sends that form.
- **Hit rule.** The ruler is two strips: a loop strip along its top, about two fifths
  of it, and below it the strip with the bar numbers. A press in the loop strip within
  8 pixels of a handle takes the nearer handle; every other press on the ruler, in
  either strip, takes the playhead. So the playhead is never out of reach, and a
  handle is taken only on purpose.
- **Seek on release.** The playhead drawn follows the press and the drag at once, and
  one `seek` is sent when the button is let go, as every other gesture sends one line
  on release. The console's log, and a script replayed from it, gets one line per
  gesture rather than one per beat crossed.
- **Middle C** stays `C4`, key 60, as the piano roll, `keyName` and `docs/daw-gui.md`
  already name it.
