# six instruments, one boundary

smoke, beach, brot, fluid, water and mountain exist to show one thing at its full size: everything seen is worked out inside one small fixed boundary, in registers that lose nothing, nested to any depth and crossed to any date. so every action of every instrument is a law of a closed world written in glean, or it is not there. a node below says what it does, what it needs, the theorems it stands on, what it erases at the boundary and what is measured of it. erasure is proved and stays at the boundary. rates are measured and stand in their own column. the two are never added. no node says that it is done: the tool works that out from the files as they stand, and a node passes only when everything it needs has passed.

9 of 197 pass. printed by `tools/graph.py` from `graph.json` (3a87d5261752), answers f2c6f5cf8060. no line of it is written by hand.

## what it stands on

| name | what it says |
|---|---|
| a0 | contraction of a flow. a reduced law exists on what an observer keeps exactly when the look respects the flow, and then the look after n steps is n reduced steps after the look. a finite boundary bounds what is kept (aquarius 2.2.0, theorem a0) |
| a1-a5 | a closed ellipsoid circulation solves the steady flow at every viscosity. each turn contracts to a circle with its own period, and with swirl it is a linear flow on a torus: a closed form at every time (theorems a1 to a5) |
| a9,a16,a17 | a ring of vessels has an exact modal flow, a rotation at its own rate in every mode. one clock runs every channel and the transform reads every channel exactly (theorems a9, a16, a17) |
| a10-a13 | a junction carries a trit, one bias selects the gate, and one fixed network computes every boolean function (theorems a10 to a13) |
| a14,a15,a22a | compute, copy and uncompute erases nothing, and vessel turns are bijections of the register (theorems a14, a15, a22a) |
| a19,c8.1 | switching at rest does no work, and with n nested channels behind one boundary the boundary's energy is the same for every n (theorem a19, corollary 8.1) |
| a20 | a bijective interior, an inner readout, overlays that uncompute with zero drift, and persistence through one quotient spine (theorem a20) |
| a21 | where a quiet tick acts as a rotor the ladder lifts, and n ticks are crossed in as many steps as n has ones (theorem a21) |
| a22b,a26 | a minimum over a kronecker sum is the sum of the minima, so 64 by 64 is read as 64 and 64. a mixed-radix bijection over 408,146,688 tuples, with exact pruning (theorems a22b, a26) |
| a23 | dyadic apertures partition the line with no gap and no overlap (theorem a23) |
| a24 | order-independent union and exact q64.64 conservation with carries (theorem a24) |
| softerspace | softspace nests to any depth, each level with its own signed clock. inverse error, restore error, interior erasure and disk bytes are zero at every depth (draft-lmtlssss-softspace-04, sections 3 and 5) |
| ledger | erasure, contraction, fanout, source coding and wall-plug power stand in separate columns and are never added (draft-lmtlssss-softspace-04, section 4) |
| entropy | the tight quantum query complexity of shannon entropy estimation at fixed additive precision (hyper-organization via bijective abilities, 1.2.0) |
| qbit.state | any state is laid on nested coordinates and recovered exactly at every depth (qbit f524b4e, proofs/lean/state.lean) |
| glean.returns | every law that loses nothing comes back to the bytes it left, on every world that fits it (glean, step.lean) |
| glean.nest | a law run in every world of a nest is a gate on qbit's coordinates, and its way back is the inverse gate, at every depth (glean, protocol.lean) |
| glean.ladder | n dates crossed on a ladder that lifts are n dates walked, in one rung for every one n is written with (glean, protocol.lean) |
| glean.rotor | a register turned by the same amount at every date lifts, is at any date in those rungs, and comes back (glean, protocol.lean) |
| glean.sight | where what an observer keeps has a law of its own, n steps of the world and then the look is the look and then n steps of what he keeps (glean, protocol.lean) |

## language

4 of 4 pass.

| node | what it does | needs | stands on | erased at the boundary | measured | gate says | |
|---|---|---|---|---|---|---|---|
| l.kernel | one theorem for every law: out and back is where it began |  | glean.returns | 0 bits |  | 1 of 1 files are the ones pinned; 5 of 5 theorems of stack/glean/step.lean stand on allowed axioms | pass |
| l.state | qbit's arbitrary state, held byte for byte at its commit |  | qbit.state | 0 bits |  | 1 of 1 files are the ones pinned; 6 of 6 theorems of stack/qbit/state.lean stand on allowed axioms | pass |
| l.protocol | nest, ladder, rotor and sight, each proved once for every law there will be | l.kernel, l.state | glean.nest, glean.ladder, glean.rotor, glean.sight | 0 bits, whatever the depth and the date |  | 1 of 1 files are the ones pinned; 7 of 7 theorems of stack/glean/protocol.lean stand on allowed axioms | pass |
| l.speak | the language itself: closed worlds, fns, laws that name what they are given, rungs, and the seal | l.protocol | glean.returns | 0 bits |  | 2 of 2 files are the ones pinned | pass |

## stack

5 of 5 pass.

| node | what it does | needs | stands on | erased at the boundary | measured | gate says | |
|---|---|---|---|---|---|---|---|
| k.liquidlight | liquidlight, held byte for byte at the commit the lock names |  | softerspace | 0 bits |  | 4 of 4 files are the ones pinned | pass |
| k.softshell | softshell, held byte for byte at the commit the lock names |  | softerspace | 0 bits |  | 2 of 2 files are the ones pinned | pass |
| k.softpoint | softpoint, held byte for byte at the commit the lock names |  | softerspace | 0 bits |  | 2 of 2 files are the ones pinned | pass |
| k.pbit | pbit, held byte for byte at the commit the lock names |  | softerspace | 0 bits |  | 2 of 2 files are the ones pinned | pass |
| k.qbit | qbit, held byte for byte at the commit the lock names |  | qbit.state | 0 bits |  | 3 of 3 files are the ones pinned | pass |

## boundary

0 of 11 pass.

| node | what it does | needs | stands on | erased at the boundary | measured | gate says | |
|---|---|---|---|---|---|---|---|
| o.shim | one shim for all six: the memory, and boot, date, cross, back, touch, band and line | l.speak | a19,c8.1, softerspace | what crosses here is all that is ever erased |  | native/cavity* finds 8 files, differing in native/cavity_dial.c, native/cavity_lens.c, native/cavity_link.c, native/cavity_shell.c, native/cavity_shim.c, native/ca | open |
| o.point | a touch comes in through softpoint and is laid in registers by a law | o.shim, k.softpoint | a14,a15,a22a, a19,c8.1 | one touch record in, the same whatever it sets going | bytes a touch | make -s boundary.touch did not say ^boundary: a touch in is [0-9]+ bytes, laid by a law and taken back$ (needs o.shim) | open |
| o.light | pixels go out through the liquidlight lattice, a band at a time, on any lane | o.shim, k.liquidlight | a20, a22b,a26 | one band of pixels out | rows a band | make -s boundary.band did not say ^boundary: a band out is [0-9]+ rows on any lane, 0 pixels differ$ (needs o.shim) | open |
| o.shell | the document is softshell's tree, one for all six | o.shim, k.softshell | a20 | one document out, once | bytes of document | make -s boundary.shell did not say ^boundary: one document of [0-9]+ bytes for all six$ (needs o.shim) | open |
| o.sites | registers are qbit registers: what a touch sets is a flipped site | o.shim, k.qbit, l.state | qbit.state | 0 bits |  | make -s boundary.sites did not say ^boundary: [0-9]+ sites, each touch a flip, returned to the byte$ (needs o.shim) | open |
| o.page | the page is the boundary and nothing more: one script and one lane for all six | o.shim | a19,c8.1 | what crosses here is all that is ever erased |  | cut/*.mjs finds 2 files (needs o.shim) | open |
| o.edge | edge to edge in safari: nothing is fixed over the view | o.page | ledger | nothing |  | position:\s*fixed is in 1 of 3 files: cut/smoke.html (needs o.page) | open |
| o.url | the address stays what it was: no action is written into it | o.page | ledger | nothing |  | location\.hash\s*=\|pushState\|replaceState is in 1 of 3 files: cut/cut.mjs (needs o.page) | open |
| o.mesh | no shader, no mesh, no framework and no beacon anywhere | o.page | ledger | nothing |  | getContext\(['\"]webgl\|createShader\|gl_FragColor\|from ['\"]three\|\breact\b\|googletagmanager\|gtag\(\|sendBeacon is in 0 of 25 files (needs o.page) | open |
| o.rate | no cap: a frame is asked whenever the screen can show one | o.page | ledger | nothing |  | 1000\s*/\s*60\|fps\s*[:=]\s*60\|maxFps\|frameCap is in 0 of 3 files (needs o.page) | open |
| o.native | native holds the shim and what glean printed, and not one file more | o.shim, s.alone, b.alone, r.alone, f.alone, w.alone, m.alone | glean.returns | 0 bits |  | native/* finds 22 files, differing in native/beach.inc, native/brot.inc, native/cavity_dial.c, native/cavity_lens.c, native/cavity_link.c, native/cavity_shell (needs o.shim, s.alone, b.alone, r.alone, f.alone, w.alone, m.alone) | open |

## smoke

0 of 32 pass.

| node | what it does | needs | stands on | erased at the boundary | measured | gate says | |
|---|---|---|---|---|---|---|---|
| s.world | the whole of smoke is one closed world: its registers, its fns and its laws, and nothing glean did not print | l.speak | glean.returns, qbit.state | 0 bits; every byte is a register's |  | law/smoke.lean is not written | open |
| s.air | the air is a nest of closed circulations, each a turn with its own clock | s.world | a1-a5, softerspace, glean.nest | 0 bits |  | law/smoke.lean is not written (needs s.world) | open |
| s.rungs | any date of the air is as many rungs away as it has ones | s.world, s.air | a21, glean.ladder, glean.rotor | 0 bits |  | law/smoke.lean is not written (needs s.world, s.air) | open |
| s.parcel | a parcel of smoke is an address in the nest. where it is at a date is worked out from the turns, and it is kept nowhere | s.world, s.air | a0, glean.sight | 0 bits |  | law/smoke.lean is not written (needs s.world, s.air) | open |
| s.rise | heat lifts it: the plume is a turn that rises at its own rate | s.world, s.air | a1-a5, a21 | 0 bits |  | law/smoke.lean is not written (needs s.world, s.air) | open |
| s.ember | the ember burns down the rod, faster on a draw | s.world | a14,a15,a22a | 0 bits |  | law/smoke.lean is not written (needs s.world) | open |
| s.rod | paper, tobacco and filter: every grain is an address on the rod, and what it is follows from where the ember has been | s.world, s.ember | a23, a0 | 0 bits |  | law/smoke.lean is not written (needs s.world, s.ember) | open |
| s.ash | ash breaks from the rod, falls with its weight and its momentum and rubs on the air. friction trades digits with the heat | s.world, s.rod | glean.returns, a24 | 0 bits |  | law/smoke.lean is not written (needs s.world, s.rod) | open |
| s.pull | hold to draw: the ember brightens and the smoke is pulled back into the cavity behind the view | s.world, s.air, s.ember | a1-a5, a19,c8.1 | 0 bits |  | law/smoke.lean is not written (needs s.world, s.air, s.ember) | open |
| s.puff | let go to puff: a ring is let out forward, a closed circulation set down at its date | s.world, s.pull | a1-a5, a14,a15,a22a | 0 bits |  | law/smoke.lean is not written (needs s.world, s.pull) | open |
| s.again | a pull taken up again before the last puff has settled joins it. nothing drops to the bottom between | s.world, s.puff | glean.returns | 0 bits | dates between pulls | make -s smoke.again did not say ^smoke: a second pull [0-9]+ dates after the first joins it, returned to the byte$ (needs s.world, s.puff) | open |
| s.tap | tap the rod and the ash lets go | s.world, s.ash | a10-a13 | 0 bits |  | law/smoke.lean is not written (needs s.world, s.ash) | open |
| s.view | drag turns the view and two fingers move and scale it. the view is registers like any other | s.world | glean.rotor | 0 bits |  | law/smoke.lean is not written (needs s.world) | open |
| s.hand | a touch is laid in registers at its date, and what it began is undone when it has left the view | s.world, s.pull, s.puff, s.tap, s.view | a14,a15,a22a, a19,c8.1 | one touch record in, the same whatever it sets going |  | law/smoke.lean is not written (needs s.world, s.pull, s.puff, s.tap, s.view) | open |
| s.sight | every pixel is an observer. it keeps what crosses its own ray, and that is moved. the rest of the world is not | s.world, s.parcel, s.rod, s.ash, s.view | a0, glean.sight, a22b,a26 | one band of pixels out |  | law/smoke.lean is not written (needs s.world, s.parcel, s.rod, s.ash, s.view) | open |
| s.light | light through smoke and off the ember: what a ray keeps settles to a colour in the lattice | s.world, s.sight | a20, a22b,a26 | one band of pixels out |  | law/smoke.lean is not written (needs s.world, s.sight) | open |
| s.entropy | the entropy of the smoke, read off its registers by the estimator | s.world, s.parcel | entropy | 0 bits |  | law/smoke.lean is not written (needs s.world, s.parcel) | open |
| s.line | the top line: frames a second, bytes on silicon, contact points, and nothing else | s.world, s.sight | ledger | three numbers out | bytes and contact points | make -s smoke.line did not say ^smoke: the line reads [0-9]+ kb and [0-9,]+ contact points$ (needs s.world, s.sight) | open |
| s.printed | native/smoke.inc is, byte for byte, what the law prints today | s.air, s.rungs, s.parcel, s.rise, s.ember, s.rod, s.ash, s.pull, s.puff, s.again, s.tap, s.view, s.hand, s.sight, s.light, s.entropy, s.line | glean.returns | 0 bits |  | native/smoke.inc is not printed from law/smoke.lean (needs s.air, s.rungs, s.parcel, s.rise, s.ember, s.rod, s.ash, s.pull, s.puff, s.again, s.tap, s.view, s.hand, s.sight, s.light, s.entropy, s.line) | open |
| s.alone | nothing of smoke is written by hand: what glean printed is all there is of it in native | s.printed, o.shim | glean.returns | 0 bits |  | native/smoke* finds 13 files, differing in native/smoke.h, native/smoke.inc, native/smoke_ash.c, native/smoke_ash.inc, native/smoke_body.c, native/smoke_body.h, na (needs s.printed, o.shim) | open |
| s.return | out and back with no tape: the same laws taken back return every byte | s.alone | glean.returns, a14,a15,a22a | 0 bits | dates out and back, native | make -s smoke.return did not say ^smoke: [0-9]+ dates out and back, returned to the byte$ (needs s.alone) | open |
| s.true | every number the theorem asks of the run is looked at, and none is wrong | s.alone | glean.returns | 0 bits | numbers asked | make -s smoke.true did not say ^smoke: [0-9]+ numbers were asked for and 0 of them were wrong$ (needs s.alone) | open |
| s.digest | one digest at -O3, at -O0, with every number looked at, and in the module | s.return | glean.returns | 0 bits | the digest | make -s smoke.digest did not say ^smoke: one digest on four builds [0-9a-f]{32}$ (needs s.return) | open |
| s.far | date 10^18 and back, in the bytes it began with | s.return | a21, glean.ladder, softerspace | 0 bits at any date | bytes at date 10^18 | make -s smoke.far did not say ^smoke: date 10\^18 and back in [0-9]+ bytes, returned to the byte$ (needs s.return) | open |
| s.work | a frame is the same work at any date: the date is crossed, never walked | s.far | a21, glean.ladder, glean.sight | 0 bits | register moves a frame | make -s smoke.work did not say ^smoke: [0-9]+ moves a frame at date 10\^3 and the same at date 10\^15$ (needs s.far) | open |
| s.fixed | a million touches in and back out, in the bytes it began with | s.return, s.hand | a19,c8.1, softerspace | a touch record in and the same record out, for every touch; nothing else at any depth | bytes | make -s smoke.fixed did not say ^smoke: 10\^6 touches in and back in [0-9]+ bytes, returned to the byte$ (needs s.return, s.hand) | open |
| s.rest | every pixel at its own rate: where nothing an observer keeps has changed, nothing is asked | s.return, o.light | a0, glean.sight | 0 bits, and no band out | pixels asked at rest | make -s smoke.rest did not say ^smoke: at rest 0 pixels are asked for$ (needs s.return, o.light) | open |
| s.lanes | any lane may take any band, and the picture is the same | s.return, o.light | a24 | 0 bits | pixels that differ | make -s smoke.lanes did not say ^smoke: 0 pixels differ on 1, 2, 3 and 6 lanes$ (needs s.return, o.light) | open |
| s.frame | a full frame of the phone inside one tick of its screen | s.lanes, s.work | ledger | one frame out | ms a frame, native on m6. the phone's own rate is read on the phone | make -s smoke.frame did not say ^smoke: [0-9.]+ ms a frame at 1290x2796 on [0-9]+ lanes, within 8\.33$ (needs s.lanes, s.work) | open |
| s.module | the module takes nothing in, gives out the boundary alone and keeps its memory fixed | s.digest | a19,c8.1 | what crosses here is all that is ever erased | bytes of module | 169,343 bytes of 200,000, takes 0 in, gives 30 out and cavity_bytes, cavity_mount, cavity_order, cavity_answer, cavity_log, cavity_law, cavity_sight, cavity_sight_n, cavity_sight_room, cavity_light_open, cavity_light_band, cavity_light_close, cavity_spent, cavity_plane, cavity_open, cavity_clear, cavity_link, cavity_arrive, cavity_key, cavity_wheel, cavity_answers, cavity_rate, cavity_ordered, cavity_called, cavity_text, cavity_text_n, cavity_told, cavity_told_node, cavity_cut unlisted, memory not fixed (needs s.digest) | open |
| s.all | document, lane and module: all of it within 200,000 bytes | s.module, o.shell, o.page | ledger | nothing | bytes in all | make -s smoke.bytes did not say ^smoke: [0-9]+ bytes in all, within 200000$ (needs s.module, o.shell, o.page) | open |
| s.live | what is live is the module built here | s.true, s.fixed, s.rest, s.frame, s.all, o.point, o.sites, o.edge, o.url, o.mesh, o.rate | ledger | nothing | the module the host serves | smoke: live serves 7c2ab01f57a6, the module built here (needs s.true, s.fixed, s.rest, s.frame, s.all, o.point, o.sites, o.edge, o.url, o.mesh, o.rate) | open |

## beach

0 of 32 pass.

| node | what it does | needs | stands on | erased at the boundary | measured | gate says | |
|---|---|---|---|---|---|---|---|
| b.world | the whole of beach is one closed world: its registers, its fns and its laws, and nothing glean did not print | l.speak | glean.returns, qbit.state | 0 bits; every byte is a register's |  | law/beach.lean is not written | open |
| b.sea | the sea is a ring of modes, each a rotation at its own rate | b.world | a9,a16,a17, glean.rotor | 0 bits |  | law/beach.lean is not written (needs b.world) | open |
| b.rungs | any date of the sea is as many rungs away as it has ones | b.world, b.sea | a21, glean.ladder, glean.rotor | 0 bits |  | law/beach.lean is not written (needs b.world, b.sea) | open |
| b.break | a swell that outgrows its depth breaks. what overflows is carried into the sheet, exactly | b.world, b.sea | a10-a13, a24 | 0 bits |  | law/beach.lean is not written (needs b.world, b.sea) | open |
| b.sheet | the sheet runs up the sand with all of its friction and is undone out at sea while the next ones break | b.world, b.break | a14,a15,a22a, glean.returns | 0 bits |  | law/beach.lean is not written (needs b.world, b.break) | open |
| b.foam | foam is bubbles, each a contact particle born at the break and popped as a carry | b.world, b.break | a10-a13, a24 | 0 bits |  | law/beach.lean is not written (needs b.world, b.break) | open |
| b.sand | every grain of sand is an address. quadrillions are laid by halving, with no gap and no overlap, and kept nowhere | b.world | a23, a0, a22b,a26 | 0 bits |  | law/beach.lean is not written (needs b.world) | open |
| b.wet | water darkens the sand it has covered, and the sand drains at its own rate | b.world, b.sheet, b.sand | glean.rotor, a24 | 0 bits |  | law/beach.lean is not written (needs b.world, b.sheet, b.sand) | open |
| b.drip | wet sand let fall from the hand lands as grains and stacks: the castle | b.world, b.sand | a24, a23 | 0 bits |  | law/beach.lean is not written (needs b.world, b.sand) | open |
| b.wear | the sea wears what it reaches, trading digits with the heat | b.world, b.sheet, b.drip | glean.returns, a24 | 0 bits |  | law/beach.lean is not written (needs b.world, b.sheet, b.drip) | open |
| b.sky | sun, sky and cloud turn on their own clocks | b.world | a1-a5, a21 | 0 bits |  | law/beach.lean is not written (needs b.world) | open |
| b.draw | a hand draws the sea back | b.world, b.sea | a9,a16,a17 | 0 bits |  | law/beach.lean is not written (needs b.world, b.sea) | open |
| b.send | and lets it go as a wave | b.world, b.draw | a9,a16,a17 | 0 bits |  | law/beach.lean is not written (needs b.world, b.draw) | open |
| b.dig | a finger digs the sand and smooths it | b.world, b.sand | a24 | 0 bits |  | law/beach.lean is not written (needs b.world, b.sand) | open |
| b.hand | a touch is laid in registers at its date, and what it began is undone when it has left the view | b.world, b.draw, b.send, b.dig, b.drip | a14,a15,a22a, a19,c8.1 | one touch record in, the same whatever it sets going |  | law/beach.lean is not written (needs b.world, b.draw, b.send, b.dig, b.drip) | open |
| b.sight | every pixel is an observer: sea, sheet, foam, sand and castle are asked for where its ray meets them, and nowhere else | b.world, b.sea, b.sheet, b.foam, b.sand, b.wet, b.drip, b.sky | a0, glean.sight, a22b,a26 | one band of pixels out |  | law/beach.lean is not written (needs b.world, b.sea, b.sheet, b.foam, b.sand, b.wet, b.drip, b.sky) | open |
| b.light | sun on water, the sheen of wet sand, the castle mirrored in it | b.world, b.sight | a20, a22b,a26 | one band of pixels out |  | law/beach.lean is not written (needs b.world, b.sight) | open |
| b.line | the top line: frames a second, bytes on silicon, contact points, and nothing else | b.world, b.sight | ledger | three numbers out | bytes and contact points | make -s beach.line did not say ^beach: the line reads [0-9]+ kb and [0-9,]+ contact points$ (needs b.world, b.sight) | open |
| b.printed | native/beach.inc is, byte for byte, what the law prints today | b.sea, b.rungs, b.break, b.sheet, b.foam, b.sand, b.wet, b.drip, b.wear, b.sky, b.draw, b.send, b.dig, b.hand, b.sight, b.light, b.line | glean.returns | 0 bits |  | native/beach.inc is not printed from law/beach.lean (needs b.sea, b.rungs, b.break, b.sheet, b.foam, b.sand, b.wet, b.drip, b.wear, b.sky, b.draw, b.send, b.dig, b.hand, b.sight, b.light, b.line) | open |
| b.alone | nothing of beach is written by hand: what glean printed is all there is of it in native | b.printed, o.shim | glean.returns | 0 bits |  | native/beach* finds 0 files, differing in native/beach.inc (needs b.printed, o.shim) | open |
| b.return | out and back with no tape: the same laws taken back return every byte | b.alone | glean.returns, a14,a15,a22a | 0 bits | dates out and back, native | make -s beach.return did not say ^beach: [0-9]+ dates out and back, returned to the byte$ (needs b.alone) | open |
| b.true | every number the theorem asks of the run is looked at, and none is wrong | b.alone | glean.returns | 0 bits | numbers asked | make -s beach.true did not say ^beach: [0-9]+ numbers were asked for and 0 of them were wrong$ (needs b.alone) | open |
| b.digest | one digest at -O3, at -O0, with every number looked at, and in the module | b.return | glean.returns | 0 bits | the digest | make -s beach.digest did not say ^beach: one digest on four builds [0-9a-f]{32}$ (needs b.return) | open |
| b.far | date 10^18 and back, in the bytes it began with | b.return | a21, glean.ladder, softerspace | 0 bits at any date | bytes at date 10^18 | make -s beach.far did not say ^beach: date 10\^18 and back in [0-9]+ bytes, returned to the byte$ (needs b.return) | open |
| b.work | a frame is the same work at any date: the date is crossed, never walked | b.far | a21, glean.ladder, glean.sight | 0 bits | register moves a frame | make -s beach.work did not say ^beach: [0-9]+ moves a frame at date 10\^3 and the same at date 10\^15$ (needs b.far) | open |
| b.fixed | a million touches in and back out, in the bytes it began with | b.return, b.hand | a19,c8.1, softerspace | a touch record in and the same record out, for every touch; nothing else at any depth | bytes | make -s beach.fixed did not say ^beach: 10\^6 touches in and back in [0-9]+ bytes, returned to the byte$ (needs b.return, b.hand) | open |
| b.rest | every pixel at its own rate: where nothing an observer keeps has changed, nothing is asked | b.return, o.light | a0, glean.sight | 0 bits, and no band out | pixels asked at rest | make -s beach.rest did not say ^beach: at rest 0 pixels are asked for$ (needs b.return, o.light) | open |
| b.lanes | any lane may take any band, and the picture is the same | b.return, o.light | a24 | 0 bits | pixels that differ | make -s beach.lanes did not say ^beach: 0 pixels differ on 1, 2, 3 and 6 lanes$ (needs b.return, o.light) | open |
| b.frame | a full frame of the phone inside one tick of its screen | b.lanes, b.work | ledger | one frame out | ms a frame, native on m6. the phone's own rate is read on the phone | make -s beach.frame did not say ^beach: [0-9.]+ ms a frame at 1290x2796 on [0-9]+ lanes, within 8\.33$ (needs b.lanes, b.work) | open |
| b.module | the module takes nothing in, gives out the boundary alone and keeps its memory fixed | b.digest | a19,c8.1 | what crosses here is all that is ever erased | bytes of module | site/beach/beach.*.wasm finds 0 modules (needs b.digest) | open |
| b.all | document, lane and module: all of it within 200,000 bytes | b.module, o.shell, o.page | ledger | nothing | bytes in all | make -s beach.bytes did not say ^beach: [0-9]+ bytes in all, within 200000$ (needs b.module, o.shell, o.page) | open |
| b.live | what is live is the module built here | b.true, b.fixed, b.rest, b.frame, b.all, o.point, o.sites, o.edge, o.url, o.mesh, o.rate | ledger | nothing | the module the host serves | node tools/live.mjs beach did not say ^beach: live serves [0-9a-f]{12}, the module built here$ (needs b.true, b.fixed, b.rest, b.frame, b.all, o.point, o.sites, o.edge, o.url, o.mesh, o.rate) | open |

## brot

0 of 25 pass.

| node | what it does | needs | stands on | erased at the boundary | measured | gate says | |
|---|---|---|---|---|---|---|---|
| r.world | the whole of brot is one closed world: its registers, its fns and its laws, and nothing glean did not print | l.speak | glean.returns, qbit.state | 0 bits; every byte is a register's |  | law/brot.lean is not written | open |
| r.point | a pixel is a point of the plane written to any depth: each level of the nest is one more limb, with its own carry | r.world | softerspace, a24, glean.nest | 0 bits |  | law/brot.lean is not written (needs r.world) | open |
| r.orbit | the orbit is worked forward, its count is copied out, and the orbit is taken back. nothing of it is left | r.world, r.point | a14,a15,a22a | 0 bits |  | law/brot.lean is not written (needs r.world, r.point) | open |
| r.near | one orbit is kept. every other pixel is a small difference from it, with a law of its own | r.world, r.orbit | a0, glean.sight | 0 bits |  | law/brot.lean is not written (needs r.world, r.orbit) | open |
| r.rungs | that law lifts, so long stretches of an orbit are crossed on rungs | r.world, r.near | a21, glean.ladder | 0 bits |  | law/brot.lean is not written (needs r.world, r.near) | open |
| r.dive | zoom is a rotor on the scale: any depth is as near as any other, in or out | r.world, r.point | a21, glean.rotor, softerspace | 0 bits |  | law/brot.lean is not written (needs r.world, r.point) | open |
| r.tint | colour turns with the count on its own clock | r.world, r.orbit | glean.rotor | 0 bits |  | law/brot.lean is not written (needs r.world, r.orbit) | open |
| r.hand | pinch to dive, drag to move, tap to fall toward a point. each is laid in registers at its date | r.world, r.dive | a14,a15,a22a, a19,c8.1 | one touch record in, the same whatever it sets going |  | law/brot.lean is not written (needs r.world, r.dive) | open |
| r.sight | every pixel is an observer and keeps its own difference: a pixel whose count is settled is not asked again | r.world, r.near, r.rungs, r.tint | a0, glean.sight | one band of pixels out |  | law/brot.lean is not written (needs r.world, r.near, r.rungs, r.tint) | open |
| r.deep | a dive past 10^300 and back out to where it began | r.world, r.dive, r.sight | softerspace, glean.nest | 0 bits | the depth reached | make -s brot.deep did not say ^brot: scale 10\^-[0-9]+ and back in [0-9]+ bytes, returned to the byte$ (needs r.world, r.dive, r.sight) | open |
| r.line | the top line: frames a second, bytes on silicon, contact points, and nothing else | r.world, r.sight | ledger | three numbers out | bytes and contact points | make -s brot.line did not say ^brot: the line reads [0-9]+ kb and [0-9,]+ contact points$ (needs r.world, r.sight) | open |
| r.printed | native/brot.inc is, byte for byte, what the law prints today | r.point, r.orbit, r.near, r.rungs, r.dive, r.tint, r.hand, r.sight, r.deep, r.line | glean.returns | 0 bits |  | native/brot.inc is not printed from law/brot.lean (needs r.point, r.orbit, r.near, r.rungs, r.dive, r.tint, r.hand, r.sight, r.deep, r.line) | open |
| r.alone | nothing of brot is written by hand: what glean printed is all there is of it in native | r.printed, o.shim | glean.returns | 0 bits |  | native/brot* finds 0 files, differing in native/brot.inc (needs r.printed, o.shim) | open |
| r.return | out and back with no tape: the same laws taken back return every byte | r.alone | glean.returns, a14,a15,a22a | 0 bits | dates out and back, native | make -s brot.return did not say ^brot: [0-9]+ dates out and back, returned to the byte$ (needs r.alone) | open |
| r.true | every number the theorem asks of the run is looked at, and none is wrong | r.alone | glean.returns | 0 bits | numbers asked | make -s brot.true did not say ^brot: [0-9]+ numbers were asked for and 0 of them were wrong$ (needs r.alone) | open |
| r.digest | one digest at -O3, at -O0, with every number looked at, and in the module | r.return | glean.returns | 0 bits | the digest | make -s brot.digest did not say ^brot: one digest on four builds [0-9a-f]{32}$ (needs r.return) | open |
| r.far | date 10^18 and back, in the bytes it began with | r.return | a21, glean.ladder, softerspace | 0 bits at any date | bytes at date 10^18 | make -s brot.far did not say ^brot: date 10\^18 and back in [0-9]+ bytes, returned to the byte$ (needs r.return) | open |
| r.work | a frame is the same work at any date: the date is crossed, never walked | r.far | a21, glean.ladder, glean.sight | 0 bits | register moves a frame | make -s brot.work did not say ^brot: [0-9]+ moves a frame at date 10\^3 and the same at date 10\^15$ (needs r.far) | open |
| r.fixed | a million touches in and back out, in the bytes it began with | r.return, r.hand | a19,c8.1, softerspace | a touch record in and the same record out, for every touch; nothing else at any depth | bytes | make -s brot.fixed did not say ^brot: 10\^6 touches in and back in [0-9]+ bytes, returned to the byte$ (needs r.return, r.hand) | open |
| r.rest | every pixel at its own rate: where nothing an observer keeps has changed, nothing is asked | r.return, o.light | a0, glean.sight | 0 bits, and no band out | pixels asked at rest | make -s brot.rest did not say ^brot: at rest 0 pixels are asked for$ (needs r.return, o.light) | open |
| r.lanes | any lane may take any band, and the picture is the same | r.return, o.light | a24 | 0 bits | pixels that differ | make -s brot.lanes did not say ^brot: 0 pixels differ on 1, 2, 3 and 6 lanes$ (needs r.return, o.light) | open |
| r.frame | a full frame of the phone inside one tick of its screen | r.lanes, r.work | ledger | one frame out | ms a frame, native on m6. the phone's own rate is read on the phone | make -s brot.frame did not say ^brot: [0-9.]+ ms a frame at 1290x2796 on [0-9]+ lanes, within 8\.33$ (needs r.lanes, r.work) | open |
| r.module | the module takes nothing in, gives out the boundary alone and keeps its memory fixed | r.digest | a19,c8.1 | what crosses here is all that is ever erased | bytes of module | site/brot/brot.*.wasm finds 0 modules (needs r.digest) | open |
| r.all | document, lane and module: all of it within 200,000 bytes | r.module, o.shell, o.page | ledger | nothing | bytes in all | make -s brot.bytes did not say ^brot: [0-9]+ bytes in all, within 200000$ (needs r.module, o.shell, o.page) | open |
| r.live | what is live is the module built here | r.true, r.fixed, r.rest, r.frame, r.all, o.point, o.sites, o.edge, o.url, o.mesh, o.rate | ledger | nothing | the module the host serves | node tools/live.mjs brot did not say ^brot: live serves [0-9a-f]{12}, the module built here$ (needs r.true, r.fixed, r.rest, r.frame, r.all, o.point, o.sites, o.edge, o.url, o.mesh, o.rate) | open |

## fluid

0 of 26 pass.

| node | what it does | needs | stands on | erased at the boundary | measured | gate says | |
|---|---|---|---|---|---|---|---|
| f.world | the whole of fluid is one closed world: its registers, its fns and its laws, and nothing glean did not print | l.speak | glean.returns, qbit.state | 0 bits; every byte is a register's |  | law/fluid.lean is not written | open |
| f.flow | the flow is a nest of closed circulations. it has no divergence by what it is, and no pressure is solved for | f.world | a1-a5, softerspace, glean.nest | 0 bits |  | law/fluid.lean is not written (needs f.world) | open |
| f.rungs | any date of the flow is as many rungs away as it has ones | f.world, f.flow | a21, glean.ladder, glean.rotor | 0 bits |  | law/fluid.lean is not written (needs f.world, f.flow) | open |
| f.stir | a stroke of the finger sets a circulation down at its date | f.world, f.flow | a1-a5, a14,a15,a22a | 0 bits |  | law/fluid.lean is not written (needs f.world, f.flow) | open |
| f.dye | dye is an address carried by the turns: an observer asks where his point came from | f.world, f.flow | a0, glean.sight | 0 bits |  | law/fluid.lean is not written (needs f.world, f.flow) | open |
| f.drop | a tap lets a drop of dye in | f.world, f.dye | a14,a15,a22a | 0 bits |  | law/fluid.lean is not written (needs f.world, f.dye) | open |
| f.thick | viscosity slows every turn at its own rate, and the heat keeps the digits | f.world, f.flow | a1-a5, glean.returns | 0 bits |  | law/fluid.lean is not written (needs f.world, f.flow) | open |
| f.wall | the edge of the glass is each turn's mirror | f.world, f.flow | a1-a5 | 0 bits |  | law/fluid.lean is not written (needs f.world, f.flow) | open |
| f.hand | a touch is laid in registers at its date, and what it began is undone when it has left the view | f.world, f.stir, f.drop | a14,a15,a22a, a19,c8.1 | one touch record in, the same whatever it sets going |  | law/fluid.lean is not written (needs f.world, f.stir, f.drop) | open |
| f.sight | every pixel is an observer: it asks where its own point of dye came from, and nothing else is moved | f.world, f.dye, f.wall | a0, glean.sight, a22b,a26 | one band of pixels out |  | law/fluid.lean is not written (needs f.world, f.dye, f.wall) | open |
| f.light | dye settles to colour in the lattice, thin where it has been stretched | f.world, f.sight | a20 | one band of pixels out |  | law/fluid.lean is not written (needs f.world, f.sight) | open |
| f.line | the top line: frames a second, bytes on silicon, contact points, and nothing else | f.world, f.sight | ledger | three numbers out | bytes and contact points | make -s fluid.line did not say ^fluid: the line reads [0-9]+ kb and [0-9,]+ contact points$ (needs f.world, f.sight) | open |
| f.printed | native/fluid.inc is, byte for byte, what the law prints today | f.flow, f.rungs, f.stir, f.dye, f.drop, f.thick, f.wall, f.hand, f.sight, f.light, f.line | glean.returns | 0 bits |  | native/fluid.inc is not printed from law/fluid.lean (needs f.flow, f.rungs, f.stir, f.dye, f.drop, f.thick, f.wall, f.hand, f.sight, f.light, f.line) | open |
| f.alone | nothing of fluid is written by hand: what glean printed is all there is of it in native | f.printed, o.shim | glean.returns | 0 bits |  | native/fluid* finds 0 files, differing in native/fluid.inc (needs f.printed, o.shim) | open |
| f.return | out and back with no tape: the same laws taken back return every byte | f.alone | glean.returns, a14,a15,a22a | 0 bits | dates out and back, native | make -s fluid.return did not say ^fluid: [0-9]+ dates out and back, returned to the byte$ (needs f.alone) | open |
| f.true | every number the theorem asks of the run is looked at, and none is wrong | f.alone | glean.returns | 0 bits | numbers asked | make -s fluid.true did not say ^fluid: [0-9]+ numbers were asked for and 0 of them were wrong$ (needs f.alone) | open |
| f.digest | one digest at -O3, at -O0, with every number looked at, and in the module | f.return | glean.returns | 0 bits | the digest | make -s fluid.digest did not say ^fluid: one digest on four builds [0-9a-f]{32}$ (needs f.return) | open |
| f.far | date 10^18 and back, in the bytes it began with | f.return | a21, glean.ladder, softerspace | 0 bits at any date | bytes at date 10^18 | make -s fluid.far did not say ^fluid: date 10\^18 and back in [0-9]+ bytes, returned to the byte$ (needs f.return) | open |
| f.work | a frame is the same work at any date: the date is crossed, never walked | f.far | a21, glean.ladder, glean.sight | 0 bits | register moves a frame | make -s fluid.work did not say ^fluid: [0-9]+ moves a frame at date 10\^3 and the same at date 10\^15$ (needs f.far) | open |
| f.fixed | a million touches in and back out, in the bytes it began with | f.return, f.hand | a19,c8.1, softerspace | a touch record in and the same record out, for every touch; nothing else at any depth | bytes | make -s fluid.fixed did not say ^fluid: 10\^6 touches in and back in [0-9]+ bytes, returned to the byte$ (needs f.return, f.hand) | open |
| f.rest | every pixel at its own rate: where nothing an observer keeps has changed, nothing is asked | f.return, o.light | a0, glean.sight | 0 bits, and no band out | pixels asked at rest | make -s fluid.rest did not say ^fluid: at rest 0 pixels are asked for$ (needs f.return, o.light) | open |
| f.lanes | any lane may take any band, and the picture is the same | f.return, o.light | a24 | 0 bits | pixels that differ | make -s fluid.lanes did not say ^fluid: 0 pixels differ on 1, 2, 3 and 6 lanes$ (needs f.return, o.light) | open |
| f.frame | a full frame of the phone inside one tick of its screen | f.lanes, f.work | ledger | one frame out | ms a frame, native on m6. the phone's own rate is read on the phone | make -s fluid.frame did not say ^fluid: [0-9.]+ ms a frame at 1290x2796 on [0-9]+ lanes, within 8\.33$ (needs f.lanes, f.work) | open |
| f.module | the module takes nothing in, gives out the boundary alone and keeps its memory fixed | f.digest | a19,c8.1 | what crosses here is all that is ever erased | bytes of module | site/fluid/fluid.*.wasm finds 0 modules (needs f.digest) | open |
| f.all | document, lane and module: all of it within 200,000 bytes | f.module, o.shell, o.page | ledger | nothing | bytes in all | make -s fluid.bytes did not say ^fluid: [0-9]+ bytes in all, within 200000$ (needs f.module, o.shell, o.page) | open |
| f.live | what is live is the module built here | f.true, f.fixed, f.rest, f.frame, f.all, o.point, o.sites, o.edge, o.url, o.mesh, o.rate | ledger | nothing | the module the host serves | node tools/live.mjs fluid did not say ^fluid: live serves [0-9a-f]{12}, the module built here$ (needs f.true, f.fixed, f.rest, f.frame, f.all, o.point, o.sites, o.edge, o.url, o.mesh, o.rate) | open |

## water

0 of 27 pass.

| node | what it does | needs | stands on | erased at the boundary | measured | gate says | |
|---|---|---|---|---|---|---|---|
| w.world | the whole of water is one closed world: its registers, its fns and its laws, and nothing glean did not print | l.speak | glean.returns, qbit.state | 0 bits; every byte is a register's |  | law/water.lean is not written | open |
| w.modes | the surface is a ring of modes, each a rotation at its own rate | w.world | a9,a16,a17, glean.rotor | 0 bits |  | law/water.lean is not written (needs w.world) | open |
| w.rungs | any date of the surface is as many rungs away as it has ones | w.world, w.modes | a21, glean.ladder, glean.rotor | 0 bits |  | law/water.lean is not written (needs w.world, w.modes) | open |
| w.read | the height under a pixel is a sum over two rings, read as 64 and 64 and never as 64 by 64 | w.world, w.modes | a22b,a26, a9,a16,a17 | 0 bits |  | law/water.lean is not written (needs w.world, w.modes) | open |
| w.touch | a touch gives its height to the modes at its date | w.world, w.modes | a9,a16,a17, a14,a15,a22a | 0 bits |  | law/water.lean is not written (needs w.world, w.modes) | open |
| w.wake | a dragged finger leaves a wake | w.world, w.touch | a9,a16,a17 | 0 bits |  | law/water.lean is not written (needs w.world, w.touch) | open |
| w.drop | a drop falls, rings and rebounds | w.world, w.modes | a10-a13, a24 | 0 bits |  | law/water.lean is not written (needs w.world, w.modes) | open |
| w.damp | ripples die into heat, and the heat keeps the digits | w.world, w.modes | glean.returns, a24 | 0 bits |  | law/water.lean is not written (needs w.world, w.modes) | open |
| w.floor | the floor of the pool: every tile and grain an address, kept nowhere | w.world | a23, a0 | 0 bits |  | law/water.lean is not written (needs w.world) | open |
| w.bend | light bends at the surface by its slope and gathers into caustics on the floor | w.world, w.read, w.floor | a22b,a26 | one band of pixels out |  | law/water.lean is not written (needs w.world, w.read, w.floor) | open |
| w.hand | a touch is laid in registers at its date, and what it began is undone when it has left the view | w.world, w.touch, w.wake, w.drop | a14,a15,a22a, a19,c8.1 | one touch record in, the same whatever it sets going |  | law/water.lean is not written (needs w.world, w.touch, w.wake, w.drop) | open |
| w.sight | every pixel is an observer: it reads the height and slope under it, and a still pixel is not asked | w.world, w.read, w.bend | a0, glean.sight | one band of pixels out |  | law/water.lean is not written (needs w.world, w.read, w.bend) | open |
| w.line | the top line: frames a second, bytes on silicon, contact points, and nothing else | w.world, w.sight | ledger | three numbers out | bytes and contact points | make -s water.line did not say ^water: the line reads [0-9]+ kb and [0-9,]+ contact points$ (needs w.world, w.sight) | open |
| w.printed | native/water.inc is, byte for byte, what the law prints today | w.modes, w.rungs, w.read, w.touch, w.wake, w.drop, w.damp, w.floor, w.bend, w.hand, w.sight, w.line | glean.returns | 0 bits |  | native/water.inc is not printed from law/water.lean (needs w.modes, w.rungs, w.read, w.touch, w.wake, w.drop, w.damp, w.floor, w.bend, w.hand, w.sight, w.line) | open |
| w.alone | nothing of water is written by hand: what glean printed is all there is of it in native | w.printed, o.shim | glean.returns | 0 bits |  | native/water* finds 0 files, differing in native/water.inc (needs w.printed, o.shim) | open |
| w.return | out and back with no tape: the same laws taken back return every byte | w.alone | glean.returns, a14,a15,a22a | 0 bits | dates out and back, native | make -s water.return did not say ^water: [0-9]+ dates out and back, returned to the byte$ (needs w.alone) | open |
| w.true | every number the theorem asks of the run is looked at, and none is wrong | w.alone | glean.returns | 0 bits | numbers asked | make -s water.true did not say ^water: [0-9]+ numbers were asked for and 0 of them were wrong$ (needs w.alone) | open |
| w.digest | one digest at -O3, at -O0, with every number looked at, and in the module | w.return | glean.returns | 0 bits | the digest | make -s water.digest did not say ^water: one digest on four builds [0-9a-f]{32}$ (needs w.return) | open |
| w.far | date 10^18 and back, in the bytes it began with | w.return | a21, glean.ladder, softerspace | 0 bits at any date | bytes at date 10^18 | make -s water.far did not say ^water: date 10\^18 and back in [0-9]+ bytes, returned to the byte$ (needs w.return) | open |
| w.work | a frame is the same work at any date: the date is crossed, never walked | w.far | a21, glean.ladder, glean.sight | 0 bits | register moves a frame | make -s water.work did not say ^water: [0-9]+ moves a frame at date 10\^3 and the same at date 10\^15$ (needs w.far) | open |
| w.fixed | a million touches in and back out, in the bytes it began with | w.return, w.hand | a19,c8.1, softerspace | a touch record in and the same record out, for every touch; nothing else at any depth | bytes | make -s water.fixed did not say ^water: 10\^6 touches in and back in [0-9]+ bytes, returned to the byte$ (needs w.return, w.hand) | open |
| w.rest | every pixel at its own rate: where nothing an observer keeps has changed, nothing is asked | w.return, o.light | a0, glean.sight | 0 bits, and no band out | pixels asked at rest | make -s water.rest did not say ^water: at rest 0 pixels are asked for$ (needs w.return, o.light) | open |
| w.lanes | any lane may take any band, and the picture is the same | w.return, o.light | a24 | 0 bits | pixels that differ | make -s water.lanes did not say ^water: 0 pixels differ on 1, 2, 3 and 6 lanes$ (needs w.return, o.light) | open |
| w.frame | a full frame of the phone inside one tick of its screen | w.lanes, w.work | ledger | one frame out | ms a frame, native on m6. the phone's own rate is read on the phone | make -s water.frame did not say ^water: [0-9.]+ ms a frame at 1290x2796 on [0-9]+ lanes, within 8\.33$ (needs w.lanes, w.work) | open |
| w.module | the module takes nothing in, gives out the boundary alone and keeps its memory fixed | w.digest | a19,c8.1 | what crosses here is all that is ever erased | bytes of module | site/water/water.*.wasm finds 0 modules (needs w.digest) | open |
| w.all | document, lane and module: all of it within 200,000 bytes | w.module, o.shell, o.page | ledger | nothing | bytes in all | make -s water.bytes did not say ^water: [0-9]+ bytes in all, within 200000$ (needs w.module, o.shell, o.page) | open |
| w.live | what is live is the module built here | w.true, w.fixed, w.rest, w.frame, w.all, o.point, o.sites, o.edge, o.url, o.mesh, o.rate | ledger | nothing | the module the host serves | node tools/live.mjs water did not say ^water: live serves [0-9a-f]{12}, the module built here$ (needs w.true, w.fixed, w.rest, w.frame, w.all, o.point, o.sites, o.edge, o.url, o.mesh, o.rate) | open |

## mountain

0 of 33 pass.

| node | what it does | needs | stands on | erased at the boundary | measured | gate says | |
|---|---|---|---|---|---|---|---|
| m.world | the whole of mountain is one closed world: its registers, its fns and its laws, and nothing glean did not print | l.speak, s.live, b.live, r.live, f.live, w.live | glean.returns, qbit.state | 0 bits; every byte is a register's |  | law/mountain.lean is not written (needs s.live, b.live, r.live, f.live, w.live) | open |
| m.rock | the pass is laid by halving: ridge, face, scree and stone, every grain an address, kept nowhere | m.world | a23, a0, a22b,a26 | 0 bits |  | law/mountain.lean is not written (needs m.world) | open |
| m.year | the year is a rotor and the day another: any hour of any season is rungs away, forward or back | m.world | a21, glean.ladder, glean.rotor | 0 bits |  | law/mountain.lean is not written (needs m.world) | open |
| m.sun | sun and shadow follow the two clocks | m.world, m.year | glean.rotor | 0 bits |  | law/mountain.lean is not written (needs m.world, m.year) | open |
| m.wind | weather is a nest of circulations: the storm, the valley's own wind and the gust on the cornice, each with its clock | m.world, m.year | a1-a5, softerspace, glean.nest | 0 bits |  | law/mountain.lean is not written (needs m.world, m.year) | open |
| m.cloud | cloud forms where air is lifted past its dew, and is carried by the turns | m.world, m.wind, m.rock | a1-a5, a0 | 0 bits |  | law/mountain.lean is not written (needs m.world, m.wind, m.rock) | open |
| m.fall | snow and rain fall as parcels: addresses in the nest, kept nowhere | m.world, m.cloud | a0, glean.sight | 0 bits |  | law/mountain.lean is not written (needs m.world, m.cloud) | open |
| m.pack | snow lies in layers, each with its date, its weight and its bond. settling and thaw are exact, with carries | m.world, m.fall, m.rock | a24, a14,a15,a22a | 0 bits |  | law/mountain.lean is not written (needs m.world, m.fall, m.rock) | open |
| m.drift | wind strips the windward side and loads the lee: cornices and slabs | m.world, m.pack, m.wind | a24, a1-a5 | 0 bits |  | law/mountain.lean is not written (needs m.world, m.pack, m.wind) | open |
| m.melt | thaw runs off as a sheet, gathers in the stream and freezes again at night | m.world, m.pack, m.sun | a14,a15,a22a, glean.returns | 0 bits |  | law/mountain.lean is not written (needs m.world, m.pack, m.sun) | open |
| m.load | a slope holds until its load passes its bond. the release is a carry | m.world, m.pack, m.drift | a10-a13 | 0 bits |  | law/mountain.lean is not written (needs m.world, m.pack, m.drift) | open |
| m.slide | the avalanche runs as grains in full contact, takes up the pack in its path and stops as a deposit. friction trades digits with the heat | m.world, m.load, m.rock | glean.returns, a24 | 0 bits |  | law/mountain.lean is not written (needs m.world, m.load, m.rock) | open |
| m.powder | the powder cloud above it is a closed circulation | m.world, m.slide, m.wind | a1-a5 | 0 bits |  | law/mountain.lean is not written (needs m.world, m.slide, m.wind) | open |
| m.trees | trees bend in the wind, shed their snow and break in the path | m.world, m.wind, m.slide | glean.rotor, a10-a13 | 0 bits |  | law/mountain.lean is not written (needs m.world, m.wind, m.slide) | open |
| m.up | the slide runs back up the mountain to the last grain | m.world, m.slide, m.powder, m.trees | glean.returns, a14,a15,a22a | 0 bits | grains in the slide | make -s mountain.slide did not say ^mountain: an avalanche of [0-9,]+ grains out and back, returned to the byte$ (needs m.world, m.slide, m.powder, m.trees) | open |
| m.hand | drag turns the view, a drag across the sky turns the year, and a tap on a loaded slope lets it go | m.world, m.year, m.load | a14,a15,a22a, a19,c8.1 | one touch record in, the same whatever it sets going |  | law/mountain.lean is not written (needs m.world, m.year, m.load) | open |
| m.sight | every pixel is an observer: rock, snow, cloud and the slide are asked for where its ray meets them, and nowhere else | m.world, m.rock, m.pack, m.cloud, m.fall, m.slide, m.powder, m.trees, m.melt | a0, glean.sight, a22b,a26 | one band of pixels out |  | law/mountain.lean is not written (needs m.world, m.rock, m.pack, m.cloud, m.fall, m.slide, m.powder, m.trees, m.melt) | open |
| m.light | alpenglow, cloud shadow, blue in the shade of snow | m.world, m.sight, m.sun | a20, a22b,a26 | one band of pixels out |  | law/mountain.lean is not written (needs m.world, m.sight, m.sun) | open |
| m.line | the top line: frames a second, bytes on silicon, contact points, and nothing else | m.world, m.sight | ledger | three numbers out | bytes and contact points | make -s mountain.line did not say ^mountain: the line reads [0-9]+ kb and [0-9,]+ contact points$ (needs m.world, m.sight) | open |
| m.printed | native/mountain.inc is, byte for byte, what the law prints today | m.rock, m.year, m.sun, m.wind, m.cloud, m.fall, m.pack, m.drift, m.melt, m.load, m.slide, m.powder, m.trees, m.up, m.hand, m.sight, m.light, m.line | glean.returns | 0 bits |  | native/mountain.inc is not printed from law/mountain.lean (needs m.rock, m.year, m.sun, m.wind, m.cloud, m.fall, m.pack, m.drift, m.melt, m.load, m.slide, m.powder, m.trees, m.up, m.hand, m.sight, m.light, m.line) | open |
| m.alone | nothing of mountain is written by hand: what glean printed is all there is of it in native | m.printed, o.shim | glean.returns | 0 bits |  | native/mountain* finds 0 files, differing in native/mountain.inc (needs m.printed, o.shim) | open |
| m.return | out and back with no tape: the same laws taken back return every byte | m.alone | glean.returns, a14,a15,a22a | 0 bits | dates out and back, native | make -s mountain.return did not say ^mountain: [0-9]+ dates out and back, returned to the byte$ (needs m.alone) | open |
| m.true | every number the theorem asks of the run is looked at, and none is wrong | m.alone | glean.returns | 0 bits | numbers asked | make -s mountain.true did not say ^mountain: [0-9]+ numbers were asked for and 0 of them were wrong$ (needs m.alone) | open |
| m.digest | one digest at -O3, at -O0, with every number looked at, and in the module | m.return | glean.returns | 0 bits | the digest | make -s mountain.digest did not say ^mountain: one digest on four builds [0-9a-f]{32}$ (needs m.return) | open |
| m.far | date 10^18 and back, in the bytes it began with | m.return | a21, glean.ladder, softerspace | 0 bits at any date | bytes at date 10^18 | make -s mountain.far did not say ^mountain: date 10\^18 and back in [0-9]+ bytes, returned to the byte$ (needs m.return) | open |
| m.work | a frame is the same work at any date: the date is crossed, never walked | m.far | a21, glean.ladder, glean.sight | 0 bits | register moves a frame | make -s mountain.work did not say ^mountain: [0-9]+ moves a frame at date 10\^3 and the same at date 10\^15$ (needs m.far) | open |
| m.fixed | a million touches in and back out, in the bytes it began with | m.return, m.hand | a19,c8.1, softerspace | a touch record in and the same record out, for every touch; nothing else at any depth | bytes | make -s mountain.fixed did not say ^mountain: 10\^6 touches in and back in [0-9]+ bytes, returned to the byte$ (needs m.return, m.hand) | open |
| m.rest | every pixel at its own rate: where nothing an observer keeps has changed, nothing is asked | m.return, o.light | a0, glean.sight | 0 bits, and no band out | pixels asked at rest | make -s mountain.rest did not say ^mountain: at rest 0 pixels are asked for$ (needs m.return, o.light) | open |
| m.lanes | any lane may take any band, and the picture is the same | m.return, o.light | a24 | 0 bits | pixels that differ | make -s mountain.lanes did not say ^mountain: 0 pixels differ on 1, 2, 3 and 6 lanes$ (needs m.return, o.light) | open |
| m.frame | a full frame of the phone inside one tick of its screen | m.lanes, m.work | ledger | one frame out | ms a frame, native on m6. the phone's own rate is read on the phone | make -s mountain.frame did not say ^mountain: [0-9.]+ ms a frame at 1290x2796 on [0-9]+ lanes, within 8\.33$ (needs m.lanes, m.work) | open |
| m.module | the module takes nothing in, gives out the boundary alone and keeps its memory fixed | m.digest | a19,c8.1 | what crosses here is all that is ever erased | bytes of module | site/mountain/mountain.*.wasm finds 0 modules (needs m.digest) | open |
| m.all | document, lane and module: all of it within 200,000 bytes | m.module, o.shell, o.page | ledger | nothing | bytes in all | make -s mountain.bytes did not say ^mountain: [0-9]+ bytes in all, within 200000$ (needs m.module, o.shell, o.page) | open |
| m.live | what is live is the module built here | m.true, m.fixed, m.rest, m.frame, m.all, o.point, o.sites, o.edge, o.url, o.mesh, o.rate | ledger | nothing | the module the host serves | node tools/live.mjs mountain did not say ^mountain: live serves [0-9a-f]{12}, the module built here$ (needs m.true, m.fixed, m.rest, m.frame, m.all, o.point, o.sites, o.edge, o.url, o.mesh, o.rate) | open |

## sites

0 of 2 pass.

| node | what it does | needs | stands on | erased at the boundary | measured | gate says | |
|---|---|---|---|---|---|---|---|
| t.colony | colony.technology stands on the same boundary: softshell's tree, qbit's sites, one module | o.shell, o.sites, o.native, s.live | a19,c8.1, a20 | nothing | what the host serves | node tools/live.mjs colony did not say ^colony: live serves [0-9a-f]{12}, the boundary built here$ (needs o.shell, o.sites, o.native, s.live) | open |
| t.aquarius | aquariuslab.org stands on the same boundary: softshell's tree, qbit's sites, one module | o.shell, o.sites, o.native, s.live | a19,c8.1, a20 | nothing | what the host serves | node tools/live.mjs aquarius did not say ^aquarius: live serves [0-9a-f]{12}, the boundary built here$ (needs o.shell, o.sites, o.native, s.live) | open |
