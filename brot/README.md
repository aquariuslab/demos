# aquarius brot

[![aquarius brot](.github/social-preview.jpg)](https://brot.aquariuslab.org/)

[Follow the spiral](https://brot.aquariuslab.org/) through eight fractal families. Pinch to zoom and run the path backward.

## What runs

The native machine computes a high-precision reference orbit. The WebGL 2 plate evaluates nearby pixels by perturbation, traces the exterior light from the derivative and colours the boundary. The CPU path also runs without WebGL 2. Buddhabrot and Nebulabrot use a seeded sampler.

The reading shows magnification and the iteration limit or the accumulated sample count. The cube reveals the twelve-vessel computer, drawing buffer size and measured frame rate.

The visit retains changes to the orbit, framing and controls. Idle steps advance a signed counter. Reversing through arrival continues the model phase into negative time.

The page starts one request for each native input as soon as the browser reads it. The canvas can compile its shader while those requests are in flight. The renderer checks the shader against the native program before the first draw.

## Instrument

| Key | Control |
| --- | --- |
| `V` | show or hide the twelve-vessel computer |
| `F` | fractal family: Mandelbrot, Nebulabrot, Buddhabrot, Burning Ship, Live Julia, Tricorn, Multibrot, Newton |
| `L` | next landmark for the current family |
| `P` | palette: obsidian silver-ink, aquarius amber-cobalt, spectral blackbody, distance relief |
| `R` | run time forward or reverse past t = 0 |
| `Space` | pause |

Hold the circle at the first Mandelbrot landmark. Slide up to accelerate, sideways to steer and down to travel outward. Release to stop. Reverse time to retrace the route. The marked eye selects the shared S7 point within 24 CSS pixels of the centre. A hold elsewhere keeps that exact location in the complex plane, including points that escape into open colour.

The two S7 views at 10^35.5 and 10^120 share the same Q32.736 centre. The zoom range follows device pixel spacing with 32 guard bits. A screen-wide series carries the offset into the visible range before the shader evaluates the rest of the orbit. The settled pass uses a tighter truncation bound and two floats per component. The bound applies to the series remainder, not to all floating-point error.

Drag to pan. Scroll or pinch to zoom around the pointer, and double-click to zoom in 4×. Shift-drag bends the Julia parameter.

## Build

```sh
npm install
make -C native wasm      # native/softspace_brot.c -> public/space/softspace_brot.wasm
make -C native selftest  # the same source built for the host, with its pixel digests
npm run build            # tsc --noEmit && vite build
npm run preview          # serves dist/ on port 4183
npm run verify           # static checks, then live checks in a headless Chromium-family browser
```

The wasm build needs LLVM `clang` and `wasm-ld`; `native/Makefile` names their paths.

`npm run verify` also checks the deep landmarks against an independent BigInt fixed-point iteration of 30 pixels each.

For the optical test, install `playwright-core` and its WebKit browser and start the preview. Run `node tests/flight.mjs` for both flight and settled iteration counts against 882-bit arithmetic at 17 magnifications. Run `BEAUTY=1 node tests/flight.mjs` to compare complete frame digests after rewind and replay. Set `CHROMIUM` to a Chromium executable to repeat in a second browser. These are sampled comparisons, not a proof for every pixel.

`public/_headers` and the preview server send `Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp`. The shared plate needs both.

## License

It's under the MIT license. Copyright (c) 2026 colony.technology.


## Publishing

Keep the current live distribution outside the new build directory. Run `npm run build`, then `npm run verify`. The [entry check](tests/entry.mjs) compares the early shader with the native program and checks the asset hashes.

Run `npm run rollout -- /path/to/live/dist` with the verified live distribution. The first deployment serves the old document with both sets of assets. The second switches the document after repeated public reads match the build. Add `--dry-run` to check both plans locally.
