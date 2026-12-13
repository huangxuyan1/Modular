# 04: A clip's controllers by command

**What to build:** listing and editing the controllers in a clip from the command line,
and a clip that chases them when it starts playing mid-song. See the
[spec](../spec.md): "Controllers in clips" and "Commands".

**Musician.** `controllers Keys 1 cc64` lists the piano clip's pedal messages by number.
`controller add Keys 1 cc64 5 127 5:3 0` draws a press and its release as one step of
undo, and `controller move` and `controller remove` fix a pedal without another program.
A clip that starts playing from bar 5 first sends the pedal and controllers set before
it.

**Blocked by:** None (can start immediately).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Behaviour**

- [ ] A controller is named as the controller node (09) names it: `cc0` to `cc127`,
      `pitch-bend` and `pressure` (channel pressure). Values are 0 to 127, and -8192 to
      8191 for pitch bend.
- [ ] `controllers <track> <clip> [controller]` lists the clip's controller messages, or
      one controller's: each controller's messages numbered in the clip by beat, as notes
      are, with its beat, value and channel.
- [ ] `controller add <track> <clip> <controller> <position> <value> [<position>
      <value>]...` adds messages on channel 1. One add may carry several messages, so a
      pedal block, its press and its release, is one step of undo.
- [ ] `controller move <track> <clip> <controller> <messages> <position> [value]` moves
      the messages together, as `note move` does; a moved message keeps its channel.
      `controller remove <track> <clip> <controller> <messages>` removes them.
- [ ] Positions are read as `note add` reads them. Each command is one batch, refuses what
      it cannot do and changes nothing then, and is no step of undo when it changes
      nothing.
- [ ] The view data gains each clip's controller messages: number, controller, beat,
      value and channel. `view` prints them as new records.
- [ ] The notes view and the piano roll keep counting every message that is not a note as
      an other message, controllers included, so their layouts do not change.
- [ ] **A clip chases its controllers.** At an anchor that starts it playing from a beat
      (Play, a seek, a loop's wrap), the clip sends, on the anchor's frame and before its
      notes, the last message of each controller and channel in its window before that
      beat. Where two clips of a track chase one controller, the merge's input order
      decides, as for any tie. A bounce from beat 0 sends nothing more than today.
- [ ] A controller edit is a value change: set between two blocks while playing, never
      recompiling. A clip whose controllers are edited while playing finds its place
      again, as for its notes, and does not chase.
- [ ] Controller messages are saved with the clip and come back on reopen.
- [ ] `help` lists the commands.

**Proof**

- [ ] Session tests: each command, each refusal changing nothing, undo and redo, a pedal
      block as one undo; save and reopen; `notes` and the notes view unchanged on a clip
      with controllers; an edit while playing building no Engine.
- [ ] Clip node tests, by the MIDI the clip sends: the chase at Play, a seek and a loop's
      wrap, at several block sizes with odd anchor frames; nothing more from beat 0; two
      clips chasing one controller; no chase after an edit while playing.
- [ ] Every existing render and DAW test is unchanged: today's soundfont node ignores
      controllers, so no bounce changes.
- [ ] The fresh-process comparison of `view` covers controller messages.
- [ ] Test data is made up: the helpers make every MIDI content with controllers.
- [ ] `docs/daw.md` and `docs/node-io.md` (the chase) follow.

**Shared files.** The timeline nodes' header, where 03 changes the timer and 08 the loop
node. The clip's content editing, beside the note commands. The position parser, which
03 changes: whichever merges second converts the other's calls. The session's dispatch
and `help`, the view data and the text views.
