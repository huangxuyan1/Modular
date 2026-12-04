# 08: Save and open a project

**What to build:** the project file. See the [spec](../spec.md): "The project file",
"Linked files" and "The DAW session and the program".

**Musician.** `save` writes my song to one project file, and `open` brings back every
track, clip, name, order, tempo and soundfont choice. The file names my soundfont files by
relative path and holds none of their bytes. `new`, `open` and `quit` tell me once when I
have unsaved changes and act when I repeat them. I can start `daw_cli` with a project file
as its argument.

**Project owner.** Two of the three tests ticket 06 named pass here: every view prints the
same after save and reopen, and stripping every annotation leaves the bounce identical
byte for byte.

**Blocked by:** 03 (Version 3 saves supernodes), 07 (First song through `daw_cli`).

**Status:** ready-for-agent

- [ ] `save <file>` writes the project; `save` alone writes to the file it was opened from
      or last saved to, and says so when there is none.
- [ ] `open <file>` replaces the session's project only when Open succeeds. A failed Open
      prints one `error:` line and keeps the project.
- [ ] `daw_cli <file>` opens that project at start.
- [ ] `quit` ends the program. `new`, `open` and `quit` with unsaved changes answer once
      with a notice and act when repeated.
- [ ] Build a song with several tracks and clips, save, reopen: `tracks` and `arrangement`
      print the same text, and a bounce gives the same bytes.
- [ ] Strip every annotation from a project and bounce: the WAV is identical byte for byte
      to the bounce with annotations.
- [ ] The saved file holds no soundfont bytes and no absolute path. Three tracks on one
      soundfont file name it three times.
- [ ] A project whose soundfont file is missing opens; `warning:` lines name the tracks
      concerned; those tracks bounce as silence and the others sound; saving keeps the
      links.
- [ ] Saving where a soundfont has no relative path from the project file is refused with
      a message naming the file.
- [ ] The Windows editor refuses a DAW project with a clear message and keeps its graph;
      an app test covers it.
- [ ] The DAW app's doc describes Save, Open and linked files.
- [ ] The full suite passes on Windows.
