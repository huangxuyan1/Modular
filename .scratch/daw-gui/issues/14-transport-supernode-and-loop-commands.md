# 14: Transport supernode and loop commands

**What to build:** looping a range from the command line. See the [spec](../spec.md): "The loop and the
transport".

**Musician.** `loop 5 9` sets the range, `loop on` and `loop off` switch it, `loop`
prints it. Playing with the loop on goes round bars 5 to 8 until I stop, and `stop`
leaves the playhead where I heard it. A bounce ignores the loop.

**Blocked by:** 06 (The loop node), 07 (DAW commands on the journal, `undo` and `redo`).

**Status:** done

**Behaviour**

- [x] A new project's transport is a supernode declaring a transport role, holding the
      timer and the loop node, with one transport output that feeds every track.
- [x] The DAW's third rule accepts exactly one transport, either such a supernode with one
      timer and one loop node or a bare timer, and exactly one main output. Its violation
      texts follow.
- [x] The `loop` command in its three forms. The range and the on flag are saved with the
      project.
- [x] The position in `status`, the views and the view data is the heard one. Stop sets
      the timer to it, so the next Play continues from what was heard. Seek works inside
      and outside the range.
- [x] Bounce ignores the loop and leaves it as it was.
- [x] A project saved before this work opens, plays and bounces as before. The first
      `loop` command on it replaces its bare timer with a transport supernode at the same
      tempo and position, rewiring every track, in one batch that `undo` takes back.
- [x] Every place the DAW looks for the timer finds it in either shape.

**Proof**

- [x] Session tests by stepping the loop: several wraps match a bounce of the same
      passages laid end to end, sample for sample; stop inside the loop and play again
      continues from there.
- [x] A project saved by the walking skeleton opens and bounces the same bytes, upgrades
      at its first `loop`, and bounces the same bytes after it.
- [x] The rules tests cover the widened third rule in both shapes and each way of breaking
      it.
- [x] The fresh-process comparison covers the loop range.
- [x] `docs/daw.md` follows.

## Comments

**2026-12-04 — implemented.** Branch `claude/gui-14-transport-supernode-loop-7c7ef2`,
cut from `origin/main` at `a440f19`.

- *Where it lives.* New files: `apps/daw/Transport.h/.cpp` (the template
  `addTransport`, the role-based `transportOf`, the type-based `transportNodes`,
  `transportProblems` for rule 3, `heardPosition`, `upgradeTransport`) and
  `apps/daw/LoopCommand.h/.cpp` (the command and its view). Shared files changed only
  where they looked the timer up: `Project` (new project, `makeTrack`; `timerOf` is
  gone), `Rules` (rule 3, rule 4's reach), `ViewData` (heard position, `LoopView`,
  known nodes, the `view` form), `Session` (tempo, seek, dispatch, help, one word in
  the while-playing list), `Bounce`, `Playback`, `Views` (one refusal word). One node
  change: `LoopNode::setPosition`. A note for the sibling tickets is in the session
  group's notes folder.
- *The fixture.* `tests/fixtures/daw-project-before-transport.modular` was saved by
  `main`'s `save` at `a440f19` from a throwaway test, committed (`b531dd5`) before any
  writer change; `tests/fixtures/README.md` describes it.
- *Decided here* (DAW policy):
  - **Old projects open as they are**, not migrated on open: Open never changes a
    project unasked (ADR-0005). A bare timer is a transport for every lookup. The
    first `loop` that *sets something* upgrades it; `loop` alone prints `no loop` and
    changes nothing. `loop off` on an old project upgrades too, for one simple rule.
    The upgrade makes a new timer with the old one's tempo and position (a node
    cannot move between graphs), so undo gives back the old timer object and the file
    saves to its very bytes. The old timer's annotations leave with it.
  - **A fourth form,** `loop <start> <end> on|off`, sets both in one step, so the
    window's ruler drag (ticket 18) can stay one gesture, one line.
  - **A new project's loop** is bars 1 to 5, off. The end must be at least 1/16 beat
    after the start, the loop node's shortest range.
  - **Bounce renders the whole song once,** from beat 0 to the end of the last clip,
    as before: it switches the loop node off for the render and back afterwards. Same
    bytes with the loop on or off.
  - **The heard position.** While playing, the views read the loop node's position;
    stopped, the timer's. Play sets the loop node's published position to the timer's
    beat before the first block, and a seek while playing sets both, so `status` reads
    the new beat at once (a block already running may end on the old beat; the next
    one publishes the new). Stop sets the timer to the loop node's heard beat.
  - **Play and bounce find the timer by type,** not by the transport role: the one
    timer at the top level or directly inside a top-level supernode, and the one loop
    node beside it. ADR-0005 says no annotation changes what is heard, and the project
    file tests strip every annotation and expect the same bounce. Their refusal keeps
    its words, "exactly one timer and one main output", since that is what they look
    for. Views, rules and commands use the role.
  - **Rule 3's texts:** `project: needs exactly one transport, has N`, and for a
    supernode declaring the role, `transport: needs exactly one timer` / `loop node` /
    `transport output, has N`, `transport: its timer does not feed its loop node`,
    `transport: its loop node does not feed its output`. Rule 4's "not driven by the
    timer" keeps its words.
  - **While playing** `loop` alone prints, and a setting form answers `stop before
    editing`: the loop node's range and switch are plain settings set between blocks,
    and editing while playing is ticket 09's. Ticket 09 should drop that check in
    `LoopCommand.cpp` once its lock is in.
  - **Ids.** The transport supernode takes one top-level id where the timer took two
    (node and port), so every later top-level id is one lower: the existing tests'
    track ids moved from `#8`, `#10`, `#12` to `#7`, `#9`, `#11`. Clip ids are unchanged.
- *Red/green.* The shape tests failed first (no transport supernode). The loop
  command, upgrade, bounce and stepped-play tests were written right after the code
  they test rather than strictly before it; to check they bite, two lines were mutated
  (Stop not setting the heard beat; bounce not switching the loop off) and four tests
  failed. The rules tests for the widened rule passed on their first run. The project
  file suite's annotation-stripping test went red on the first design (Play and bounce
  by role), which is what moved them to the type-based lookup.
- *Evidence by item.* Shape: "a new project's transport is a supernode…", "the
  transport output feeds every track…" (`daw_transport_tests`). Rule 3: "the top level
  holds exactly one transport…", "a bare timer is the transport…", "a transport
  supernode holds one timer and one loop node…" (`daw_rules_tests`). Loop forms,
  refusals, undo: "loop prints the loop…", "a loop command that is not one of its
  forms changes nothing". Saved: "the loop's range and switch are saved…". Heard
  position, stop, play again, wraps vs bounce: "playing round the loop sounds as the
  bounce's passages…"; block sizes 7, 441, 500, 4096 at tempos 97 and 125: "playing
  round the loop is the same at several block sizes and tempos"; held note: "a note
  held at the loop's end…"; seek and tempo: "a seek while playing with the loop on…".
  Bounce: "bounce ignores the loop…". Old project: "…opens, plays and bounces as
  before", "…plays as its bounce", "the first loop command upgrades…", "a loop that
  only prints does not upgrade…", "…upgraded with the loop on, plays round it…". Fresh
  process: `daw_cli_tests`' view comparison runs `loop 2 4:3 on`. Docs: `docs/daw.md`
  ("The transport and the loop"), `docs/node-io.md`, `CONTEXT.md` (Transport).

**2026-12-04 — review.** `/mattpocock-skills:code-review` over `git diff
origin/main...HEAD` at `b883415`, Standards and Spec in parallel.

- *Standards.* No hard violation. Fixed: "node kind" read as "node type" (CONTEXT.md);
  `LoopNode`'s comment now says `position()`/`setPosition()` are safe beside
  `process()` and a running block may overwrite a seek once; the loop command says why
  it refuses while playing; an include order. Declined: renaming rule 4's "not driven
  by the timer" (churn in shared tests for no behaviour); one detector for "is a
  transport supernode" shared with `ViewData::known` (small, and `known` asks for
  shape as `transportOf` does). Noted: on a project that breaks rule 3 the role-based
  and type-based lookups can disagree (a transport with two loop nodes plays with no
  heard-beat on Stop; a timer inside a track refuses Play); rule 3 reports each, and
  the views show what plays. The id renumbering in `test_daw_session.cpp` is the
  largest shared-file change and may conflict with siblings; it is mechanical.
- *Spec.* No gap. Fixed: the upgraded old project is now stepped through Play with
  the loop on against its bounce, and the session-level wrap is now checked at four
  block sizes and two tempos. Scope beyond the ticket, each small and recorded above:
  the fourth `loop` form, `LoopNode::setPosition`, `loop` alone while playing.

**2026-12-04 — main merged.** `origin/main` at `7ce78c7` (tickets 08, 11 and 13)
merged in, no rebase.

- *Ids.* Ticket 13's solo node and strips moved a new project's ids again: tracks
  are now `#7`, `#12`, `#15` (main's `#8`, `#13`, `#16`, one lower for the transport
  supernode); clip ids are main's. Tests and `docs/daw.md` follow.
- *Not mechanical.* The view data's transport record carries both the loop and,
  while playing, the meter level: `transport playing position 4 loop off start 0
  end 16 level …`. The views know the transport and the solo node. Play's
  `afterBlock` (the meters) and the loop node travel together into the play loop.
  A mixer test that counted top-level supernodes as tracks now reads the tracks
  from the view.
- *The fixture's bytes.* Save now writes the clip's window (ticket 11), so an old
  project saved again no longer gives the fixture's very bytes. The tests that undo
  back to the bare timer now compare with the project saved as opened, as ticket
  13's old-project test does; the bounces are still the same bytes.
- *Both upgrades.* A new test opens the fixture (before the transport and before
  strips) and runs the first mixer command and the first `loop`, in either order:
  each upgrade goes with its own command, one step of undo each, the bounce stays
  the same bytes, and undoing both saves the as-opened bytes.
