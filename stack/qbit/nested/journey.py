#!/usr/bin/env python3
"""Run complete circuits through the CLI and compare every complex amplitude.

Look for skipped levels, reversed controls, lost phase, wrong Hadamard scaling,
truncated programs, incomplete rewind and malformed input. Wide circuits have
few occupied addresses so a dense fallback cannot complete the journey.
"""
import json
import random
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

# Store twice the real and imaginary parts as integer pairs in Z[sqrt(2)].
# Scale all paths by sqrt(2) for each H. No complex floating point is needed.
ZERO = (0, 0, 0, 0)


def rotate(amp, name):
    a, b, c, d = amp
    if name in ("z", "cz"):
        return (-a, -b, -c, -d)
    if name in ("s", "sdg"):
        sign = 1 if name == "s" else -1
        return (-sign*c, -sign*d, sign*a, sign*b)
    if name not in ("t", "tdg") or a % 2 or c % 2:
        raise ValueError("invalid phase operation")
    # T and its adjoint multiply by (1 +/- i) / sqrt(2).
    sign = 1 if name == "t" else -1
    return (b-sign*d, (a-sign*c)//2, d+sign*b, (c+sign*a)//2)


def reference(basis, gates):
    """Send each input path to its output addresses. Toffoli acts directly."""
    state = {basis: (2, 0, 0, 0)}
    for gate in gates:
        name, sites = gate.split("@")
        indices = [-1 - int(x) for x in sites.split(",")]
        dst = indices[-1]
        out = defaultdict(lambda: ZERO)

        def write(bits, term):
            label = "".join(bits)
            out[label] = tuple(x+y for x, y in zip(out[label], term))

        for label, amp in state.items():
            bits = list(label)
            on = bits[dst] == "1"
            if name == "h":
                bits[dst] = "0"
                write(bits, amp)
                bits[dst] = "1"
                if on:
                    amp = tuple(-x for x in amp)
            elif name == "swap":
                src = indices[0]
                bits[src], bits[dst] = bits[dst], bits[src]
            elif all(bits[i] == "1" for i in indices[:-1]):
                if name in ("x", "cx", "ccx", "y"):
                    bits[dst] = "0" if on else "1"
                    if name == "y":
                        amp = rotate(amp, "sdg" if on else "s")
                elif on:
                    amp = rotate(amp, name)
            write(bits, amp)
        state = {key: value for key, value in out.items() if value != ZERO}
    return state


def invoke(*args):
    return subprocess.run([runner, *args], text=True, capture_output=True, timeout=45)


def unique(pairs):
    obj = dict(pairs)
    if len(obj) != len(pairs):
        raise ValueError("duplicate key in circuit output")
    return obj


def execute(label, sites, gates, *args):
    proc = invoke(*args, *gates)
    if proc.returncode:
        raise RuntimeError(f"{label} failed ({proc.returncode}) {proc.stderr}")
    result = json.loads(proc.stdout, object_pairs_hook=unique)
    ccx = sum(g.startswith("ccx@") for g in gates)
    power = sum(g.startswith("h@") for g in gates) + 2 * ccx
    count = len(gates) + 14 * ccx
    expected = dict(sites=sites, power=power, gates=count, boundary_bytes=4096,
                    pbit_words_rewound=3*count, bank_bytes=237600)
    for key, value in expected.items():
        if type(result[key]) is not int or result[key] != value:
            raise ValueError(f"{label} {key} expected {value}, got {result[key]}")
    if result["returned"] is not True:
        raise ValueError(f"{label} failed to rewind")
    return result


def compare(label, basis, program):
    gates = program.split()
    result = execute(label, len(basis), gates, "--all", basis)
    ccx = sum(g.startswith("ccx@") for g in gates)
    want = reference(basis, gates)
    if set(want) != set(result["states"]) or len(want) != result["support"]:
        raise ValueError(f"{label} occupation mismatch")
    total, radical = 0, 0
    for bits, coeff in result["states"].items():
        if len(coeff) != 6 or any(type(x) is not int for x in coeff):
            raise ValueError(f"{label} invalid coefficients at {bits}")
        a, b, c, d, s, t = coeff
        # qrun expands each CCX into a circuit containing two extra H gates.
        x, y, u, v = (z << ccx for z in want[bits])
        if (2*a, b-d, 2*c, b+d) != (x, y, u, v):
            raise ValueError(f"{label} amplitude mismatch at {bits}")
        if (4*s, 4*t) != (x*x+2*y*y+u*u+2*v*v, 2*(x*y+u*v)):
            raise ValueError(f"{label} probability mismatch at {bits}")
        total += s
        radical += t
    if (total, radical) != (1 << result["power"], 0):
        raise ValueError(f"{label} total probability differs from one")
    print(f"{label:<22} {len(want):>3} outputs   {result['gates']:>4} gates   exact amplitudes and probabilities   returned")


def wide():
    high = 10**12
    n = high + 1
    gates = ["h@0", "t@0", "h@0", f"cx@0,{high}"]
    result = execute("compact output", n, gates, "--sites", str(n))
    if result["support"] != 2 or "states" in result:
        raise ValueError("expected compact output with exactly two occupied addresses")
    # Nonzero coefficients are (1+w)/2 and (1-w)/2. The other addresses vanish.
    for address, expected in [("zero", [1, 1, 0, 0, 2, 1]),
                              (f"{high},0", [1, -1, 0, 0, 2, -1]),
                              (str(high), [0] * 6), ("13", [0] * 6)]:
        output = execute(f"probe {address}", n, gates, "--sites", str(n), "--probe", address)
        if output["support"] != 2 or output["states"] != {"probe": expected}:
            raise ValueError(f"unexpected trillion-site probe at {address}")
    print(f"{n} sites   compact output and four exact probes   returned")

    # A uniform superposition has exactly 2^k equal occupied amplitudes.
    # Read just one, including the point where the support counter saturates.
    for width, support in [(63, 1 << 63), (64, None)]:
        program = [f"h@{i}" for i in range(width)]
        output = execute("uniform", width, program, "--probe", "zero", "--sites", str(width))
        if output["support"] != support or output["states"] != {"probe": [1, 0, 0, 0, 1, 0]}:
            raise ValueError(f"unexpected uniform state at {width} sites")
    print("63 and 64 sites   two exact probes across the support counter limit   returned")


def varied():
    rng = random.Random(314159)
    for n in (4, 6, 9, 22, 65):
        basis = "".join(rng.choice("01") for _ in range(n))
        hi = n - 1
        gates = ["h@0", f"h@{hi}", f"cz@{hi},0", f"cx@0,{hi}", f"cx@{hi},0", f"swap@{hi},1"]
        for _ in range(24):
            op = rng.choice("h h y x s t tdg sdg z cx cz swap ccx".split())
            arity = 3 if op == "ccx" else 2 if op in ("cx", "cz", "swap") else 1
            gates.append(op + "@" + ",".join(map(str, rng.sample(range(n), arity))))
        compare(f"seeded {n} sites", basis, " ".join(gates))


if __name__ == "__main__":
    runner = str(Path(sys.argv[1]).resolve())
    compare("interference", "00", "h@0 t@0 h@0 cx@0,1")
    compare("cancellation", "00", "h@0 h@0 cx@0,1")
    compare("phase flip", "00", "h@0 z@0 h@0 cx@0,1")
    compare("control order", "10001", "cx@4,2 swap@2,3 cx@1,0 y@4 tdg@3")
    compare("coherent Toffoli", "001", "h@0 h@1 t@1 ccx@0,1,2 sdg@2 h@0")
    compare("seven sites", "0101001", " ".join(f"h@{i}" for i in range(7)) +
            " y@0 s@1 tdg@2 t@3 z@4 sdg@5 x@6 cz@1,6 cx@4,2 swap@5,3 ccx@4,0,1")
    compare("sixteen sites", "0" * 16, "h@15 t@15 h@15 cx@15,0 s@0 cx@0,8")
    compare("120 H reduced", "1", "h@0 " * 120)
    compare("120 H deep phase", "0", "h@0 t@0 " * 120)
    compare("1024 gates", "1", "t@0 " * 1023 + "sdg@0")

    compare("seventeen sites", "0" * 17, "h@0 cx@0,16")
    compare("121 H", "0", "h@0 " * 121)
    compare("1025 gates", "0", "x@0 " * 1025)
    compare("121 H with CCX", "000", "h@0 " * 119 + "ccx@0,1,2")
    compare("1025 gates with CCX", "000", "x@0 " * 1010 + "ccx@0,1,2")
    compare("512 H deep phase", "0", "h@0 t@0 " * 512)
    compare("130 sites", "1" + "0" * 128 + "1",
            "h@129 h@64 cx@129,0 t@129 ccx@64,129,127 cz@127,64 swap@0,128 "
            "tdg@128 cx@128,63 y@65 h@129 h@64")
    compare("split and rejoin", "0" * 95, "h@94 h@32 h@0 cz@94,0 cx@32,68 "
            "h@32 h@32 cx@32,68 cz@0,94 h@0 h@32 h@94")
    for width, label in [(16, 0xa651), (96, (1 << 95) + 0xa651)]:
        gates = ([f"h@{i}" for i in range(width)] +
                 [f"z@{i}" for i in range(width) if (label >> i) & 1] +
                 [f"h@{i}" for i in reversed(range(width))])
        out = execute("Walsh", width, gates, "--all", "--sites", str(width))
        goal = {format(label, f"0{width}b"): [1 << width, 0, 0, 0, 1 << (2*width), 0]}
        if out["states"] != goal or out["support"] != 1:
            raise ValueError("Walsh label or probability changed")
        print(f"Walsh {width} sites    {label:#x}    probability one   returned")
    varied()
    wide()

    reject = [("2", "x@0"), ("0", "h@1"), ("0", "x@-1"),
              ("00", "cx@1,1"), ("00", "cx@0"), ("000", "ccx@0,1,1"), ("0", "h@0x"),
              ("0", "unknown@0"), ("0" * 130, "cx@0,130"), ("0", "h@18446744073709551616"),
              ("--sites", "0"), ("--sites", "18446744073709551616"),
              ("--probe", "0,0", "00"), ("--probe", "0,", "00"), ("--probe", "2", "00"),
              ("--probe", "18446744073709551616", "00"), ("--all", "--probe", "zero", "0")]
    for args in reject:
        result = invoke(*args)
        if result.returncode <= 0:
            raise ValueError(f"expected clean rejection of {args}, got {result.returncode}")
    print(f"{len(reject)} invalid circuits rejected")
