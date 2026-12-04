# 08: Transport bar, arrangement and File menu

**What to build:** the window showing a song and playing it. See the [spec](../spec.md): "`daw_gui`",
Layout and Gestures.

**Musician.** I open a project and see its tracks down the left and its clips on a bar
ruler. I press Play and watch the playhead move, click the ruler to jump, change the
tempo, stop. I use File for New, Open, Save, Save As and Bounce, and the window asks
Save, Discard or Cancel before it drops unsaved changes.

**Blocked by:** 01 (Structured view data and ids), 04 (The `daw_gui` shell).

**Status:** ready-for-agent

**Behaviour**

- [ ] The arrangement draws from the structured view data: a header per track with its
      name and instrument, the bar ruler, each clip at its start with its length and name,
      and the playhead. It scrolls and zooms.
- [ ] The transport bar has play, stop, the position as bar and beat, and the tempo. Space
      plays and stops.
- [ ] Clicking the ruler sends a seek, stopped or playing. The playhead moves while
      playing.
- [ ] The File menu sends `new`, `open`, `save` and `bounce` with paths from the system's
      file choosers. Ctrl+N, Ctrl+O and Ctrl+S work.
- [ ] The title shows the project's file and a `*` while there are unsaved changes.
- [ ] New, Open and closing the window with unsaved changes ask Save, Discard or Cancel
      and send the command lines that answer does.
- [ ] While playing, the window sends `stop` before `new`, `open` and `bounce`.
- [ ] A slow command, such as a bounce, does not freeze the window.
- [ ] Selection, scroll and zoom are GUI state and never reach the project.

**Proof**

- [ ] Geometry tests in plain C++: beats to pixels and back at several zooms and scrolls;
      what is under the pointer on the ruler and on a clip.
- [ ] Window tests with the test engine: open a project built by a script and check what
      is drawn against the view data; click the ruler and check the `seek` line in the
      console; play and stop with a stepped device; New with unsaved changes and each of
      the three answers.
- [ ] Every line the window sends appears in the console.
- [ ] The `daw_gui` doc describes the window so far.
