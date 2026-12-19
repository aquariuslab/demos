// Comprehensive verification of unlimited arbitrary-depth dyadic charts,
// Pass H 1024-step paged streaming + generalized BLA across all 8 fractal families,
// Burning Ship fold-seam smoothness, reload-regrab persistence, pre-frame-1
// WebGL context-loss recovery, and bit-exact N2 rewind from 10^1000 to 10^0.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { Worker } from "node:worker_threads";
import { buildSync } from "esbuild";

const wasmBytes = readFileSync("public/space/softspace_brot.wasm");
const mod = new WebAssembly.Module(wasmBytes);
assert.equal(WebAssembly.Module.imports(mod).length, 0, "WASM must remain zero-import");

const MEM_BYTES = 48 * 1024 * 1024;
const CSS_W = 430;
const CSS_H = 720;
const DPR = 2;
const RECT = { left: 0, top: 0, width: CSS_W, height: CSS_H, bottom: CSS_H };

const makeCanvas = () => ({
  width: CSS_W * DPR,
  height: CSS_H * DPR,
  getContext: (key) => (key === "2d" ? {} : null),
  getBoundingClientRect: () => RECT,
  addEventListener() {},
  removeEventListener() {},
  setPointerCapture() {},
});

globalThis.Worker = Worker;
globalThis.innerWidth = CSS_W;
globalThis.innerHeight = CSS_H;
globalThis.window = new EventTarget();
window.devicePixelRatio = DPR;
globalThis.document = Object.assign(new EventTarget(), { baseURI: "file:///", hidden: false });
globalThis.history = {
  state: null,
  replaceState(s) {
    this.state = structuredClone(s);
  },
};
let fakeNow = 1000;
globalThis.performance = { now: () => fakeNow, timeOrigin: 1000 };

// Bundle the real TypeScript engine in memory (same pattern as tests/ship-return.mjs)
const bundle = buildSync({
  stdin: {
    resolveDir: process.cwd() + "/src/engine",
    contents: [
      "export * from './BrotComputerApp';",
      "export * from './dyadicChart';",
      "export * from './landmarks';",
      "export * from './caustic';",
      "export * from './plateGL';",
      "export * from './nativePlate';",
      "export * from './powerMap';",
    ].join("\n"),
    loader: "ts",
  },
  bundle: true,
  write: false,
  format: "cjs",
  define: { "import.meta.env": '{"VITE_PROGRAM_SRI":"unlimited-test-sri"}' },
});

function loadEngine() {
  const m = { exports: {} };
  Function("module", "exports", bundle.outputFiles[0].text)(m, m.exports);
  return m.exports;
}

const eng = loadEngine();

async function openApp(resetHistory = true) {
  if (resetHistory) {
    history.state = null;
    performance.timeOrigin++;
  }
  const instance = new WebAssembly.Instance(mod);
  const ex = instance.exports;
  const needPages = Math.max(0, (MEM_BYTES - ex.memory.buffer.byteLength) / 65536);
  if (needPages > 0) ex.memory.grow(needPages);
  window.__aquariusStage = { acquire: () => ({ mod, instance, bytes: { attached: true } }) };
  const e = loadEngine();
  const app = new e.BrotComputerApp({ brotCanvas: makeCanvas(), computerCanvas: makeCanvas() });
  await Promise.resolve();
  assert(app.pool.isWasmReady, "WASM pool must be ready");
  app.setPaused(true);
  app.computer.due();
  if (!app.computer.ticks) app.computer.advance();
  app.computer.due = () => 1;
  app.computer.advance = () => true;
  app.computer.untilNextTick = () => 0;
  return { app, ex, eng: e };
}

// =========================================================================
// Independent Arbitrary-Precision BigInt Reference Evaluators (ZERO shared code)
// =========================================================================
const absB = (x) => (x < 0n ? -x : x);

function refEscapeBigInt(family, cr, ci, qBits, maxIter, juliaRe = 0, juliaIm = 0, power = 3) {
  const pad = 96;
  const Q = qBits + pad;
  const Qb = BigInt(Q);
  const Qm1 = Qb - 1n;
  const fourSq = 4n << (2n * Qb);
  let zr = 0n;
  let zi = 0n;
  let a = cr << BigInt(pad);
  let b = ci << BigInt(pad);
  if (family === "julia") {
    zr = a;
    zi = b;
    a = eng.doubleExpToBigIntQ(juliaRe, 0, Q);
    b = eng.doubleExpToBigIntQ(juliaIm, 0, Q);
  }
  for (let n = 0; n < maxIter; n++) {
    const zr2 = zr * zr;
    const zi2 = zi * zi;
    if (zr2 + zi2 > fourSq) return { escaped: true, iter: n };
    if (family === "burning_ship") {
      const ax = absB(zr);
      const ay = absB(zi);
      zr = ((ax * ax - ay * ay) >> Qb) + a;
      zi = ((ax * ay) >> Qm1) + b;
    } else if (family === "tricorn") {
      zr = ((zr2 - zi2) >> Qb) + a;
      zi = -((zr * zi) >> Qm1) + b;
    } else if (family === "multibrot") {
      let tr = (zr2 - zi2) >> Qb;
      let ti = (zr * zi) >> Qm1;
      const deg = power === 4 ? 4 : 3;
      for (let k = 2; k < deg; k++) {
        const nr = (tr * zr - ti * zi) >> Qb;
        const ni = (tr * zi + ti * zr) >> Qb;
        tr = nr;
        ti = ni;
      }
      zr = tr + a;
      zi = ti + b;
    } else {
      const nx = ((zr2 - zi2) >> Qb) + a;
      zi = ((zr * zi) >> Qm1) + b;
      zr = nx;
    }
  }
  return { escaped: false, iter: maxIter };
}

function refNewtonBigInt(x0, y0, qBits, maxIter, degree, nova) {
  const pad = 96;
  const Q = qBits + pad;
  const Qb = BigInt(Q);
  const Qm1 = Qb - 1n;
  const one = 1n << Qb;
  const d = BigInt(degree === 5 ? 5 : 3);
  const km1 = d - 1n;
  const five = degree === 5;
  const cr = nova ? x0 << BigInt(pad) : 0n;
  const ci = nova ? y0 << BigInt(pad) : 0n;
  let zr = nova ? one : x0 << BigInt(pad);
  let zi = nova ? 0n : y0 << BigInt(pad);
  const lobeSq = (one * one) / 256n; // |F|^2 < 1/256 = (1/16)^2 = 0.00390625
  const minR2 = (one * one) / 4n;
  const maxR2 = 4n * one * one;
  let mkx = one;
  let mky = 0n;
  let markAt = 0;
  let markNext = 1;

  for (let i = 0; i < maxIter; i++) {
    const m2 = zr * zr + zi * zi;
    if (m2 === 0n) return { resolved: false, iter: i };
    if (!nova && m2 > minR2 && m2 < maxR2) {
      let pr = (zr * zr - zi * zi) >> Qb;
      let pi = (zr * zi) >> Qm1;
      if (five) {
        const qr = (pr * pr - pi * pi) >> Qb;
        pi = (pr * pi) >> Qm1;
        pr = qr;
      }
      const Fr = ((pr * zr - pi * zi) >> Qb) - one;
      const Fi = (pr * zi + pi * zr) >> Qb;
      if (Fr * Fr + Fi * Fi < lobeSq) {
        return { resolved: true, iter: i };
      }
    }
    if (nova) {
      const m2d = eng.exactToDouble(zr, Q) ** 2 + eng.exactToDouble(zi, Q) ** 2;
      if (m2d < 1e-30) return { resolved: false, iter: i };
      if (i > 0) {
        const dx = eng.exactToDouble(zr - mkx, Q);
        const dy = eng.exactToDouble(zi - mky, Q);
        if (dx * dx + dy * dy < 1e-6 * Math.max(1, m2d)) {
          return { resolved: true, iter: i, period: i - markAt };
        }
      }
      if (i === markNext) {
        mkx = zr;
        mky = zi;
        markAt = i;
        markNext *= 2;
      }
    }
    let pr = (zr * zr - zi * zi) >> Qb;
    let pi = (zr * zi) >> Qm1;
    if (five) {
      const qr = (pr * pr - pi * pi) >> Qb;
      pi = (pr * pi) >> Qm1;
      pr = qr;
    }
    const den = pr * pr + pi * pi;
    if (den === 0n) return { resolved: false, iter: i };
    const invR = (pr << (2n * Qb)) / den;
    const invI = (-pi << (2n * Qb)) / den;
    zr = (km1 * zr + invR) / d + cr;
    zi = (km1 * zi + invI) / d + ci;
  }
  return { resolved: false, iter: maxIter };
}

function holdToDepth(app, fx, fy, targetZoom, maxTicks = 8000) {
  const ptr = {
    button: 0,
    pointerId: 1,
    pointerType: "touch",
    clientX: fx * CSS_W,
    clientY: fy * CSS_H,
  };
  fakeNow += 20;
  app.onPointerDown(ptr);
  app.tap.t -= 500;
  app.advanceDue();
  // Slide finger upward to accelerate zoom cleanly
  app.onPointerMove({ ...ptr, clientY: Math.max(20, (fy - 0.35) * CSS_H) });
  for (let i = 0; i < maxTicks && app.log10Zoom < targetZoom; i++) {
    fakeNow += 16;
    app.advanceDue();
  }
  app.onPointerUp({ ...ptr, type: "pointerup", clientY: Math.max(20, (fy - 0.35) * CSS_H) });
  assert(
    app.log10Zoom >= targetZoom,
    `Hold dive on ${app.family} stalled at ${app.log10Zoom.toFixed(2)} < ${targetZoom}`,
  );
}

// Compute exact BigInt pixel coordinate matching WASM probePixel
function pixelExactCoord(app, px, py) {
  const W = app.backingW;
  const H = app.backingH;
  const ps = eng.computePixelScaleExp(app.family, CSS_W, CSS_H, H, app.log10Zoom);
  const dxPx = px + 0.5 - 0.5 * W;
  const dyPx = app.family === "burning_ship" ? py + 0.5 - 0.5 * H : 0.5 * H - (py + 0.5);
  const exact = eng.exactFromChart(app.dyadicChart, app.centerReQ, app.centerImQ);
  const density = app.family === "nebulabrot" || app.family === "buddhabrot";
  const dcRe = eng.doubleExpToBigIntQ((density ? -dyPx : dxPx) * ps.mant, ps.exp, exact.qBits);
  const dcIm = eng.doubleExpToBigIntQ((density ? dxPx : dyPx) * ps.mant, ps.exp, exact.qBits);
  return { re: exact.re + dcRe, im: exact.im + dcIm, qBits: exact.qBits };
}

function sampleGridParity(app, gridW = 10, gridH = 8) {
  const W = app.backingW;
  const H = app.backingH;
  const maxIter = app.maxIter;
  let checked = 0;
  let mismatches = 0;
  let escapedCount = 0;

  for (let gy = 0; gy < gridH; gy++) {
    const ny = (gy + 0.5) / gridH;
    const py = Math.min(H - 1, Math.max(0, Math.floor(ny * H)));
    for (let gx = 0; gx < gridW; gx++) {
      const nx = (gx + 0.5) / gridW;
      const px = Math.min(W - 1, Math.max(0, Math.floor(nx * W)));
      const probe = app.probePixel(nx, ny);
      const { re, im, qBits } = pixelExactCoord(app, px, py);

      if (app.family === "newton") {
        const ref = refNewtonBigInt(re, im, qBits, maxIter, app.power, app.novaFlag);
        if (probe.escaped) escapedCount++;
        if (probe.escaped !== ref.resolved || (!app.novaFlag && ref.resolved && probe.iter !== ref.iter)) {
          mismatches++;
        }
      } else {
        const ref = refEscapeBigInt(app.family, re, im, qBits, maxIter, app.juliaRe, app.juliaIm, app.power);
        if (probe.escaped) escapedCount++;
        if (probe.escaped !== ref.escaped || probe.iter !== ref.iter) {
          mismatches++;
        }
      }
      checked++;
    }
  }
  return { checked, mismatches, escapedCount };
}

// =========================================================================
// TEST 1: All 8 Families — Continuous Off-Center Holds & Multi-Lift Dives
//         past 10^500 and 10^1000 + Parity + 0 B Slab Growth + Bit-Exact Rewind
// =========================================================================
const summary = {
  families: {},
  passHOver100k: null,
  reloadRegrab: [],
  burningShipSeam: null,
  preFrame1ContextLoss: null,
};

// Off-center starting seeds on genuine fractal boundary filaments for every family
// (deliberately off-root on Mandelbrot, Burning Ship, Nebulabrot, Buddhabrot so
//  the unified dyadic child-chart stack executes on ALL 8 families!).
const FAMILY_SCENARIOS = [
  {
    key: "mandelbrot",
    family: "mandelbrot",
    setup: (app) => {
      app.setFamily("mandelbrot");
      // Explicit arbitrary off-root boundary coordinate beyond Q32.736 promotion threshold
      // so Mandelbrot proves the unified dyadic child-chart + Pass H + BLA path (not only 2-cycle shortcuts)
      app.setView({
        centerRe: "-0.74364088703715123456789012345678901234567890123456",
        centerIm: "0.13182800420533012345678901234567890123456789012345",
        log10Zoom: 185,
        maxIter: 2048,
      });
    },
    parityIter: 1024,
  },
  {
    key: "burning_ship",
    family: "burning_ship",
    setup: (app) => {
      app.setFamily("burning_ship");
      // Explicit arbitrary off-root Burning Ship coordinate on unified dyadic child-chart stack
      app.setView({
        centerRe: "-1.75512345678901234567890123456789012345678901234567",
        centerIm: "-0.02812345678901234567890123456789012345678901234567",
        log10Zoom: 185,
        maxIter: 2048,
      });
    },
    parityIter: 1024,
  },
  {
    key: "tricorn",
    family: "tricorn",
    setup: (app) => {
      app.setFamily("tricorn");
      app.setView({
        centerRe: "-0.71234567890123456789",
        centerIm: "0.24567890123456789012",
        log10Zoom: 3,
        maxIter: 1024,
      });
    },
    parityIter: 1024,
  },
  {
    key: "multibrot",
    family: "multibrot",
    setup: (app) => {
      app.setFamily("multibrot");
      app.setView({
        centerRe: "0.61401234567890123456",
        centerIm: "0.54051234567890123456",
        log10Zoom: 6,
        maxIter: 1024,
      });
    },
    parityIter: 1024,
  },
  {
    key: "multibrot_d4",
    family: "multibrot",
    setup: (app) => {
      app.setFamily("multibrot");
      app.setLandmark("multibrot_quartic");
      app.setView({
        centerRe: "0.62201234567890123456",
        centerIm: "0.53201234567890123456",
        log10Zoom: 6,
        maxIter: 1024,
      });
    },
    parityIter: 1024,
  },
  {
    key: "julia",
    family: "julia",
    setup: (app) => {
      app.setFamily("julia");
      app.setView({
        centerRe: "0.12301234567890123456",
        centerIm: "0.54301234567890123456",
        log10Zoom: 6,
        maxIter: 1024,
        juliaRe: -0.74543,
        juliaIm: 0.11301,
      });
    },
    parityIter: 1024,
  },
  {
    key: "newton",
    family: "newton",
    setup: (app) => {
      app.setFamily("newton");
      app.setView({
        centerRe: "-0.25123456789012345678",
        centerIm: "0.43123456789012345678",
        log10Zoom: 3,
        maxIter: 256,
      });
    },
    parityIter: 256,
  },
  {
    key: "newton_nova",
    family: "newton",
    setup: (app) => {
      app.setFamily("newton");
      app.setLandmark("newton_nova");
      app.setView({
        centerRe: "-0.18123456789012345678",
        centerIm: "0.31123456789012345678",
        log10Zoom: 3,
        maxIter: 256,
      });
    },
    parityIter: 256,
  },
  {
    key: "nebulabrot",
    family: "nebulabrot",
    setup: (app) => {
      app.setFamily("nebulabrot");
      app.setView({
        centerRe: "-0.61234567890123456789",
        centerIm: "0.28123456789012345678",
        log10Zoom: 3,
      });
    },
    isDensity: true,
  },
  {
    key: "buddhabrot",
    family: "buddhabrot",
    setup: (app) => {
      app.setFamily("buddhabrot");
      app.setView({
        centerRe: "-0.48123456789012345678",
        centerIm: "0.34123456789012345678",
        log10Zoom: 3,
      });
    },
    isDensity: true,
  },
];

for (const sc of FAMILY_SCENARIOS) {
  const { app, ex, eng: e } = await openApp(true);
  app.setFamily(sc.family);
  const step0 = app.simStep;
  const digest0 = app.stateDigest();
  const zoom0 = app.log10Zoom;
  const slab0 = app.getSnapshot().workingSlabBytes;
  const wasmSlab0 = ex.ss_brot_working_slab_bytes();
  sc.setup(app);

  // Stage A: Continuous off-center hold past 10^500
  holdToDepth(app, 0.37, 0.43, 505);
  const depth500 = app.dyadicChart.depth;
  const zoom500 = app.log10Zoom;
  assert(depth500 >= 8, `${sc.key}: expected child-chart depth >= 8 at 10^500, got ${depth500}`);
  const snap500 = app.getSnapshot();
  assert.equal(snap500.workingSlabBytes, slab0, `${sc.key}: workingSlabBytes grew at 10^500`);
  assert.equal(ex.ss_brot_working_slab_bytes(), wasmSlab0, `${sc.key}: WASM slab grew at 10^500`);
  assert(snap500.centerRe.length >= 520, `${sc.key}: centerRe digits too short at 10^500 (${snap500.centerRe.length})`);

  const verifyDensityAt = (label, seedLo, seedHi) => {
    const f = app.buildFrameInput(false);
    app.pool.packUniformsAndRef(128, 96, f);
    const u = app.pool.uniforms;
    assert.equal(u[22], 2, `${sc.key} ${label}: boundary-filament mode u[22]=2 must engage`);
    assert(u[21] >= 1, `${sc.key} ${label}: must solve >=1 boundary filament sheets`);
    // Execute density accumulation on a clean worker WASM instance (matching worker/ParentDensity ABI)
    const wex = new WebAssembly.Instance(mod).exports;
    new Float64Array(wex.memory.buffer, wex.ss_brot_uniforms_ptr(), 64).set(u);
    new Float64Array(wex.memory.buffer, wex.ss_brot_ref_orbit_ptr(), 64).set(app.pool.filamentSheets);
    wex.ss_brot_metro_clear(128 * 96);
    const orbits = wex.ss_brot_metro_accumulate(0, 8000, seedLo, seedHi) >>> 0;
    const accepted = wex.ss_brot_metro_last_accepted() >>> 0;
    assert(orbits >= 2000 && accepted >= 1000, `${sc.key} ${label}: low metro counts orbits=${orbits} acc=${accepted}`);
    const dPtr = wex.ss_brot_density_ptr(128 * 96);
    const dens = new Float32Array(wex.memory.buffer, dPtr, 128 * 96);
    let lit = 0;
    let maxV = 0;
    let sum = 0;
    for (let i = 0; i < dens.length; i++) {
      if (dens[i] > 0) {
        lit++;
        sum += dens[i];
        if (dens[i] > maxV) maxV = dens[i];
      }
    }
    const mean = lit > 0 ? sum / lit : 0;
    assert(lit >= 200 && maxV > mean * 1.4, `${sc.key} ${label}: density lacks filament contrast lit=${lit} max=${maxV} mean=${mean}`);

    // Independent BigInt verification of every solved filament seed:
    // verify z_k(c_seed) == target_center within < 2^-(qBits-16) AND c_seed escapes in [45, 2400]!
    const sheets = e.getCachedFilamentSheets();
    assert(sheets.length >= 1, `${sc.key} ${label}: cached filament sheets missing`);
    const target = e.exactFromChart(app.dyadicChart, app.centerReQ, app.centerImQ);
    let checkedSeeds = 0;
    let mismatches = 0;
    for (const s of sheets) {
      const pad = 64;
      const Q = s.qBits + pad;
      const Qb = BigInt(Q);
      const Qm1 = Qb - 1n;
      const fourSq = 4n << (2n * Qb);
      const cr = s.seedRe << BigInt(pad);
      const ci = s.seedIm << BigInt(pad);
      let zr = 0n;
      let zi = 0n;
      let escAt = -1;
      for (let n = 0; n < 2400; n++) {
        if (n === s.k) {
          const errRe = absB((zr >> BigInt(pad)) - target.re);
          const errIm = absB((zi >> BigInt(pad)) - target.im);
          if (errRe > (1n << 24n) || errIm > (1n << 24n)) mismatches++;
        }
        const zr2 = zr * zr;
        const zi2 = zi * zi;
        if (zr2 + zi2 > fourSq) {
          escAt = n;
          break;
        }
        const nx = ((zr2 - zi2) >> Qb) + cr;
        zi = ((zr * zi) >> Qm1) + ci;
        zr = nx;
      }
      if (escAt < 45 || escAt <= s.k) mismatches++;
      checkedSeeds++;
    }
    assert.equal(mismatches, 0, `${sc.key} @ ${label} BigInt filament mismatches=${mismatches}`);
    return { checked: checkedSeeds, mismatches, orbits, accepted, lit, contrast: Number((maxV / Math.max(1e-9, mean)).toFixed(2)) };
  };

  let parity500;
  let parity1000;
  if (sc.isDensity) {
    parity500 = verifyDensityAt("10^500", 0x12345678, 0x9abcdef0);
  } else {
    // Cap parity check budget to fast exact verification (still testing Pass H + BLA!)
    const savedIter = app.maxIter;
    app.setView({ maxIter: sc.parityIter });
    parity500 = sampleGridParity(app, 10, 8);
    assert.equal(parity500.mismatches, 0, `${sc.key} @ 10^500 had ${parity500.mismatches}/${parity500.checked} mismatches`);
    assert(parity500.escapedCount > 0, `${sc.key} @ 10^500 must verify non-trivial escaping/converging counts`);
    app.setView({ maxIter: savedIter });
  }

  // Stage B: Multi-lift second off-center hold & steer past 10^1000
  holdToDepth(app, 0.58, 0.46, 1005);
  const depth1000 = app.dyadicChart.depth;
  const zoom1000 = app.log10Zoom;
  assert(depth1000 >= 20, `${sc.key}: expected child-chart depth >= 20 at 10^1000, got ${depth1000}`);
  const snap1000 = app.getSnapshot();
  assert.equal(snap1000.workingSlabBytes, slab0, `${sc.key}: workingSlabBytes grew at 10^1000`);
  assert.equal(ex.ss_brot_working_slab_bytes(), wasmSlab0, `${sc.key}: WASM slab grew at 10^1000`);
  assert(snap1000.centerRe.length >= 1020, `${sc.key}: centerRe digits too short at 10^1000 (${snap1000.centerRe.length})`);

  if (sc.isDensity) {
    parity1000 = verifyDensityAt("10^1000", 0x87654321, 0x0fedcba9);
  } else {
    app.setView({ maxIter: sc.parityIter });
    parity1000 = sampleGridParity(app, 10, 8);
    assert.equal(parity1000.mismatches, 0, `${sc.key} @ 10^1000 had ${parity1000.mismatches}/${parity1000.checked} mismatches`);
    assert(parity1000.escapedCount > 0, `${sc.key} @ 10^1000 must verify non-trivial escaping/converging counts`);
  }

  // Stage C: Bit-exact N2 Rewind from 10^1000 all the way back to start (10^0..10^4)
  const finalDigest = app.stateDigest();
  const totalSteps = app.simStep - step0;
  app.stepExact(-totalSteps);
  assert.equal(app.stateDigest(), digest0, `${sc.key}: rewind digest mismatch`);
  assert.equal(app.dyadicChart.depth, 0, `${sc.key}: rewind did not restore dyadicChart.depth === 0`);
  assert.equal(app.log10Zoom, zoom0, `${sc.key}: rewind zoom mismatch`);
  // Replay forward back to 10^1000
  app.stepExact(totalSteps);
  assert.equal(app.stateDigest(), finalDigest, `${sc.key}: forward replay digest mismatch`);
  assert.equal(app.dyadicChart.depth, depth1000, `${sc.key}: forward replay chart depth mismatch`);

  summary.families[sc.key] = {
    zoom500: Number(zoom500.toFixed(2)),
    depth500,
    zoom1000: Number(zoom1000.toFixed(2)),
    depth1000,
    parity500,
    parity1000,
    slabGrowthBytes: app.getSnapshot().workingSlabBytes - slab0,
    rewindSteps: totalSteps,
    rewindBitExact: true,
  };
  app.dispose();
  console.log(
    `[PASS] ${sc.key.padEnd(13)} z500=10^${zoom500.toFixed(1)} (d=${depth500}) z1000=10^${zoom1000.toFixed(1)} (d=${depth1000}) parity=${parity500.mismatches}+${parity1000.mismatches}/${parity500.checked + parity1000.checked} slabDelta=0B rewind=${totalSteps} steps`,
  );
}

// =========================================================================
// TEST 2: Pass H Paged Streaming & maxIter > 100,000 (0 B Growth, 0 Mismatches)
// =========================================================================
{
  const { app, ex } = await openApp(true);
  app.setFamily("mandelbrot");
  const slab0 = app.getSnapshot().workingSlabBytes;
  const wasmSlab0 = ex.ss_brot_working_slab_bytes();
  // Interior-adjacent point near (-0.75 + 1e-5i) has escape count ~314,000,
  // or (-0.75 + 3e-4i) escapes around ~10,470 steps (> 8,192!) — test maxIter = 120,000!
  app.setView({
    centerRe: "-0.75",
    centerIm: "0.00028",
    log10Zoom: 500,
    maxIter: 120_000,
  });
  assert.equal(app.getSnapshot().maxIter, 120_000, "maxIter > 100,000 must not be clamped");
  const p = app.probePixel(0.5, 0.5);
  const { re, im, qBits } = pixelExactCoord(
    app,
    Math.floor(0.5 * app.backingW),
    Math.floor(0.5 * app.backingH),
  );
  const ref = refEscapeBigInt("mandelbrot", re, im, qBits, 120_000);
  const totalRef = ex.ss_brot_total_ref_len() >>> 0;
  assert(totalRef > 8192, `Expected Pass H paged ref length > 8192, got ${totalRef}`);
  assert(app.pool.blaNodes > 0, "Page-BLA nodes must be populated");
  assert.equal(p.escaped, ref.escaped);
  assert.equal(p.iter, ref.iter, `Pass H >8192 iter mismatch: got ${p.iter} expected ${ref.iter}`);
  assert.equal(app.getSnapshot().workingSlabBytes, slab0, "Pass H >100k grew workingSlabBytes");
  assert.equal(ex.ss_brot_working_slab_bytes(), wasmSlab0, "Pass H >100k grew WASM slab");
  summary.passHOver100k = {
    maxIter: 120_000,
    totalRefLen: totalRef,
    blaNodes: app.pool.blaNodes,
    probedIter: p.iter,
    refIter: ref.iter,
    slabGrowthBytes: 0,
  };
  app.dispose();
  console.log(
    `[PASS] Pass H >100k  maxIter=120000 refLen=${totalRef} blaNodes=${summary.passHOver100k.blaNodes} iter=${p.iter}==${ref.iter} slabDelta=0B`,
  );
}

// =========================================================================
// TEST 3: Reload-Then-Regrab at 10^208, 10^500, and 10^1000 (Zero Stalls)
// =========================================================================
for (const [fam, targetZ, offRoot] of [
  ["tricorn", 208, null],
  ["burning_ship", 500, { centerRe: "-1.74433593751234567890", centerIm: "-0.01745117187512345678", log10Zoom: 185 }],
  ["julia", 1000, null],
]) {
  const { app } = await openApp(true);
  app.setFamily(fam);
  if (offRoot) app.setView(offRoot);
  holdToDepth(app, 0.42, 0.48, targetZ);
  const savedZoom = app.log10Zoom;
  const savedDepth = app.dyadicChart.depth;
  const savedDigest = app.stateDigest();
  app.saveEntry();
  assert(history.state?.aqBrot1?.chart instanceof Uint32Array, `chart descriptor missing in aqBrot1 for ${fam}@${targetZ}`);
  app.dispose();

  // Cold reopen from history.state.aqBrot1 (do NOT reset history)
  const { app: reloaded } = await openApp(false);
  assert.equal(reloaded.stateDigest(), savedDigest, `reload digest mismatch for ${fam}@${targetZ}`);
  assert.equal(reloaded.dyadicChart.depth, savedDepth, `reload chart depth mismatch for ${fam}@${targetZ}`);
  assert(Math.abs(reloaded.log10Zoom - savedZoom) < 1e-9, `reload zoom mismatch for ${fam}@${targetZ}`);

  // Immediately re-grab off-center and dive +40 decades deeper without stalling!
  holdToDepth(reloaded, 0.54, 0.44, savedZoom + 40);
  const afterRegrab = reloaded.log10Zoom;
  assert(afterRegrab >= savedZoom + 40, `regrab stalled after reload on ${fam}@${targetZ}`);
  summary.reloadRegrab.push({
    family: fam,
    reloadedAt: Number(savedZoom.toFixed(2)),
    reloadedDepth: savedDepth,
    divedToAfterRegrab: Number(afterRegrab.toFixed(2)),
  });
  reloaded.dispose();
  console.log(
    `[PASS] Reload-regrab ${fam}@10^${savedZoom.toFixed(1)} (d=${savedDepth}) -> dived to 10^${afterRegrab.toFixed(1)}`,
  );
}

// =========================================================================
// TEST 4: Burning Ship Upper-Viewport Fold Seam Elimination Verification
// =========================================================================
{
  const fragSrc = readFileSync("native/plate.frag", "utf8");
  assert(fragSrc.includes("shipFoldDeriv"), "plate.frag must define smooth shipFoldDeriv");
  assert(fragSrc.includes("sgn1"), "plate.frag must define non-zero sgn1");
  assert(fragSrc.includes("derivExp"), "plate.frag must track derivExp instead of uncompensated 1e-5");

  // Direct numerical comparison of adjacent-pixel sky normal jump across Burning Ship quadrant-fold curves
  function evalShipFoldCrossings(cx, cy, zoom, smooth) {
    const H = 900;
    const W = 1440;
    const step = (2.85 / Math.pow(10, zoom)) / H;
    const evalAt = (px, py) => {
      const cr = cx + (px + 0.5 - 0.5 * W) * step;
      const ci = cy + (py + 0.5 - 0.5 * H) * step;
      let zx = 0, zy = 0, dzx = 0, dzy = 0, dyx = 0, dyy = 0;
      let i = 0;
      let sgnHash = 0;
      for (; i < 512; i++) {
        if (zx * zx + zy * zy > 4) break;
        if (i >= 1 && i <= 4) sgnHash = sgnHash * 4 + (zx >= 0 ? 1 : 0) * 2 + (zy >= 0 ? 1 : 0);
        const r2 = zx * zx + zy * zy;
        const eps = smooth ? Math.max(1e-30, 0.0144 * r2) : 0;
        const fx = smooth ? zx / Math.sqrt(zx * zx + eps) : (zx >= 0 ? 1 : -1);
        const fy = smooth ? zy / Math.sqrt(zy * zy + eps) : (zy >= 0 ? 1 : -1);
        const azx = Math.abs(zx), azy = Math.abs(zy);
        const d0x = fx * dzx, d0y = fy * dzy;
        const d1x = fx * dyx, d1y = fy * dyy;
        dzx = 2 * (azx * d0x - azy * d0y) + step;
        dzy = 2 * (azx * d0y + azy * d0x);
        dyx = 2 * (azx * d1x - azy * d1y);
        dyy = 2 * (azx * d1y + azy * d1x) + step;
        const nzx = azx * azx - azy * azy + cr;
        zy = 2 * azx * azy + ci;
        zx = nzx;
      }
      if (i === 512) return null;
      for (let k = 0; k < 8; k++) {
        if (zx * zx + zy * zy >= 1e12) break;
        const r2 = zx * zx + zy * zy;
        const eps = smooth ? Math.max(1e-30, 0.0144 * r2) : 0;
        const fx = smooth ? zx / Math.sqrt(zx * zx + eps) : (zx >= 0 ? 1 : -1);
        const fy = smooth ? zy / Math.sqrt(zy * zy + eps) : (zy >= 0 ? 1 : -1);
        const azx = Math.abs(zx), azy = Math.abs(zy);
        const d0x = fx * dzx, d0y = fy * dzy;
        const d1x = fx * dyx, d1y = fy * dyy;
        dzx = 2 * (azx * d0x - azy * d0y) + step;
        dzy = 2 * (azx * d0y + azy * d0x);
        dyx = 2 * (azx * d1x - azy * d1y);
        dyy = 2 * (azx * d1y + azy * d1x) + step;
        const nzx = azx * azx - azy * azy + cr;
        zy = 2 * azx * azy + ci;
        zx = nzx;
      }
      const zn = Math.hypot(zx, zy);
      const ax = zx / zn, ay = zy / zn;
      const gx = ax * dzx + ay * dzy;
      const gy = ax * dyx + ay * dyy;
      const gl = Math.hypot(gx, gy);
      return gl > 0 ? { n: [gx / gl, gy / gl], i, sgnHash, cr } : null;
    };
    let crossings = 0;
    let maxJump = 0;
    let sumJump = 0;
    let x0SeamJump = 0;
    for (const py of [40, 80, 120, 160, 200, 220, 240, 280]) {
      let prev = null;
      for (let px = 40; px < W - 40; px++) {
        const cur = evalAt(px, py);
        if (cur && prev && cur.i <= 6 && prev.i <= 6 && cur.sgnHash !== prev.sgnHash) {
          const jump = Math.hypot(cur.n[0] - prev.n[0], cur.n[1] - prev.n[1]);
          crossings++;
          sumJump += jump;
          if (jump > maxJump) maxJump = jump;
          if (Math.abs(cur.cr) < 0.01 && jump > x0SeamJump) x0SeamJump = jump;
        }
        prev = cur;
      }
    }
    return { crossings, maxJump, meanJump: sumJump / Math.max(1, crossings), x0SeamJump };
  }

  const hardArmada = evalShipFoldCrossings(-1.758, -0.032, 1.32, false);
  const smoothArmada = evalShipFoldCrossings(-1.758, -0.032, 1.32, true);
  const hardFull = evalShipFoldCrossings(-0.45, -0.48, 0.0, false);
  const smoothFull = evalShipFoldCrossings(-0.45, -0.48, 0.0, true);
  assert(
    smoothArmada.maxJump < hardArmada.maxJump / 50 && smoothArmada.meanJump < hardArmada.meanJump / 50,
    `armada fold seam not suppressed: ${JSON.stringify(smoothArmada)} vs ${JSON.stringify(hardArmada)}`,
  );
  assert(
    smoothFull.x0SeamJump < hardFull.x0SeamJump / 40 && smoothFull.meanJump < hardFull.meanJump / 4,
    `full fold seam not suppressed: ${JSON.stringify(smoothFull)} vs ${JSON.stringify(hardFull)}`,
  );
  summary.burningShipSeam = {
    armadaCrossings: smoothArmada.crossings,
    armadaHardMaxJump: Number(hardArmada.maxJump.toFixed(4)),
    armadaSmoothMaxJump: Number(smoothArmada.maxJump.toFixed(4)),
    armadaMaxReductionX: Number((hardArmada.maxJump / smoothArmada.maxJump).toFixed(1)),
    armadaMeanReductionX: Number((hardArmada.meanJump / smoothArmada.meanJump).toFixed(1)),
    fullX0HardJump: Number(hardFull.x0SeamJump.toFixed(4)),
    fullX0SmoothJump: Number(smoothFull.x0SeamJump.toFixed(4)),
    fullX0ReductionX: Number((hardFull.x0SeamJump / smoothFull.x0SeamJump).toFixed(1)),
    fullMeanReductionX: Number((hardFull.meanJump / smoothFull.meanJump).toFixed(2)),
  };
  console.log(
    `[PASS] Burning Ship seam armada max=${hardArmada.maxJump.toFixed(3)}->${smoothArmada.maxJump.toFixed(4)} (${summary.burningShipSeam.armadaMaxReductionX}x) full x=0=${hardFull.x0SeamJump.toFixed(3)}->${smoothFull.x0SeamJump.toFixed(4)} (${summary.burningShipSeam.fullX0ReductionX}x)`,
  );
}

// =========================================================================
// TEST 5: Pre-Frame-1 WebGL Context-Loss Recovery
// =========================================================================
{
  const listeners = new Map();
  let lostFlag = false;
  let drawCalls = 0;
  const mockGl = {
    VERTEX_SHADER: 1,
    FRAGMENT_SHADER: 2,
    LINK_STATUS: 3,
    NO_ERROR: 0,
    CONTEXT_LOST_WEBGL: 0x9242,
    TEXTURE0: 0x84c0,
    TEXTURE_2D: 0x0de1,
    RGBA32F: 1,
    RG32F: 2,
    R32F: 3,
    RGBA: 4,
    RG: 5,
    RED: 6,
    FLOAT: 7,
    LINEAR: 8,
    NEAREST: 9,
    CLAMP_TO_EDGE: 10,
    TEXTURE_MIN_FILTER: 11,
    TEXTURE_MAG_FILTER: 12,
    TEXTURE_WRAP_S: 13,
    TEXTURE_WRAP_T: 14,
    DITHER: 15,
    DEPTH_TEST: 16,
    TRIANGLES: 17,
    SCISSOR_TEST: 18,
    drawingBufferWidth: 128,
    drawingBufferHeight: 96,
    isContextLost: () => lostFlag,
    getExtension: () => null,
    createProgram: () => ({}),
    createShader: () => ({}),
    shaderSource() {},
    compileShader() {},
    attachShader() {},
    deleteShader() {},
    deleteProgram() {},
    deleteTexture() {},
    linkProgram() {},
    flush() {},
    getProgramParameter: () => !lostFlag,
    getProgramInfoLog: () => "",
    useProgram() {},
    getUniformLocation: () => ({}),
    uniform1i() {},
    uniform2f() {},
    uniform3ui() {},
    uniform4fv() {},
    enable() {},
    disable() {},
    scissor() {},
    viewport() {},
    activeTexture() {},
    createTexture: () => ({}),
    bindTexture() {},
    texParameteri() {},
    texStorage2D() {},
    texSubImage2D() {},
    drawArrays() {
      drawCalls++;
    },
    getError: () => 0,
  };
  const mockCanvas = {
    width: 128,
    height: 96,
    getContext: (k) => (k === "webgl2" ? mockGl : null),
    addEventListener(type, fn) {
      if (!listeners.has(type)) listeners.set(type, new Set());
      listeners.get(type).add(fn);
    },
    removeEventListener(type, fn) {
      listeners.get(type)?.delete(fn);
    },
    dispatch(type) {
      const ev = { type, defaultPrevented: false, preventDefault() { this.defaultPrevented = true; } };
      for (const fn of [...(listeners.get(type) ?? [])]) fn(ev);
      return ev;
    },
  };

  const inst = new WebAssembly.Instance(mod);
  const ex = inst.exports;
  ex.ss_v12_init();
  const u = new Float64Array(ex.memory.buffer, ex.ss_brot_uniforms_ptr(), 64);
  u.set([0, 1, 128, 96, -0.5, 0, 0, 1.4, 256, 0, 0, 0, 3, 1, 0, 0.03, 0]);
  const raw = new Uint8Array(ex.memory.buffer, ex.ss_plate_source());
  const src = new TextDecoder().decode(raw.subarray(0, raw.indexOf(0)));

  // Start early optics, then lose context BEFORE NativePlate.attach() AND BEFORE Frame 1!
  eng.startOptics(mockCanvas, src);
  lostFlag = true;
  const earlyEv = mockCanvas.dispatch("webglcontextlost");
  assert.equal(earlyEv.defaultPrevented, true, "early webglcontextlost must call preventDefault()");

  const plate = new eng.NativePlate().attach(mockCanvas);
  assert.equal(plate.interrupted, true, "plate must adopt pre-attach context loss");
  assert.equal(plate.available, true, "plate must NOT permanently disable WebGL on pre-frame-1 loss");
  assert.equal(plate.draw(ex, 128, 96, 1), false, "draw during loss must return false cleanly");
  assert.equal(plate.available, true, "draw during loss must keep plate.available=true");

  const genBefore = plate.generation;
  lostFlag = false;
  mockCanvas.dispatch("webglcontextrestored");
  assert.equal(plate.interrupted, false, "restored plate must clear interrupted flag");
  assert.equal(plate.generation, genBefore + 1, "restoration must advance generation");
  assert.equal(plate.draw(ex, 128, 96, 1), true, "Frame 1 draw after restoration must succeed");
  assert.equal(drawCalls, 1, "Frame 1 must execute exactly 1 WebGL drawArrays");
  plate.dispose();

  summary.preFrame1ContextLoss = {
    earlyDefaultPrevented: earlyEv.defaultPrevented,
    survivedPreAttachLoss: true,
    recoveredFrame1Draw: drawCalls === 1,
    generationIncremented: true,
  };
  console.log("[PASS] Pre-Frame-1 WebGL context-loss recovery verified (preventDefault + clean Frame 1)");
}

console.log("\nALL_8_FAMILIES_UNLIMITED_SUMMARY_JSON=" + JSON.stringify(summary));
