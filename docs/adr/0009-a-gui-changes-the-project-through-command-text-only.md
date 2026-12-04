# A GUI changes the project through command text only

The DAW's window, `daw_gui`, has one way to change a project: it hands a command line to
the DAW session, the same call and the same text `daw_cli` takes. It never calls the
graph, the workspace or the DAW's edit functions. A build check keeps its sources to the
session and the view data. It reads structured view data, which the text views also
print, and never parses printed text.

```
gesture ──► one command line ──► the session ──► the authored graph
                                      │
window  ◄── structured view data ◄────┘      (text views print the same data)
```

Every feature therefore lands in the command line before its view exists, and a session
in the window is a script: its console lists each line sent, and `daw_cli --script`
replays them into the same project.

The user set the rule while scoping the first GUI: for any feature "not available on
CLI, you must done it in CLI first", and "keep CLI as being the basis of the GUI". This
record is the literal form of that.

## Considered Options

- **A shared typed layer.** The GUI and the command line both call the same C++ edit
  functions, and the command line is one parser over them. Rejected. Parity between the
  two would hold by discipline only: a gesture is not automatically a script line, and
  nothing stops an edit that only the mouse can make.
- **Command text for writing, printed text for reading.** Rejected for the reading half.
  A window cannot draw a piano roll from lines meant for a person, and parsing them would
  make the text layout an interface.
- **Command text for writing, structured view data for reading.** Chosen.

## Consequences

- Commands must be able to name a track or a clip by something that does not shift:
  its id, which the text views print.
- A drag shows a preview of the window's own and sends its command on drop. A continuous
  control such as a fader sends commands while it moves, and undo merges them into one
  step (ADR-0010).
- Text is a narrow interface: every new gesture needs a command spelled, documented and
  tested first. That cost is the point.
- The same commands on a new project must mint the same ids, or a console log would not
  replay. Ids come from a per-graph counter, so they do.
- The rule binds a GUI for the DAW system. The Windows graph editor, which edits any
  graph, is not covered by it.
