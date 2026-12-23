<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/mark-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="assets/mark.svg">
  <img alt="demos" src="assets/mark.svg" width="112">
</picture>

# demos

five reversible interactive instruments built on softspace, consolidated in one repository and served edge to edge on aquariuslab.org subdomains.

## instruments

- [`smoke`](https://smoke.aquariuslab.org/): the smoke of one cigarette in a glass chamber, held in qbit registers, carried by hand and returned to the ember (`smoke.aquariuslab.org`, from `native/`, `cut/` and `stack/`).
- `water/`: glass, liquid pour, impact fracture, and exact rewind (`water.aquariuslab.org`, from `fb0fdc1`).
- `beach/`: shallow-water shoreline, sculpted sand, live sun, and rewind (`beach.aquariuslab.org`, from `d233a2e`).
- `brot/`: eight fractal families with deep zoom and reversible flight (`brot.aquariuslab.org`, from `1fde0f7`).
- `fluid/`: 65,536-particle waterfall with zero-rebuild reversal (`fluid.aquariuslab.org`, from `4736470`).

## layout

```text
demos/
├─ native/  the cavity in c11, and the law and light of each instrument that lives in it
├─ cut/     the page: bytes in, bytes out
├─ stack/   liquidlight, softshell, qbit and pbit, byte for byte at the commits in stack.lock
├─ proofs/  lean 4.35.0
├─ tools/   the build and the meter
├─ site/    what is served
├─ water/   glass, liquid pour, impact fracture, and exact rewind
├─ beach/   shallow-water shoreline, sculpted sand, live sun, and rewind
├─ brot/    eight fractal families with deep zoom and reversible flight
├─ fluid/   65,536-particle waterfall with zero-rebuild reversal
└─ assets/  canonical mathematical mark
```

## the cavity

smoke is one zero-import `wasm32-simd128` module of `182,747` bytes, one lane script of `1,772` bytes and one document of `9,477` bytes. the module is instantiated once for the page and once in each worker. one worker holds the world and steps it, one to six hold the light, each its own stripes of rows, and the page copies bytes. there is no shader, no second renderer and no stored past.

- **the law** (`native/smoke_law.c`) is integers. the smoke is `65,024` parcels in two films, `512` qbit registers, `2,097,152` bytes. a parcel is one flipped site among `10^30` in each film. a date reads one film and moves the other by the wind it finds there, so the date is undone by reading the same film again.
- **the light** (`native/smoke_light.c`) draws the skin of the column as what it is, a sheet of constant mass, and settles every device pixel in liquidlight's lattice.
- **the hands** are flipped sites at their dates. the address bar holds the visit as one register of at most `5,465` characters: opened anywhere, it stands on the same digest, and a link with one flipped bit is refused.
- **the dial** reads the shannon entropy of the smoke over `8` to `4,096` cells, to `1/32` down to `1/4,096` of a bit, and shows beside it the least number of looks the reading costs: `√(N/ε) + (ln N)/ε`, theorem 4 of [hyper-organization via bijective abilitesophi](https://github.com/lmtlssss/math/tree/main/mathematics/discrete-mathematics/hyper-organization-via-bijective-abilitesophi).

`make verify` checks the stack against its lock, the proofs of `proofs/lean/cards/smoke/model.lean`, and:

| gate | result |
|---|---|
| `10,000` dates out and back | every register byte equal at each tenth and on arrival, every register true |
| one digest | `-O3`, `-O0` and the module on apple arm64; gcc 13.3 `-O3` and clang 18 `-O3` on x86-64 |
| random visits of up to `189` inputs | each returns to arrival, and its link stands on the digest it left |
| `1`, `2`, `3` and `6` lanes | `0` differing pixels |
| entropy over `4,096` cells, dates `1,000` to `8,000` | rises from `7.8861` to `11.4967` bits, largest fall across `32` dates `0.0212` of a bit |
| `200,000` looks at each of `32` settings of the dial | largest gap from the law of its bins `0.0015` |

## license

mit license. see `LICENSE`.
