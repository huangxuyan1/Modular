# 19: Close the claim

**What to build:** the proof that the window drives the DAW system through command text alone and holds
nothing the graph does not. See the [spec](../spec.md): the claim, and Testing Decisions
7 and "By hand, once".

**Project owner.** One automated session of gestures covering every feature is replayed
from its console log by `daw_cli --script`, and the two projects and two bounces are the
same bytes. Then I write a short song in the window myself.

**Blocked by:** 09 (Edits while playing in `daw_cli`), 15 (Clip editing and undo in the
                window), 16 (The piano roll), 17 (The mixer in the window), 18 (The loop
                in the window).

**Status:** ready-for-agent

**The replay test**

- [ ] A window test performs a session with the test engine: add two tracks, import a
      clip, make an empty clip and draw notes, move, trim, split and copy clips, set
      volume, pan, mute and solo, set a loop, undo and redo, save and bounce.
- [ ] The console's lines, fed to `daw_cli --script` on a new project, give a saved
      project file and a bounce identical byte for byte to the window's.
- [ ] The fresh-process comparison of the serialized view data runs on that project.

**Live edits in the window**

- [ ] A window test plays with a stepped device, draws a note and pulls a fader while
      playing, and checks the next blocks' samples against a bounce of the edited song
      from the same place.
- [ ] The window never sends `stop` before an edit.

**Records**

- [ ] `docs/roadmap.md` records the claim under Proven with its close, and nothing else in
      the roadmap changes.
- [ ] The `daw_gui` doc, `docs/daw.md`, `docs/project-foundations.md` and the `AGENTS.md`
      pointer to the current GUI describe what was built.
- [ ] The purity check and the one-way-in build check pass.

**By hand (the user)**

- [ ] The user writes a short song in the window on Windows, with their own soundfonts,
      and judges how it looks, feels and sounds. What they find is recorded here; anything
      to fix becomes its own ticket.
