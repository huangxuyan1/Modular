# 15: The claim's demo

**What to build:** the falsifier test the claim stands on. See the [spec](../spec.md):
the claim, and Testing Decisions 2 and 3.

**Project owner.** One script writes a song with every kind of automation. It bounces the
same bytes at every block size I try, each held point heard on its beat's frame, and
every control the views list takes a lane and a modulator through the same commands.
Against a kernel that latches values per block, it fails.

**Blocked by:** 03 (Time signatures), 06 (Lanes and overrides), 07 (Modulators),
08 (The tempo lane), 09 (Controllers reach the instrument). Runs beside the window
tickets.

**Status:** ready-for-agent

**Suggested model:** Opus.

**The falsifier's song**

- [ ] A test helper writes the falsifier's song as a script of command lines, with a
      soundfont and MIDI content the helpers make: a volume lane, a tempo curve, a pan
      LFO, a clip with a sustain pedal and an envelope follower. Run through the real
      `daw_cli --script`, it bounces the same bytes at four or more block sizes, odd and
      prime among them, and its held points are heard on their beats' frames, worked out
      by the test from the tempo lane.
- [ ] The same song with every annotation stripped bounces the same bytes.
- [ ] A clip's pedal, and the same pedal drawn as a sustain lane with the clip's
      controller modulation removed, bounce the same bytes: a controller reaches the
      instrument by no way a lane cannot take. *(Moved here at ticketing, since it needs
      both 06 and 09.)*

**Every control (Q21)**

- [ ] The test gives a track one modulator of each kind, reads the list of controls that
      `controls` prints, and puts a lane and a modulator on each control in that list
      through the same commands. Each bounce changes from the one before it and is the
      same at several block sizes. A control added to the table later is covered with no
      change to the test.

**Saved and reopened**

- [ ] A script uses every feature of the spec (lanes, overrides, modulators, controllers
      in clips, the tempo lane and time signatures), saves, and prints `view`. A fresh
      program opens the file and prints it again, byte for byte but the playhead, and
      the reopened project bounces the same bytes.

**Against a block-latched kernel**

- [ ] The demo runs once against the diff ticket 02 kept beside the spec, which makes
      `valueAt` ignore its offset again, and fails there. The run, and how it failed, are
      recorded in this ticket for the close (16). It is not part of every build.
- [ ] `Node` and `valueAt`'s signature are unchanged from before this effort, and the
      kernel purity check passes.

**Proof**

- [ ] The tests above pass in the full suite, in Debug and Release.
- [ ] Test data is made up: no real song, soundfont or file name appears in a test, a
      fixture or a script.
