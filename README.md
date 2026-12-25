<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/mark-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="assets/mark.svg">
  <img alt="demos" src="assets/mark.svg" width="112">
</picture>

# demos

six instruments on one boundary: smoke, beach, brot, fluid, water and mountain. each is one nested world written in [glean](https://git.colony.technology/glean). its cursor holds at most 4,096 bytes, and that cursor is all it keeps.

this branch holds the new stack. `main` serves the instruments that are live today.

## the graph comes first

[GRAPH.md](GRAPH.md) designates every action of all six before any of it is built. for each action it names the law, what the law is given, which entry of the boundary does it, what crosses the boundary, and the gate that checks it. `make graph` takes every gate against the files as they stand and prints the document. a node has no place to say that it is done.

the graph fixes the protocol. the builder has everything else: the numbers, the fns, the registers a world gives itself inside its cursor, the grain and the light.

## what it stands on

- [revertere harmonia](https://zenodo.org/records/25614284) gives the laws of reversible composition.
- [glean](https://datatracker.ietf.org/doc/html/draft-lmtlssss-glean) is the language. a law is written once and forward, and its way back is printed from it.
- [qbit](https://git.colony.technology/qbit) lays any state on nested coordinates and runs a program through one page of 4,096 bytes.
- [pbit](https://git.colony.technology/pbit) carries the instructions through one bank, a window at a time.

`stack/` holds these byte for byte at the commits in `stack.lock`.

## layout

```text
demos/
├─ graph.json  every node with its theorems, its two columns and its gate
├─ GRAPH.md    the same with every gate taken, printed by the tool
├─ law/        one nested world for each instrument, written in glean
├─ native/     the one engine, and what glean printed
├─ cut/        the page: one document, one script and one lane for all six
├─ stack/      glean, qbit and pbit at the commits in stack.lock
├─ tools/      the checker that reads a world's seal against the graph
└─ assets/     canonical mathematical mark
```

`law/`, `native/` and `cut/` fill as their nodes are built.

## run it

```sh
make lean            # glean and the stack's proofs, on lean 4.35.0
make stack           # every file of stack/ against its lock
make stack.journey   # qbit's own runner out and back through one page
make graph           # every gate, and GRAPH.md
```

use a c11 compiler, gmp, python 3, node, clang with wasm-ld and lean 4.35.0.
