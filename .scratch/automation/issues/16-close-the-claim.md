# 16: Close the claim

**What to build:** the claim's close, with the window still driving the DAW through
command text alone. See the [spec](../spec.md): the claim, "The window" (the replay
test) and Testing Decisions, "By hand".

**Project owner.** One window session with every new gesture replays from its console
log through `daw_cli --script` to the same project and bounce. The roadmap records the
claim as proved, and I try lanes, modulators, controllers and tempo in the window myself.

**Blocked by:** 10 (Lanes in the window), 11 (Time signatures in the window),
12 (The controller lane under the piano roll), 13 (The tempo lane in the window),
14 (Modulators in the window), 15 (The claim's demo).

**Status:** ready-for-agent

**Suggested model:** Opus.

**The replay test**

- [ ] The window's replay test grows to draw a lane, override and re-enable it, add a
      modulator, set a tempo point and a time signature, and draw a pedal block. Its
      console log still replays through `daw_cli --script` to the window's project file
      and bounce, byte for byte.
- [ ] The fresh-process comparison of `view` runs on that project.

**Records**

- [ ] The docs describe what was built: `docs/project-foundations.md`, `docs/daw.md`,
      `docs/daw-gui.md`, `docs/node-io.md`, `docs/graph-persistence.md`, ADR-0006's
      consequences and the `AGENTS.md` pointers to the roadmap and the current GUI.
- [ ] `docs/roadmap.md` records the claim under Proven with its close: the demo, its run
      against the block-latched kernel failing (15), `Node` and `valueAt`'s signature
      unchanged, and the purity check. Nothing else in the roadmap changes. The claim
      closes on the user's word.
- [ ] The kernel purity check and the window's one-way-in build check pass.

**By hand (the user)**

- [ ] The user tries lanes, overrides, modulators, a clip's pedal, the tempo lane and time
      signatures in the window on Windows, and judges how they look, feel and sound. What
      they find is recorded here; anything to fix becomes its own ticket.
- [ ] This ticket carries a short by-hand script for those tries, as the DAW window's
      close did: build and start, then a step per feature saying what to look and listen
      for.
