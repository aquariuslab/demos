# aquarius beach

[![aquarius beach](.github/social-preview.jpg)](https://beach.aquariuslab.org/)

Walk along the shore in [aquarius beach](https://beach.aquariuslab.org/). Touch the water, leave a footprint, then reverse time.

Place a footprint near the wet edge. Hold still on the next wave for 380 ms. Slide left to pull it back across the footprint or right to see it return. Release to resume from that instant. The depth in millimetres comes from the same 10 cm water column throughout the gesture. It reads the active surface reconstruction, including the roller filter. A point outside the simulated grid reports only time.

Run `node tests/scrub.mjs` with the preview running and Playwright Core plus its WebKit browser installed. The test visits the same water column on both sides of a footprint, checks exact replay, then releases a moving gesture. Set `CHROMIUM` to a browser executable to repeat the test there.

## What runs

The sea uses a 512 × 256 integer contact lattice. Its clock runs at 120 steps per simulated second. The first frame starts with a verified lattice state. The sky, waves, reflected sun, foam and wet sand are shaded from the live camera and world. The cloud field follows each view ray to the atmosphere wherever the ray clears the horizon.

The small reading shows the address space and the wind. The cube opens the twelve-vessel computer over the scene. Its second reading gives the drawing buffer size and the measured frame rate.

A short native rewind buffer handles recent changes. Compressed checkpoints and the visit's input log cover earlier ones. Beyond arrival the signed model clock continues on the reversible lattice. A missing checkpoint can cost extra reconstruction time.

The page starts one request for each native input as soon as the browser reads it. The canvas can compile its shader while those requests are in flight. The renderer checks the shader against the native program before the first draw.

## Instrument

| Key | Control |
| --- | --- |
| `V` | show or hide the twelve-vessel computer |
| `L` | atmosphere: noon, evening, low sun, overcast |
| `C` | camera: shoreline, waterline, high coast, looking down |
| `W` | press a footprint into the sand and drop a splash into the surf |
| `R` | run time forward or rewind it, through t = 0 and into negative time |
| `Space` | pause |

Click the sand to leave a footprint, or the water to drop a splash. Drag to look around, scroll to scrub time, and double-click to reset the view.

## Build

```sh
npm install
make -C native all   # native self-test, native/ -> public/space/softspace_beach.wasm, wasm-to-native parity
npm run build        # tsc --noEmit && vite build
npm run preview      # serves dist/ on port 4185
npm run verify       # static checks, then live checks in a headless Chromium-family browser
```

The wasm build needs LLVM `clang` and `wasm-ld`; `native/Makefile` names their paths.

`npm run verify` also renders the same scene on two, three and six render lanes, at desktop and phone sizes, and requires the plates to match pixel for pixel.

`public/_headers` and the preview server send `Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp`. The shared plate needs both.

## License

It's under the MIT license. Copyright (c) 2026 colony.technology.


## Publishing

Keep the current live distribution outside the new build directory. Run `npm run build`, then `npm run verify`. The [entry check](tests/entry.mjs) compares the early shader with the native program and checks the asset hashes.

Run `npm run rollout -- /path/to/live/dist` with the verified live distribution. The first deployment serves the old document with both sets of assets. The second switches the document after repeated public reads match the build. Add `--dry-run` to check both plans locally.

### A footprint in the surf

Press the sand just ahead of a wave. The heel, arch and toe shapes used by the surface picker also enter the pressure solver. Four samples per cell estimate the relief. Integer redistribution balances the displaced volume into the rim of each print. Each contact step samples water depth at the print, updates its washout and applies the changed bed before flux. When the simulation spans three bands, the bands exchange a single integer depth per print at their existing barrier.

A print starts at its recorded step. While rewinding, the worker opens the earlier key before it decides which births the replay crosses. The initial key also preserves the undisturbed arrival before a visitor's first impulse. The worker and its native module have versioned URLs.

Run `node tests/shore.mjs` to compare the same incoming wave with and without a footprint, check the integer bed sum, and replay after shifting the print by 22 cm.
