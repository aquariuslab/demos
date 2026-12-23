<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/mark-dark.svg">
  <source media="(prefers-color-scheme: light)" srcset="assets/mark.svg">
  <img alt="demos" src="assets/mark.svg" width="112">
</picture>

# demos

five reversible interactive instruments built on softspace, consolidated in one repository and served edge to edge on aquariuslab.org subdomains.

## instruments

- [`smoke`](https://smoke.aquariuslab.org/): one cigarette in the dark. hold to pull and let go to puff, tap it to ash it, carry it, stir the smoke, look around it, then run all of it backward to the match (`smoke.aquariuslab.org`, from `native/`, `cut/` and `stack/`).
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

smoke is one zero-import `wasm32-simd128` module of `165,204` bytes, one lane script of `2,073` bytes and one document of `20,322` bytes with its typeface in it: `187,599` bytes in all. the module is instantiated once for the page and once in each worker. one worker holds the world and steps it, two to five hold the light, each its own stripes of rows, and the page copies bytes. there is no shader, no second renderer and no stored past.

- **the law** (`native/smoke_law.c`) is integers. the smoke is `65,024` parcels in two films, `512` qbit registers, `2,097,152` bytes. a parcel is one flipped site among `10^30` in each film, with all three components of the air it turns. a date reads one film and moves the other by the wind it finds there, so the date is undone by reading the same film again.
- **the hands** (`native/smoke_hand.c`) are flipped sites at their dates, and everything they do is a function of those sites and the date: where the cigarette is held, how it leans, how fast it burns, which parcels the lungs hold and how they come back, when the ash breaks, how it falls through the air and where it lies. none of it is stored in the world, so none of it has to be undone. a breath enters the chamber as a sheet that turns the air, and the air rolls it into a ring.
- **the light** (`native/smoke_light.c`) draws the smoke as what it is, sheets of constant mass, lit from behind through its own shade, and settles every observer in liquidlight's lattice. a frame stands between two dates, so the glass moves at the pace of the display whatever the law takes.
- **the lens** (`native/cavity_lens.c`) is eight words. one finger turns it, two bring it closer and carry it, two taps bring it home.
- **the visit** is one register of at most `5,465` characters. opened anywhere, it stands on the same digest, and a link with one flipped bit is refused. it is written when it is asked for, and the address stays the address.
- **the dial** reads the shannon entropy of the smoke over `8` to `4,096` cells, to `1/32` down to `1/4,096` of a bit, and shows beside it the least number of looks the reading costs: `√(N/ε) + (ln N)/ε`, theorem 4 of [hyper-organization via bijective abilitesophi](https://github.com/lmtlssss/math/tree/main/mathematics/discrete-mathematics/hyper-organization-via-bijective-abilitesophi).

`make verify` checks the stack against its lock, the `27` theorems of `proofs/lean/cards/smoke/model.lean`, and:

| gate | result |
|---|---|
| `10,000` dates out and back | every register byte equal at each tenth and on arrival, every register true |
| one digest | `-O3`, `-O0` and the module on apple arm64; gcc 13.3 `-O3` and clang 18 `-O2` on x86-64 |
| `16` random visits of pulls, taps, carries, stirs and turns of the clock, up to `163` inputs | each returns to arrival, and its link stands on the digest it left, in the module too |
| `1`, `2`, `3` and `6` lanes, five frames with a breath in them | `0` differing pixels |
| entropy over `4,096` cells, dates `1,000` to `8,000` | rises from `7.8766` to `11.4200` bits. the same parcels `32` dates later hold more of it at `871` of `872` dates, and `0.0060` of a bit less at one |
| `200,000` looks at each of `32` settings of the dial | largest gap from the law of its bins `0.0015` |

## license

mit license. see `LICENSE`.
