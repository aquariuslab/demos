# nested qbit in c

A reversible program can reach any finite depth in softerspace. A single root selects the state. Every gate takes that root to the next one. Read an amplitude at any address, then take the same program back to its input.

[Universal.nested_program](proofs/Universal.lean) proves the rule for every state, every natural depth and every finite list of operations with two-sided inverses. For a quantum circuit the inverse of each unitary is its adjoint. The readout agrees at every address. Both orders of composition recover the input. [The coordinate proof](proofs/qbit/state.lean) supplies the split and join. [Nest](proofs/Nest.lean) derives the rules for missing and shared branches. [Butterfly](proofs/Butterfly.lean) checks the integer identities for phase and interference.

## run a program

Use a 64-bit host, a c11 compiler, make, Python 3 and the GMP development headers. On macOS use `brew install gmp`. On Debian or Ubuntu install `build-essential libgmp-dev python3`. The generated c ships with the source. Lean 4.35.0 checks the proofs.

```sh
make check
make proof
./depth 37 1025 65536
./qrun --probe 0,1000000000000 --sites 1000000000001 h@0 t@0 h@0 cx@0,1000000000000
./qrun --all 001 h@1 t@1 ccx@0,1,2
```

[depth.c](examples/depth.c) builds the program through the [c interface](qrun.h). Choose any width of at least two for this two-site coupling. Every site receives a Hadamard. Apply T at the high end and controlled Z across the two ends. At the address with both ends set, the amplitude is `-w / sqrt(2)^n`. All 2^n addresses have probability `1 / 2^n`. One traversal of the shared branches checks the total probability. The program then reverses every gate and checks the original root, live node count, clocks and page contents.

## read the sign and recover the state

We start from either of the two preparations in [ternary braiding of ordered dimensions](https://zenodo.org/records/25603513). Both give the same two basis probabilities. We apply a Hadamard at every site, gather parity on a wire of our choice, copy the answer into a fresh record and undo the braid. We can then choose another wire. [The c program](examples/distinguish.c) checks both signed amplitudes and every record at each return.

```sh
./distinguish 17 16 8 0
./distinguish 1024 511
```

The first argument is the number of data sites. The other arguments choose the wires in order. The first command retains 000 for the plus state and 111 for the minus state.

## select the output

Use `--all` to export each occupied address. A probe reads one coordinate. Give the indices of the set bits in increasing order or use `--probe zero`. Site zero is the rightmost bit. With no output selector, qrun reports the run and the reversal.

## write a program

Start with `qr_program p = {0}`. Append instructions with `qr_add` or `qr_ccx`. Use `qr_run` for the complete register or `qr_probe` for one address. Pass a binary input or use a null basis to start at zero. Check the returned error pointer and call `qr_free`. Each call owns the pbit slab for its duration. Keep the program fixed during the call.

The c gate set is `x y z s sdg h t tdg cx cz swap ccx`. Controls come first. The reader expands each Toffoli into fifteen gates. The universal H, T and controlled X set supports approximation of arbitrary unitary circuits. Every gate in the compiled sequence runs with exact integer arithmetic. Add a gate by specifying its action and inverse on the two branches, or decompose it into existing gates.

An output tuple `[a,b,c,d,s,t]` gives the amplitude `(a+b*w+c*w^2+d*w^3)/sqrt(2)^power` and probability `(s+t*sqrt(2))/2^power`, with `w = exp(i*pi/4)`. The power counts Hadamards in the expanded program. A null support count marks the unsigned 64-bit reporting sentinel. The branch calculation continues with exact coefficients.

## account for the work

| quantity | what determines it |
| --- | --- |
| qbit boundary | one 4,096-byte page, five header words and 41 instructions of three words each |
| glean cursor | nine 64-bit words in the generated gate logic, 72 bytes |
| pbit slab | 237,600 bytes reused for each transfer, three words rewound per gate per direction |
| inner state | distinct branches, exact integer coefficients and temporary work for each gate |
| program and readout | the supplied instructions and the addresses requested |

Each equal subtree has one stored copy. A missing split means the high branch is zero. The graph keeps complex amplitudes through cancellation and releases branches after their final use. A state with few repeated subtrees can require exponentially many nodes. The c interface uses 64-bit site counts and indices. The program and the graph use available host memory. Full export visits each occupied address. These costs vary independently of the size of the boundary.

`peak_node_bytes` measures the largest allocation of the branch table. The process also uses space for coefficients, the index, work queues, the tape and readout. See the [arm64](receipts/arm64.txt) and [x86-64](receipts/linux.txt) runs.

## build the laws

[The source](circuit.lean) declares a nested cursor. [The seal](generated/seal.json) fixes its fields. [The layout check](check_layout.py) checks the declaration, seal and generated c before each build. To regenerate, build [glean](https://github.com/colonytech/glean) with nested worlds and supply the path to its executable.

```sh
make regenerate GLEAN=/path/to/glean/.build/toolchain/bin/glean
make verify
```

The theorem covers composition in nested coordinates. The executable checks cover the c implementation. [journey.py](journey.py) compares full complex outputs with an independent calculation, exercises both control orders and probes wide registers. The [law receipt](receipts/law.txt) records the checked inverse laws. The [revertere harmonia](https://zenodo.org/records/25614284) and [glean language](https://datatracker.ietf.org/doc/html/draft-lmtlssss-glean) links give the foundations.
