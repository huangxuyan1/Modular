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

**Status:** ready-for-agent

**Main output**

- [ ] A main output node exists in the nodes layer: stereo audio in, no output, no device.
      Whatever runs the engine reads each block from it. It has a codec.
- [ ] The web render behaves exactly as before, whether or not it shares this node.

**Templates and roles**

- [ ] A new project holds a timer, a mix node and a main output, wired mix to output.
- [ ] `makeTrack` adds one supernode holding a transport input, an event merge node, an
      instrument and a stereo audio output, wires the timer into it and it into the mix
      node, and writes `daw.role`, `daw.name` and `daw.order`.
- [ ] The instrument is an argument of `makeTrack`. The soundfont instrument is a
      supernode declaring the Instrument role, with one MIDI input and one audio output,
      holding one linked soundfont node.
- [ ] Importing a clip adds one clip node directly inside the track, from the transport
      input to a new merge input, named by a `daw.name` annotation.
- [ ] The words "track" and "clip" appear only in the app. Ticket 01's check passes.

**Session and program**

- [ ] A session runs a command given as text and returns the text to print. `daw_cli` is a
      prompt around it: one command per line, plain text back.
- [ ] `new`, `tempo`, `track add` (with an optional preset), `clip import` (with an
      optional position and name), `tracks`, `arrangement` and `bounce` work.
- [ ] A track is named by its name or its number. A position is a bar or `bar:beat`,
      counted from 1. A failed command prints one line starting `error:` and changes
      nothing.

**Views**

- [ ] `tracks` lists each track's number, name, instrument and clip count. `arrangement`
      prints the tempo, each track, and each clip's number, name, start, length in bars
      and the seconds its start falls at.
- [ ] Tracks are found by asking the graph each time and sorted by their own order
      annotation, with ticket 06's fallback.
- [ ] A clip at bar 9 reads 15 seconds at tempo 128 and 30 seconds at tempo 64, and no
      clip data changed between the two.
- [ ] The layout is fixed in this ticket and held by tests that compare it character by
      character.

**Bounce**

- [ ] `bounce` writes a stereo 16-bit WAV at 48,000 Hz from beat 0 to the end of the last
      clip plus the ring-out rule the web render uses.
- [ ] The bytes are the same at several engine block sizes and with no sound card.
- [ ] The bounced graph is the authored graph: nothing is added, removed or swapped.
- [ ] It prints how many samples it clipped, if any. An empty project gives an empty WAV
      with a valid header.

**Tests and docs**

- [ ] Session tests drive commands as text and use soundfonts and MIDI data they build
      themselves. The repository ships no soundfont.
- [ ] A new doc describes the DAW app; the foundations doc's layer list names it.
- [ ] The full suite passes on Windows, and the app builds on the other platforms CI
      covers.
