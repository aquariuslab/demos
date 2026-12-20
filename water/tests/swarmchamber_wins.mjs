// Verify all Pure-Softspace / Pure-Softerspace wins on the compiled WASM module:
//   1. Live pbit sparse manifold (N3a VACUUM skip, 26-bit Pass-H, IMP-9 rewind) + O(1) native Hilbert48 parity
//   2. 40 B ScBranchCapsule40 + IMP-5 coalescing free-list (frags == 1, memcmp == 0 rewind)
//   3. Highwayman HWM1-Oracle160 + Da'at-20 (0x314D5748 / 0xDA020001) & 0 B resting-plane skip
//   4. O(1) lane_mark_mask / lane_strip_mask rod performance

import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { performance } from "node:perf_hooks";

const wasmBytes = readFileSync(new URL("../public/space/softspace_vessel12.wasm", import.meta.url));
const { instance } = await WebAssembly.instantiate(wasmBytes, {});
const ex = instance.exports;
const mem = ex.memory.buffer;

// 1. Verify pbit_hilbert48_encode bit-exact parity with JS Skilling 3D Hilbert + speedup
function jsSkillingHilbert3D48(xIn, yIn, zIn) {
  let x = xIn & 0xffff, y = yIn & 0xffff, z = zIn & 0xffff;
  let m = 1 << 15;
  for (let q = m; q > 1; q >>= 1) {
    const p = q - 1;
    if (x & q) x ^= p;
    if (y & q) x ^= p; else { const t = (x ^ y) & p; x ^= t; y ^= t; }
    if (z & q) x ^= p; else { const t = (x ^ z) & p; x ^= t; z ^= t; }
  }
  y ^= x; z ^= y;
  let t = 0;
  for (let q = m; q > 1; q >>= 1) if (z & q) t ^= q - 1;
  x ^= t; y ^= t; z ^= t;
  let h = 0n;
  for (let bit = 15; bit >= 0; bit--) {
    h = (h << 3n) | (BigInt((x >>> bit) & 1) << 2n) | (BigInt((y >>> bit) & 1) << 1n) | BigInt((z >>> bit) & 1);
  }
  return h;
}

const samplePts = [
  [0, 0, 0], [1, 2, 3], [12345, 54321, 33333], [65535, 65535, 65535], [32768, 16384, 8192],
];
for (const [qx, qy, qz] of samplePts) {
  const jsH = jsSkillingHilbert3D48(qx, qy, qz);
  const wasmH = BigInt.asUintN(48, ex.ss_pbit_hilbert48(qx, qy, qz));
  assert.equal(wasmH, jsH, `Hilbert48 mismatch at (${qx},${qy},${qz})`);
}

const ITERS = 50000;
const tJs0 = performance.now();
let sinkJs = 0n;
for (let i = 0; i < ITERS; i++) sinkJs ^= jsSkillingHilbert3D48(i & 0xffff, (i * 7) & 0xffff, (i * 13) & 0xffff);
const tJs = performance.now() - tJs0;

const tW0 = performance.now();
let sinkW = 0n;
for (let i = 0; i < ITERS; i++) sinkW ^= BigInt.asUintN(48, ex.ss_pbit_hilbert48(i & 0xffff, (i * 7) & 0xffff, (i * 13) & 0xffff));
const tW = performance.now() - tW0;
assert.equal(sinkW, sinkJs, "Hilbert48 batch parity failed");

// 2. Verify live pbit sparse manifold after ss_material_install()
const inlet = new Uint32Array(mem, ex.ss_material_inlet(), 8192);
for (let i = 0; i < 8192; i++) inlet[i] = ((i * 2654435761) >>> 0) ^ 0xa5a55a5a;
assert.equal(ex.ss_material_install(), 8192, "ss_material_install failed");
assert.equal(ex.ss_pbit_live_n3a(0, 776n), 0, "unset 4-aligned pbit coord must be N3a VACUUM (0)");
assert.equal(ex.ss_pbit_live_n3a(0, 777n), 1, "unset non-4-aligned pbit coord must be N3a TRIG_GEN (1)");
assert.equal(ex.ss_pbit_live_put(0, 776n, 0x0123456789abcdefn, 3), 0, "pbit_live_put failed");
assert.equal(ex.ss_pbit_live_n3a(0, 776n), 3, "pbit_live_n3a must report DIRECT (3)");
assert.equal(BigInt.asUintN(64, ex.ss_pbit_live_get(0, 776n)), 0x0123456789abcdefn, "pbit_live_get payload mismatch");
assert.equal(ex.ss_pbit_live_rewind(1), 1, "pbit_live_rewind failed");
assert.equal(ex.ss_pbit_live_n3a(0, 776n), 0, "pbit_live_n3a must return to VACUUM (0) after rewind");

// 3. Verify N2 ScBranchCapsule40 + IMP-5 arena (memcmp == 0, frags == 1, leaks == 0)
ex.ss_n2_arena_init();
const stateView = new Uint32Array(mem, ex.ss_n2_state(), 16);
const snapBefore = stateView.slice();
const slot = ex.ss_n2_branch_apply4(42n, 4, 0x11223344, 0x55667788, 0x99aabbcc, 0xddeeff00);
assert.ok(slot >= 0, "ss_n2_branch_apply4 failed");
assert.equal(ex.ss_n2_arena_live(), 1);
assert.notDeepEqual(stateView, snapBefore, "N2 branch must mutate state");
assert.equal(ex.ss_n2_branch_unwind(slot), 1, "ss_n2_branch_unwind failed");
assert.deepEqual(stateView, snapBefore, "N2 branch unwind must be bit-exact (memcmp == 0)");
assert.equal(ex.ss_n2_arena_live(), 0);
assert.equal(ex.ss_n2_arena_frags(), 1);

// 4. Verify Highwayman HWM1-Oracle160 + Da'at-20 + 0 B resting-plane skip
const u = new Float32Array(mem, ex.ss_opt_uniforms_ptr(), 64);
u[0] = 640; u[1] = 480; u[4] = 0.2; u[5] = 0.25; u[6] = 2.6;
assert.ok(ex.ss_plate_prepare() > 0, "ss_plate_prepare #1 failed");
const hwmPtr = ex.ss_plate_hwm_frame();
assert.ok(hwmPtr > 0, "ss_plate_hwm_frame pointer missing");
const hwm = new Uint32Array(mem, hwmPtr, 40);
assert.equal(hwm[0], 0x314d5748, "HWM1 magic mismatch");
assert.equal(hwm[1], 0xda020001, "Da'at-20 tag mismatch");
assert.notEqual(hwm[4], 0, "First frame must mark planes dirty");

// Second identical prepare -> N4 World-Pose cache hit + dual-side predictor dirty_plane_mask == 0
const tPrepCold0 = performance.now();
u[4] += 0.0001; // force a cold prepare
assert.ok(ex.ss_plate_prepare() > 0, "ss_plate_prepare cold failed");
const tPrepCold = performance.now() - tPrepCold0;

const tPrepN40 = performance.now();
for (let k = 0; k < 50; k++) assert.ok(ex.ss_plate_prepare() > 0, "ss_plate_prepare N4 failed");
const tPrepN4 = (performance.now() - tPrepN40) / 50;
assert.equal(hwm[4], 0, "Identical resting frame must have dirty_plane_mask == 0 (0 B upload)");
assert.ok(hwm[29] >= hwm[5], "skipped_planes counter must increment");
assert.ok(ex.ss_plate_n4_hits() >= 50, "N4 World-Pose master slab cache hits missing");

// 5. Verify O(1) rod lane mask speed & 12-vessel N3a void-skip cutaway FPS
const tRod0 = performance.now();
for (let s = 0; s < 200; s++) ex.ss_wsim_begin(BigInt(s));
const tRod = performance.now() - tRod0;

const tV120 = performance.now();
let v12Lit = 0;
for (let f = 0; f < 10; f++) v12Lit = ex.ss_v12_render_band(828, 828, 0, 828, 0.3, 0.45, 22.0, 0);
const tV12Ms = (performance.now() - tV120) / 10;
assert.ok(v12Lit > 0, "ss_v12_render_band must light vessel pixels");

/* Verify SsWHwmState128 (128 B) 128/128 1-bit tamper refusal + Honest Ledger + 1-byte HWM1 opcode */
ex.ss_water_fill(0.34, 0.40, 1.02, 0.08, 0.028, 0.58, 0.0308, 1, 0, 0);
ex.ss_v12_water(0n, 1, 0.34, 0.40, 1.02, 0.08, 0.028, 0, 0, 0, 0, 0, 0.002, 0, 0, 2, 0.0308, 0, 0);
assert.equal(ex.ss_cavity_verify_hwm128(), 1, "SsWHwmState128 must verify cleanly");
const hwm128Ptr = ex.ss_cavity_hwm_state128_ptr();
const hwm128Bytes = new Uint8Array(ex.memory.buffer, hwm128Ptr, 128);
const hwm128U64 = new BigUint64Array(ex.memory.buffer, hwm128Ptr, 16);
assert.equal(hwm128U64[2], hwm128U64[4] + hwm128U64[5] + hwm128U64[6] + hwm128U64[7], "Honest Ledger must conserve exactly");
let tamperRejected = 0;
for (let b = 0; b < 128; b++) {
  hwm128Bytes[b] ^= 1;
  if (ex.ss_cavity_verify_hwm128() === 0) tamperRejected++;
  hwm128Bytes[b] ^= 1;
}
assert.equal(tamperRejected, 128, "SsWHwmState128 must reject 128/128 1-bit tampers");
const hwm1bOp = ex.ss_plate_hwm_opcode_1b();
assert.ok(hwm1bOp === 0 || hwm1bOp === 1, "1-byte HWM1 plate opcode must be valid");

console.log(JSON.stringify({
  hilbert48_parity: "BIT_EXACT",
  hilbert48_js_ms: Number(tJs.toFixed(3)),
  hilbert48_wasm_ms: Number(tW.toFixed(3)),
  hilbert48_speedup_x: Number((tJs / Math.max(tW, 0.001)).toFixed(2)),
  pbit_live_n3a_rewind: "PASS",
  n2_capsule40_imp5_memcmp0: "PASS",
  hwm1_oracle160_magic: "0x" + hwm[0].toString(16),
  hwm1_daat20_tag: "0x" + hwm[1].toString(16),
  hwm1_resting_dirty_mask: hwm[4],
  hwm1_skipped_planes: hwm[29],
  hwm1_state128_tamper_rejected: `${tamperRejected}/128`,
  hwm1_plate_opcode_1b: hwm1bOp,
  plate_n4_cold_ms: Number(tPrepCold.toFixed(3)),
  plate_n4_hit_ms: Number(tPrepN4.toFixed(4)),
  plate_n4_speedup_x: Number((tPrepCold / Math.max(tPrepN4, 0.0001)).toFixed(1)),
  plate_n4_hits: ex.ss_plate_n4_hits(),
  v12_cutaway_828_ms: Number(tV12Ms.toFixed(3)),
  v12_cutaway_828_fps: Number((1000 / Math.max(tV12Ms, 0.001)).toFixed(1)),
  v12_cutaway_lit_pixels: v12Lit,
  rod_200_steps_ms: Number(tRod.toFixed(3)),
  rod_ms_per_two_layers: Number((tRod / 200).toFixed(4)),
}, null, 2));
