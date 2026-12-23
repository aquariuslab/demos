# demos — canonical repository invariants

- `colonytech/demos` is the single canonical repository holding the interactive reversible instruments served on `aquariuslab.org` subdomains:
  - `water/` (`water.aquariuslab.org`)
  - `beach/` (`beach.aquariuslab.org`)
  - `brot/` (`brot.aquariuslab.org`)
  - `fluid/` (`fluid.aquariuslab.org`)
- `smoke` (`smoke.aquariuslab.org`) lives in `native/`, `cut/`, `tools/`, `proofs/` and `stack/`. `stack/` is copied from the upstream repositories at the commits of `stack.lock` and is never edited here. `make smoke` writes `site/smoke`; `make verify` runs every gate.
- lowercase public naming: `aquarius♒︎lab`, `aquarius water`, `aquarius beach`, `aquarius brot`, `aquarius fluid`, `colony.technology`, `colonytech`, `softspace`, `softerspace`, `liquidlight`.
- zero legacy ml frameworks, zero external analytics beacons, zero personal paths, zero internal receipts or credentials.
- preserve deterministic bit-exact `-O0 == -O3 == wasm32-simd128` builds and full reversible rewind in every instrument.
