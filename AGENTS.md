# demos — canonical repository invariants

- this branch holds the new stack: six instruments on one boundary. `main` serves what is live. `aquariuslab/website` builds water, beach, brot and fluid from the revision of `main` pinned in `apex/worlds.json`, so nothing here changes what is live.
- `graph.json` designates every action before it is built. read `GRAPH.md` first. never write that a node is done: `make graph` works it out from the files as they stand. to change what is designated, change the graph in a commit of its own.
- an instrument is one nested world, `law/<name>.lean`, opened with `world <name> nested where`. its cursor is all it keeps. its laws are the ones the graph names, each given what the graph says, each an entry of the boundary or done by one. `tools/world.py` reads the seal against the graph.
- the boundary calls seven laws: `lays(across, down, f)`, `crosses(n)`, `touches(kind, x, y)`, `sees(x, y)`, `lights(x, y, under)`, `rests(x, y, span, since)` and `tells()`. it reads seven registers: `child[2]`, `t`, `wide`, `tall`, `fine`, `rec[2]` and `lit`.
- a clock is a law given `j` and done on the rungs of `crosses`. a record is a law done by `touches`. a reading is a fn: worked out from numbers and kept nowhere.
- everything the graph leaves open belongs to the builder: the numbers, the fns, the parts, the registers a world gives itself inside 4,096 bytes, the grain and the light. take it as far as it goes.
- a law is written once and forward. never write a way back by hand and never edit an `.inc`. `native/` holds the one engine, `cavity.c` and `cavity.h`, and what glean printed.
- name no law or fn after the engine's own words (`boot`, `date`, `cross`, `back`, `touch`, `band`, `line`), after qbit's (`plan`, `moveRoot`, `step`, `apply`, `commit`), or after a word of glean.
- `stack/` is copied from the upstream repositories at the commits of `stack.lock` and is never edited here.
- the page in `cut/` is the boundary and nothing more. it names no instrument, works nothing out and has no control of its own.
- a date is crossed on its rungs, never walked. looking moves nothing. erasure is proved and stays at the boundary. rates are measured and stand in their own column. never add the two.
- push to the forge, `git.colony.technology`. its mirror carries the branch to github.
- lowercase public naming: `aquarius♒︎lab`, `colony.technology`, `colonytech`, `softspace`, `softerspace`, `glean`, `qbit`, `pbit`.
- zero legacy ml frameworks, zero external analytics beacons, zero personal paths, zero internal receipts or credentials.
- preserve one digest at `-O0`, at `-O3` and in the module, and the full return of every instrument.
