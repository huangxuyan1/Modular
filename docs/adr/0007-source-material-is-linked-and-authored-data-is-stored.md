# Source material is linked, and what the user authors is stored in the project

A node keeps what the user **authors** inside the project file, as stored node content: a
clip's notes, a tempo, a preset choice. A node that plays **source material**, such as a
soundfont today and recorded audio later, saves a **linked file**: a path relative to the
project file. The file's bytes never enter the project.

```
song.modular      names piano.sf2 twice, holds every clip's notes
piano.sf2         read when the project opens
```

A linked file is read when the project opens or the node is given it, not at every Play. If
it is missing, the project still opens, the node plays silence and raises a node warning
(ADR-0008), and Save keeps the link.

The walking skeleton asked what a track's soundfont costs. Under the existing rule each
soundfont node saved its file whole, as text at twice its size, inside a file capped at
256 MiB: three tracks on a 7.45 MiB piano made a 45 MiB project, and a 140 MiB General MIDI
soundfont could not be saved at all.

## Considered Options

- **Every node saves its file whole.** Rejected for source material. The rule came from the
  graph editor, where an imported MIDI file becomes part of the graph so that moving the
  original does not break it; the soundfont node inherited it. The persistence doc recorded
  that no policy for outside files had been written. The user's objection: other DAWs link to
  the file and load it into memory, and storing it in the project "doesn't make sense".
- **Store a soundfont once in the file and let several nodes point at it.** Rejected. It
  removes the copy per track and keeps the size limit, the slow Save and a project that grows
  with its samples.
- **Link everything, MIDI included.** Rejected by the user in an earlier decision: a clip's
  notes are what the user writes and edits, so they are the project.
- **Link source material, store authored data.** Chosen. The rule is about kinds of data, not
  about the soundfont: audio will be linked when audio clips arrive.

**What a link holds.** A path relative to the project file, so the folder that holds both
can be moved or sent. An absolute path is never written: it would put a user name into the
file and break when the folder moves. Where no relative path exists, Save refuses and names
the file.

**What a missing file does.**

- **Refuse to open.** Rejected, for ADR-0005's reason: one lost file would lock the user out
  of the whole song.
- **Open, play that node as silence and say so.** Chosen. The user: a missing file "generates
  warning, and once it's played, that's silence".

## Consequences

- A project is no longer one file a user can send by itself; its linked files travel with it.
  ADR-0005's "one file" means the graph part and the app part together.
- The soundfont's saved-whole form stays, as its own codec kind, for a client that wants one
  self-contained file. The DAW writes links.
- The workspace stays ignorant of links. A link codec is built with a loader the app
  supplies, "the bytes for this relative path, or nothing", so a desktop app reads from the
  project's folder, a test serves bytes from memory and a web client can fetch. The loader
  is not shaped for soundfonts only.
- A linked node remembers its link and its wanted settings while its file is missing, so
  Save writes them back unchanged and returning the file repairs the project.
- A soundfont node that was never given a file still refuses to prepare. That is an
  authoring mistake, not a lost file.
- Not designed: collecting linked files into the project folder, searching for a file that
  moved, noticing that a file's contents changed, and sharing one loaded copy between nodes
  in memory.
