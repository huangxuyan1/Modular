# Value wires carry steps, and lines are drawn above the kernel

A value wire carries, for each block, the value it holds from the block's start and any
**steps** inside the block, each at its frame. A step means "from this frame on, the value
is these bytes". `valueAt(offset)` returns the value in force at that frame. The kernel
keeps the bytes opaque, as before, and nothing in it interpolates.

A line or a curve that a user draws is kept as the points the user drew, with each
segment's shape. The node that plays it turns it into steps on a grid fixed in stream
time: a lane writes them on its value wire, and the transport's loop node sends each
tempo step as an ordinary tempo anchor (ADR-0006).

```
drawn (saved)    ●────────────●          two points and a straight segment
played (heard)   ▁▂▃▄▅▆▇█                steps on the grid, each on its frame
```

The automation grilling asked how an automation lane reaches what is heard. Values were
block-latched, so a lane's change would land up to a block late and a bounce would depend
on the block size, which the kernel contract forbids. The contract had kept the offset in
`valueAt` for this (research 01 §3.2). The user framed the answer: internally a step, and
the app presents it as lines.

## Considered Options

**What carries a control.**

- **Block-latched values, as today.** Rejected: not block-size invariant once a value moves
  inside a song.
- **Audio-rate signals on audio wires**, as VCV Rack and Bitwig's modulators run. Rejected:
  no kernel change, but every control would move to audio, a plugin node would reduce a
  dense signal back to points, and held values such as text would still need value wires,
  so there would be two carriers.
- **Parameter events on an event wire**, as CLAP sends them. Rejected: a node would lose the
  held value it reads and keep its own instead.
- **Steps on value wires.** Chosen. The value domain keeps its held-value meaning and gains
  timing inside the block.

**What a step inside a block means.**

- **The kernel draws straight lines between points**, as VST3's parameter queues mean.
  Rejected: exact for straight segments with few points, but the kernel would learn that a
  value is a number.
- **One value per frame whenever it changes.** Rejected: audio by another name, and the
  heaviest.
- **A step held from its frame**, as a CLAP parameter event means. Chosen.

**How the tempo changes gradually** (ADR-0006 left ramps undesigned).

- **An anchor that also carries a slope**, from which every node that follows the beat
  works out its frames exactly. Rejected by the user: every follower would change.
- **Tempo steps, each an ordinary tempo anchor.** Chosen. No node that follows the beat
  changes.

**Which node plays the tempo points.** The grilling put them on the timer; the spec found
that the timer counts straight on past a loop's end and never learns the loop (DAW GUI
Q7), so after the first wrap it would read them at its own count, not at the beat heard.

- **The timer takes over the loop.** Rejected: it reverses the split ADR-0006 and the
  DAW GUI chose.
- **The timer keeps them, read at its own count.** Rejected: a loop over a tempo change
  plays its later passes at the wrong tempo.
- **The loop node, which knows the beat heard.** Chosen by the user. The timer keeps the
  hand-set tempo and the time signatures, and a loop node with no tempo lane and the loop
  off still passes every anchor unchanged.

## Consequences

- `valueAt`'s signature is unchanged and now honours its offset. `Node` is unchanged. The
  class is moderate: the value slot and the Engine's value wiring change, and nodes that
  read controls change inside.
- A node that reads only `valueAt(0)` stays block-latched and is not block-size invariant
  once its input steps inside a block. Every node that reads a control reads the steps.
- A node that drives a value wire still writes it every block (ADR-0011), and writes its
  steps beside that.
- How smooth a drawn line sounds depends on the grid and on the smoothing a reader already
  does, such as the gain node's 5 ms ramp.
- A saved project holds the points drawn, never the steps, which are generated signals.
- The grid's phase comes from stream time. A play and a bounce from the same start step
  alike. Plays from different starts may differ inside a ramp by less than one grid step.
- A hosted plugin receives a step as a CLAP parameter event, or as two VST3 points, the old
  value one frame before and the new value on the frame, since a single VST3 point would
  read as a ramp. (Amended 2026-12-16: this said two points at one offset, but VST3 keeps
  one point per offset.)
- The kernel learns no media word. Writes may still allocate, which is the realtime
  probe's open finding.
