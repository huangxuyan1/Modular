# 01: Structured view data and ids

**What to build:** one reading of the project that every view comes from, and ids a command can use. See
the [spec](../spec.md): "Structured view data" and "Ids in commands".

**Script author.** `tracks` and `arrangement` print each track's and clip's id. Any
command that names a track or a clip also accepts `#<id>`, which never shifts when other
tracks or clips are added, renamed or removed. A new command prints the whole reading in
one stable serialized form.

**Project owner.** The text views are a printing of one structured reading of the graph,
its annotations and the transport's status. Nothing is read from anywhere else.

**Blocked by:** None (can start immediately).

**Status:** ready-for-agent

**Behaviour**

- [ ] One function of the project returns the structured view data: the tempo, the
      transport status, each track (id, number, name, instrument description), each clip
      (id, number, name, start, length), one entry per node the DAW does not recognize,
      and the violations and node warnings.
- [ ] `tracks`, `arrangement`, `status` and `problems` print from that data. Their layouts
      change only by the ids, once.
- [ ] Every command that takes a track or a clip accepts `#<id>` beside a name or a
      number. An id that names nothing is an error that changes nothing.
- [ ] A command prints the serialized view data. Its form is stable text: the same project
      prints the same bytes.
- [ ] The data is built so later tickets can add fields (mixer values, loop range, notes)
      without changing its users.

**Proof**

- [ ] Session tests: ids survive a rename, a move and the removal of another track or
      clip; each command accepts an id.
- [ ] The existing session, project-file and rules tests pass with their layouts updated
      for the ids.
- [ ] A test runs the real `daw_cli` twice: a script builds a song, prints the serialized
      view data and saves; a second process opens the file and prints it again; the two
      printings are identical byte for byte.
- [ ] The same commands on a new project mint the same ids in two separate runs.
- [ ] `docs/daw.md` shows the new layouts, the id form and the new command.
