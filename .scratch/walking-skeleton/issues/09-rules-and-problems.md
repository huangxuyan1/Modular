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

**Status:** done

**The four rules**

- [x] Track shape: a supernode declaring the Track role has exactly one transport event
      input and exactly one audio output. Other ports are not checked.
- [x] Instrument shape: a supernode declaring the Instrument role has exactly one MIDI
      event input and exactly one audio output.
- [x] The top level holds exactly one timer and exactly one main output.
- [x] Every clip node sits directly inside a track, is driven by the timer, and its output
      leads to the main output. One check reports a track not wired to the timer or the
      mix node, a clip not wired inside its track, clips with no path to audio, and a clip
      outside any track.
- [x] Not violations: an empty project, a track with no clips, equal names, equal or
      missing order numbers, an unknown `daw.role` value, and a role on a primitive node.

**How it is run and shown**

- [x] The checks are app code handed to the workspace, which runs them over the whole
      project and returns violations naming the nodes concerned. The workspace learns no
      DAW word.
- [x] Violations and warnings print after Open and after each command that changes the
      project, and before Bounce. `problems` prints them on request and says so when there
      are none.
- [x] Each line names the track concerned by its `daw.name` where there is one.
- [x] With violations of the first, second and fourth rules, Bounce runs and renders what
      the graph plays. Without exactly one timer and one main output, Bounce does not run
      and says why.
- [x] A supernode that declares Track and fails its check, and any other top-level node a
      view does not recognize, prints a generic line in `tracks` and `arrangement`.

**Tests**

- [x] Each rule is broken in turn by editing the graph through the plain graph calls, and
      the expected violation text is checked.
- [x] A broken project saved to a file opens and lists its violations.
- [x] Deleting a track's supernode through the plain graph calls removes it from `tracks`
      and `arrangement`, with nothing left over, also after save and reopen.
- [x] The DAW app's doc describes the rules and the three kinds of trouble. ADR-0005's
      wording is left for the planning PR.
- [x] The full suite passes on Windows.

## Record

**2026-12-04, implementation.** Branch `claude/skeleton-09-rules-and-problems-0cc55f`.

**How it was built.**

- *Workspace.* `workspace/include/modular/Constraints.h`: `NodeRef`, `Violation`,
  `Constraint` (a function of the project returning violations) and
  `checkConstraints(project, checks)`, which runs the checks in order and returns
  their violations. It names no DAW word; a violation naming a node the project does
  not hold throws `std::logic_error`, a fault in the check. Header-only, like
  `NodeWarnings.h`. Two cases in `authoring_tests`.
- *Rules.* `apps/daw/Rules.{h,cpp}`: the four rules as constraints, `violations`,
  `problemLines` (violations, then node warnings) and `problemsView`. Ticket 08's
  `warningLines` moved here into `problemLines`. The track shape, `hasTrackShape`,
  sits in `Project.h` beside `tracks()`, which now returns only supernodes that
  declare Track and have the shape, as ADR-0005's "fulfils a role only while it
  declares it and passes the check" says.
- *Session.* `run` compares the project's snapshot (ticket 08's) before and after
  each command, and appends `problemLines` when it changed, or after Open always. So
  ticket 11's commands are covered as they land, with no command marking anything.
  `bounce` and (after merging ticket 10) `play` print the problem lines first.
  `problems` prints them, or `no problems`.
- *Views.* Both views end with one generic line per top-level node they do not know.
- *Tests.* `daw_rules_tests` (`tests/test_daw_rules.cpp`, 11 cases). Ticket 08's
  annotation-stripping case now expects generic lines where it expected only
  `no tracks`, since the unlabelled supernodes are shown.

**Decided here** (app policy the ticket left open):

- *Texts.* `violation: [<track name>: ]<text>`, the track named when the first node
  the violation names is, or is inside, a top-level supernode declaring Track with a
  name. Rule texts: `track: needs exactly one transport input, has N` (and `audio
  output`), `instrument: needs exactly one MIDI input, has N` (and `audio output`),
  `project: needs exactly one timer, has N` (and `main output`), `track: not driven
  by the timer`, `track: cannot be heard: its output does not reach the main
  output`, `clip <name>: not driven by the track's transport input`, `clip <name>:
  cannot be heard: its output does not reach the track's output`, `clip <name>:
  outside any track` (`clip:` when it has no name). Order: rule by rule; rule 4 per
  track in view order, then the clips outside any track in graph order.
- *Rule 4's reach.* "Driven by the timer" and "leads to the main output" are
  searches along wires, upstream from the track's transport input to the timer and
  downstream from its audio output to the main output; inside, from the clip's
  transport input back to the track's transport boundary and from the clip forward
  to the track's audio boundary. An instrument is passed through as one node. A
  track is checked whether or not it has clips. Where rule 3 is broken the timer or
  main output side is not checked, since there is no one node to reach.
- *Clips of a misshaped track.* A clip directly inside a top-level supernode that
  declares Track but breaks rule 1 is not reported again under rule 4; rule 1
  reports its track, and the views show that supernode as one generic line.
- *Generic lines.* `other: node <id>[, a supernode | , a clip][ named <name>]`, after
  the tracks in both views, for every top-level node except the tracks, timers, main
  outputs and a mix node feeding a main output. "no tracks" still prints when there
  are none.
- *When problems print.* After Open (always), after a command whose project snapshot
  changed, and before Play and bounce. A view, a failed command, a tempo set to its
  own value, stop and seek print none. A refused bounce or play prints only its one
  `error:` line, which says why (rule 3); the violations are left to `problems`.
- *Ticket 06's leftover.* A linked soundfont's warning names its file relative to the
  project file's folder when the project has a file (as typed, made absolute and
  normalized); otherwise as the node spells it. Done by the DAW on the warning text,
  for soundfont nodes only, so the node and the workspace are unchanged.

**Red and green.** `authoring_tests`' constraint cases ran red (no header), then
green. `daw_rules_tests` ran red against the old session (no `problems` command,
no generic lines), then all green with Rules and the session hook. The Play case,
added when ticket 10 merged, was checked red by taking out the problem lines before
Play, then green.

*Merging tickets 10 and 11.* Ticket 10's `run` wrapper and this ticket's became
one: the reaped playback message, then the reply, then the problems after a change.
Ticket 11's `help` lists `problems`, and its help test expects it. A new case in
`daw_cli_tests` runs a script on a project with a rule 4 violation and a missing
soundfont: the problems print after Open, after `tempo`, on request and before
bounce, and the exit status is 0. It passed on first run: both behaviours already
existed when it was written, so it pins them.

**Checks.** Before merging ticket 10, Release 19/19; after merging it, Debug and
Release 19/19. After merging ticket 11, on `05f31e2`: `scripts/build_windows.ps1` in
Debug and in Release, desktop editor tests included, 20 of 20 each
(`daw_rules_tests` 12 cases). `check_docs.py`, `check_line_length.py`,
`check_public_content.py` and `git diff --check` clean. The `web` presets were not
built locally; CI's `web` job builds and runs them.

## Review

**2026-12-04, `/code-review`** over `git diff origin/main...HEAD` at `7e5a8c2`, on its
two axes.

*Standards.* No hard violations. Fixed: `Project.cpp` included `Rules.h` and
`Rules.cpp` `Project.h` (the track shape now sits in `Project.h`); the two mirror
searches became one with a direction; `found` in `Views.cpp` renamed `shown`; a
comment now says why the transport and audio ports looked up in rule 4 exist.
Declined: `topLevel<T>` in `Rules.cpp` repeats `Project.cpp`'s private `nodesOf<T>`
and `known()` repeats part of `mixOf`, kept local rather than widening `Project.h`
for them; `declares(..., const char* role)` keeps the plain keys `Project.h`
already uses; the snapshot is taken twice per command, which ticket 08's
unsaved-changes check already does on project commands and costs one save to text.

*Spec.* No missing rule. Fixed: the project folder is normalized before a warning's
file is made relative. Kept, as recorded above: a refused bounce prints its one
`error:` line alone; a misshaped "track" is out of `tracks()`, so the track and clip
commands cannot name it (it is shown, and reported, and the plain graph calls can
still fix or remove it); the views' knowing a mix node only when it feeds a main
output. Noted for ticket 10, now done in the merge: problems before Play.

**Left open.**

- A supernode declaring Track without its shape cannot be renamed or removed through
  `track` commands. Repair is ADR-0005's explicit command, not built.
- On Windows, a project path differing from the soundfont's only in letter case
  gives a longer relative name in the warning; harmless, cosmetic.
