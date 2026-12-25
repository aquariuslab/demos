# aquarius brot

[![aquarius brot](.github/social-preview.jpg)](https://brot.aquariuslab.org/)

[follow the spiral](https://brot.aquariuslab.org/) through eight fractal families. pinch to zoom and run the path backward.

## what runs

the native machine computes a high-precision reference orbit. the WebGL 2 plate evaluates nearby pixels by perturbation, traces the exterior light from the derivative and colours the boundary. the CPU path also runs without WebGL 2. buddhabrot and Nebulabrot use a seeded sampler.

the reading shows magnification and the iteration limit or the accumulated sample count. the cube reveals the twelve-vessel computer, drawing buffer size and measured frame rate.

the visit retains changes to the orbit, framing and controls. idle steps advance a signed counter. reversing through arrival continues the model phase into negative time.

the page starts one request for each native input as soon as the browser reads it. the canvas can compile its shader while those requests are in flight. the renderer checks the shader against the native program before the first draw.

## instrument

| Key | Control |
| --- | --- |
| `V` | show or hide the twelve-vessel computer |
| `F` | fractal family: Mandelbrot, Nebulabrot, Buddhabrot, Burning Ship, Live Julia, Tricorn, Multibrot, Newton |
| `L` | next landmark for the current family |
| `P` | palette: obsidian silver-ink, aquarius amber-cobalt, spectral blackbody, distance relief |
| `R` | run time forward or reverse past t = 0 |
| `Space` | pause |

hold the circle at the first Mandelbrot landmark. slide up to accelerate, sideways to steer and down to travel outward. release to stop. reverse time to retrace the route. the marked eye selects the shared S7 point within 24 CSS pixels of the centre. a hold elsewhere keeps that exact location in the complex plane, including points that escape into open colour.

the two S7 views at 10^35.5 and 10^120 share the same Q32.736 centre. the zoom range follows device pixel spacing with 32 guard bits. a screen-wide series carries the offset into the visible range before the shader evaluates the rest of the orbit. the settled pass uses a tighter truncation bound and two floats per component. the bound applies to the series remainder, not to all floating-point error.

drag to pan. scroll or pinch to zoom around the pointer, and double-click to zoom in 4×. shift-drag bends the Julia parameter.

## build

```sh
npm install
make -C native wasm      # native/softspace_brot.c -> public/space/softspace_brot.wasm
make -C native selftest  # the same source built for the host, with its pixel digests
npm run build            # tsc --noEmit && vite build
npm run preview          # serves dist/ on port 4183
npm run verify           # static checks, then live checks in a headless Chromium-family browser
```

the wasm build needs LLVM `clang` and `wasm-ld`; `native/Makefile` names their paths.

`npm run verify` also checks the deep landmarks against an independent BigInt fixed-point iteration of 30 pixels each.

for the optical test, install `playwright-core` and its WebKit browser and start the preview. run `node tests/flight.mjs` to compare iteration counts at sampled pixels during flight and after settling. the reference uses 882-bit arithmetic at 17 magnifications. run `BEAUTY=1 node tests/flight.mjs` to compare complete frame digests after rewind and replay. set `CHROMIUM` to a Chromium executable to repeat in a second browser.

`public/_headers` and the preview server send `Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp`. the shared plate needs both.

## license

it's under the MIT license. copyright (c) 2026 colony.technology.


## publishing

keep the current live distribution outside the new build directory. run `npm run build`, then `npm run verify`. the [entry check](tests/entry.mjs) compares the early shader with the native program and checks the asset hashes.

run `npm run rollout -- /path/to/live/dist` with the verified live distribution. the first deployment serves the old document with both sets of assets. the second switches the document after repeated public reads match the build. add `--dry-run` to check both plans locally.
