# 09: Rules and problems

**What to build:** the DAW's four rules and how trouble is shown. See the
[spec](../spec.md): "Roles and rules" and "Node warnings".

**Musician.** After Open and after each command, the DAW prints what is wrong: a
`violation:` line for each broken rule and a `warning:` line for each node warning.
`problems` lists them again. Nothing is refused and nothing is repaired for me. Anything
in my project that the views do not recognize still appears, as a plain generic line.

**Project owner.** The third of ticket 06's tests passes here: a broken project opens and
lists its violations. So does the second check of the claim's falsifier: a track deleted
through the plain graph calls leaves no trace in any view.

**Blocked by:** 08 (Save and open a project).

**Status:** ready-for-agent

**The four rules**

- [ ] Track shape: a supernode declaring the Track role has exactly one transport event
      input and exactly one audio output. Other ports are not checked.
- [ ] Instrument shape: a supernode declaring the Instrument role has exactly one MIDI
      event input and exactly one audio output.
- [ ] The top level holds exactly one timer and exactly one main output.
- [ ] Every clip node sits directly inside a track, is driven by the timer, and its output
      leads to the main output. One check reports a track not wired to the timer or the
      mix node, a clip not wired inside its track, clips with no path to audio, and a clip
      outside any track.
- [ ] Not violations: an empty project, a track with no clips, equal names, equal or
      missing order numbers, an unknown `daw.role` value, and a role on a primitive node.

**How it is run and shown**

- [ ] The checks are app code handed to the workspace, which runs them over the whole
      project and returns violations naming the nodes concerned. The workspace learns no
      DAW word.
- [ ] Violations and warnings print after Open and after each command that changes the
      project, and before Bounce. `problems` prints them on request and says so when there
      are none.
- [ ] Each line names the track concerned by its `daw.name` where there is one.
- [ ] With violations of the first, second and fourth rules, Bounce runs and renders what
      the graph plays. Without exactly one timer and one main output, Bounce does not run
      and says why.
- [ ] A supernode that declares Track and fails its check, and any other top-level node a
      view does not recognize, prints a generic line in `tracks` and `arrangement`.

**Tests**

- [ ] Each rule is broken in turn by editing the graph through the plain graph calls, and
      the expected violation text is checked.
- [ ] A broken project saved to a file opens and lists its violations.
- [ ] Deleting a track's supernode through the plain graph calls removes it from `tracks`
      and `arrangement`, with nothing left over, also after save and reopen.
- [ ] The DAW app's doc describes the rules and the three kinds of trouble. ADR-0005's
      wording is left for the planning PR.
- [ ] The full suite passes on Windows.
