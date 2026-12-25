# aquarius beach

[![aquarius beach](.github/social-preview.jpg)](https://beach.aquariuslab.org/)

walk along the shore in [aquarius beach](https://beach.aquariuslab.org/). touch the water, leave a footprint, then reverse time.

place a footprint near the wet edge. hold still on the next wave for 380 ms. slide left to pull it back across the footprint or right to see it return. release to resume from that instant. the depth in millimetres comes from the same 10 cm water column throughout the gesture. it reads the active surface reconstruction, including the roller filter. a point outside the simulated grid reports only time.

run `node tests/scrub.mjs` with the preview running and Playwright Core plus its WebKit browser installed. the test visits the same water column on both sides of a footprint, checks exact replay, then releases a moving gesture. set `CHROMIUM` to a browser executable to repeat the test there.

## what runs

the sea uses a 512 × 256 integer contact lattice. its clock runs at 120 steps per simulated second. the first frame starts with a verified lattice state. the sky, waves, reflected sun, foam and wet sand are shaded from the live camera and world. the cloud field follows each view ray to the atmosphere wherever the ray clears the horizon.

the small reading shows the address space and the wind. the cube opens the twelve-vessel computer over the scene. its second reading gives the drawing buffer size and the measured frame rate.

a short native rewind buffer handles recent changes. compressed checkpoints and the visit's input log cover earlier ones. beyond arrival the signed model clock continues on the reversible lattice. a missing checkpoint can cost extra reconstruction time.

the page starts one request for each native input as soon as the browser reads it. the canvas can compile its shader while those requests are in flight. the renderer checks the shader against the native program before the first draw.

## instrument

| Key | Control |
| --- | --- |
| `V` | show or hide the twelve-vessel computer |
| `L` | atmosphere: noon, evening, low sun, overcast |
| `C` | camera: shoreline, waterline, high coast, looking down |
| `W` | press a footprint into the sand and drop a splash into the surf |
| `R` | run time forward or rewind it, through t = 0 and into negative time |
| `Space` | pause |

click the sand to leave a footprint, or the water to drop a splash. drag to look around, scroll to scrub time, and double-click to reset the view.

## build

```sh
npm install
make -C native all   # native self-test, native/ -> public/space/softspace_beach.wasm, wasm-to-native parity
npm run build        # tsc --noEmit && vite build
npm run preview      # serves dist/ on port 4185
npm run verify       # static checks, then live checks in a headless Chromium-family browser
```

the wasm build needs LLVM `clang` and `wasm-ld`; `native/Makefile` names their paths.

`npm run verify` also renders the same scene on two, three and six render lanes, at desktop and phone sizes, and requires the plates to match pixel for pixel.

`public/_headers` and the preview server send `Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp`. the shared plate needs both.

## license

it's under the MIT license. copyright (c) 2026 colony.technology.


## publishing

keep the current live distribution outside the new build directory. run `npm run build`, then `npm run verify`. the [entry check](tests/entry.mjs) compares the early shader with the native program and checks the asset hashes.

run `npm run rollout -- /path/to/live/dist` with the verified live distribution. the first deployment serves the old document with both sets of assets. the second switches the document after repeated public reads match the build. add `--dry-run` to check both plans locally.

### A footprint in the surf

press the sand just ahead of a wave. the heel, arch and toe shapes used by the surface picker also enter the pressure solver. four samples per cell estimate the relief. integer redistribution balances the displaced volume into the rim of each print. each contact step samples water depth at the print, updates its washout and applies the changed bed before flux. when the simulation spans three bands, the bands exchange a single integer depth per print at their existing barrier.

a print starts at its recorded step. while rewinding, the worker opens the earlier key before it decides which births the replay crosses. the initial key also preserves the undisturbed arrival before a visitor's first impulse. the worker and its native module have versioned URLs.

run `node tests/shore.mjs` to compare the same incoming wave with and without a footprint, check the integer bed sum, and replay after shifting the print by 22 cm.
