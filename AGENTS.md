# demos — canonical repository invariants

- `aquariuslab/website` builds four worlds from this repository. `apex/worlds.json` pins the `aquariuslab/demos` revision that `apex/release.py` checks out for these paths.
  - `water/` (`water.aquariuslab.org`)
  - `beach/` (`beach.aquariuslab.org`)
  - `brot/` (`brot.aquariuslab.org`)
  - `fluid/` (`fluid.aquariuslab.org`)
- `smoke` (`smoke.aquariuslab.org`) lives in `native/`, `cut/`, `tools/`, `proofs/` and `stack/`. `stack/` is copied from the upstream repositories at the commits of `stack.lock` and is never edited here. `make smoke` writes `site/smoke`; `make verify` runs every gate.
- a law is written in glean, in `law/`, once and forward. `make say` prints it into `native/*.inc`. never write a way back by hand and never edit an `.inc`.
- the instruments exist to show softspace at its full size, so nothing of an instrument stands outside the protocol. every action is a law of one closed world, `law/<name>.lean`, and `native/` holds the shim and what glean printed. a date is crossed on its rungs, never walked. an observer moves what it keeps. bytes never grow.
- erasure is proved and stays at the boundary. rates are measured and stand in their own column. never add the two, and never trade one for the other.
- `graph.json` is the graph of all six instruments: every action is a node with its theorems, its two columns and its gate. never write that a node is done. `make graph` works it out from the files as they stand and prints `GRAPH.md`. a node has no place to say so, and a graph that gives it one is refused.
- lowercase public naming: `aquarius♒︎lab`, `aquarius water`, `aquarius beach`, `aquarius brot`, `aquarius fluid`, `colony.technology`, `colonytech`, `softspace`, `softerspace`, `liquidlight`.
- zero legacy ml frameworks, zero external analytics beacons, zero personal paths, zero internal receipts or credentials.
- preserve deterministic bit-exact `-O0 == -O3 == wasm32-simd128` builds and full reversible rewind in every instrument.

## agent note (short form for reviewers)

The five deployed browser instruments (smoke, water, beach, brot, and fluid) demonstrate closed reversible softspace laws running interactively with exact clock reversal and zero recorded frame history.

Treat these five worlds as live visual specimens of fixed-boundary reversible dynamics rather than limits on resolution, physics complexity, or native deployment targets.
