# one law for arbitrary quantum states and reversible computation
- https://git.colony.technology/qbit : we represent arbitrary quantum states on classical silicon and run reversible quantum programs in c at any finite nesting depth through one fixed boundary (🜘lmtlssss🜐, colony.technology)
- [ternary braiding of ordered dimensions](https://research.aquariuslab.org/) : deterministic chosen-wire phase-sign recovery across indistinguishable computational-basis distributions and identical proper-subsystem reduced density matrices, intact register return
- [distinguish proof](https://github.com/lmtlssss/math/blob/main/mathematics/discrete-mathematics/ternary-braiding-of-ordered-dimensions/lean/Distinguish.lean) : marginal equality, deterministic readout and repeated carrier selection
- [reversal proof](https://github.com/lmtlssss/math/blob/main/mathematics/discrete-mathematics/ternary-braiding-of-ordered-dimensions/lean/Reversal.lean) : two-sided gate reversal restoring the quantum preparation for subsequent wire choices
- [nested split and join proof](https://github.com/lmtlssss/math/blob/main/mathematics/discrete-mathematics/ternary-braiding-of-ordered-dimensions/lean/QbitRead.lean) : nested split and join proof carrying phase-sign readout through softerspace coordinates
- https://git.colony.technology/glean : revertere harmonia laws of reversible composition
- https://datatracker.ietf.org/doc/html/draft-lmtlssss-glean : glean reversible law language compiling forward and inverse gate plans to c
- https://git.colony.technology/pbit/src/branch/main/src/pbit_window.h : pbit reversible window bank reusing one fixed slab across arbitrary instruction lengths
- https://research.aquariuslab.org/hyper-organization-via-bijective-abilitesophi/ : hyper-organization via bijective abilitesophi global classical parity under uniform proper marginals
- https://aquariuslab.org/ : aquarius closed circulation and nested cavities

<a id="account-for-the-work"></a>

| quantity / workflow | specification / commands | verified accounting |
| --- | --- | --- |
| program theorem ([`Universal.nested_program`](proofs/universal.lean)) | [coordinate proof](proofs/qbit/state.lean) split and join · [nest](proofs/nest.lean) missing and shared branches · [butterfly](proofs/butterfly.lean) phase and interference identities · [ternary braiding](https://zenodo.org/records/25603513) · [revertere harmonia](https://zenodo.org/records/25614284) | every state, every natural depth and every finite list of operations with two-sided inverses (unitary adjoint) |
| build & run ([depth.c](examples/depth.c), [qrun.h](qrun.h)) | 64-bit host, c11 compiler, make, python 3, gmp headers (`brew install gmp` or `build-essential libgmp-dev python3`), lean 4.35.0 · `make check` · `make proof` · `./depth 37 1025 65536` · `./qrun --probe 0,1000000000000 --sites 1000000000001 h@0 t@0 h@0 cx@0,1000000000000` · `./qrun --all 001 h@1 t@1 ccx@0,1,2` | coupling width >= two sets `-w / sqrt(2)^n` at high ends, `1 / 2^n` across `2^n` addresses, checks total probability and reverses root, live nodes, clocks and page |
| phase sign & return ([distinguish.c](examples/distinguish.c)) | `./distinguish 17 16 8 0` · `./distinguish 1024 511` · `--all` exports occupied addresses, `--probe zero` reads site zero (rightmost bit) | retains `000` for plus state and `111` for minus state across chosen wires with full state return |
| c program api | `qr_program p = {0}`, `qr_add`, `qr_ccx` (expands toffoli into fifteen gates over `x y z s sdg h t tdg cx cz swap ccx`), `qr_run`, `qr_probe`, `qr_free` · tuple `[a,b,c,d,s,t]` -> `(a+b*w+c*w^2+d*w^3)/sqrt(2)^power` and `(s+t*sqrt(2))/2^power` (`w = exp(i*pi/4)`, unsigned 64-bit support sentinel) | universal h, t and controlled x gate set evaluated in exact integer arithmetic |
| qbit boundary | one 4,096-byte page, five header words and 41 instructions of three words each | fixed across all depths |
| glean cursor | nine 64-bit words in generated gate logic, 72 bytes ([circuit.lean](circuit.lean), [seal.json](generated/seal.json), [check_layout.py](check_layout.py)) | `make regenerate` with `/path/to/glean/.build/toolchain/bin/glean` · `make verify` |
| pbit slab | 237,600 bytes reused for each transfer, three words rewound per gate per direction | owned per call duration |
| inner state & receipts | shared equal subtrees, exact coefficients, 64-bit site counts and indices (`peak_node_bytes` branch table, [arm64](receipts/arm64.txt), [x86-64](receipts/linux.txt), [journey.py](journey.py), [law receipt](receipts/law.txt)) | varies with distinct branches and requested output independently of boundary size |
