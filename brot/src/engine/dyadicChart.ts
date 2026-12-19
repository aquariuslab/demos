// src/engine/dyadicChart.ts
// Unified dyadic softspace child-chart re-centering & Pass H 1024-step paged
// reference orbit streaming for arbitrary zoom depth across all 8 fractal families.
//
// At depth d >= 0, total binary fractional precision is Q(d) = 736 + 128 * d bits.
// Exact coordinate:
//   d == 0: exact = localQ                         (standard Q32.736)
//   d >= 1: exact = (prefix_d << 736n) + localQ    where localQ in [0, 2^736)
//           prefix_d = (...((seals[0] << 128n) + seals[1]) << 128n ... + seals[d-1])
// Every 128 bits of zoom seals one 128-bit parent boundary tile onto the reversible
// chart stack and promotes a fresh local child displacement into the same fixed
// Q32.736 WASM register with zero working-slab growth.

import { FRAC_BITS, type FractalFamilyId } from "./landmarks";

export const CHART_STEP_BITS = 128;
export const CHART_BASE_FRAC = FRAC_BITS; // 736
export const CHART_PROMOTE_BITS = 608;    // promote every 128 bits above 608 (~10^183)
export const PASS_H_PAGE_LEN = 1024;
export const CHART_MAGIC = 0x44434854;    // 'DCHT'

const MASK_128 = (1n << 128n) - 1n;
const MASK_32 = 0xffffffffn;
const SEAL_SHIFT = BigInt(CHART_BASE_FRAC - CHART_STEP_BITS); // 608n

export interface DyadicSeal {
  readonly re: bigint;
  readonly im: bigint;
}

export interface DyadicChartDescriptor {
  readonly depth: number;
  readonly dyadicExp: number;
  readonly seals: readonly DyadicSeal[];
}

export interface DyadicPoint {
  readonly chart: DyadicChartDescriptor;
  readonly localReQ: bigint;
  readonly localImQ: bigint;
}

export interface ExactDyadicCoord {
  readonly re: bigint;
  readonly im: bigint;
  readonly qBits: number;
}

export function emptyChart(): DyadicChartDescriptor {
  return { depth: 0, dyadicExp: 0, seals: [] };
}

export function cloneChart(c: DyadicChartDescriptor): DyadicChartDescriptor {
  return {
    depth: c.depth,
    dyadicExp: c.dyadicExp,
    seals: c.seals.map((s) => ({ re: s.re, im: s.im })),
  };
}

export function chartsEqual(a: DyadicChartDescriptor, b: DyadicChartDescriptor): boolean {
  if (a.depth !== b.depth || a.dyadicExp !== b.dyadicExp || a.seals.length !== b.seals.length) {
    return false;
  }
  for (let i = 0; i < a.seals.length; i++) {
    if (a.seals[i].re !== b.seals[i].re || a.seals[i].im !== b.seals[i].im) return false;
  }
  return true;
}

/** Required dyadic child-chart depth for a given log10Zoom (0 for <= ~10^173, +1 per 128 bits). */
export function targetChartDepth(log10Zoom: number): number {
  if (!Number.isFinite(log10Zoom) || log10Zoom <= 170) return 0;
  const zoomBits = Math.floor(log10Zoom * Math.LOG2E * Math.LN10);
  if (zoomBits <= CHART_PROMOTE_BITS) return 0;
  return Math.ceil((zoomBits - CHART_PROMOTE_BITS) / CHART_STEP_BITS);
}

function combinePrefix(seals: readonly DyadicSeal[], axis: "re" | "im"): bigint {
  if (seals.length === 0) return 0n;
  let acc = seals[0][axis];
  for (let i = 1; i < seals.length; i++) {
    acc = (acc << 128n) + seals[i][axis];
  }
  return acc;
}

function splitPrefix(prefix: bigint, depth: number): bigint[] {
  const out = new Array<bigint>(depth);
  let cur = prefix;
  for (let i = depth - 1; i >= 1; i--) {
    out[i] = cur & MASK_128;
    cur >>= 128n;
  }
  out[0] = cur;
  return out;
}

function buildSealsFromPrefixes(prefRe: bigint, prefIm: bigint, depth: number): DyadicSeal[] {
  if (depth <= 0) return [];
  const reParts = splitPrefix(prefRe, depth);
  const imParts = splitPrefix(prefIm, depth);
  const seals: DyadicSeal[] = new Array(depth);
  for (let i = 0; i < depth; i++) {
    seals[i] = { re: reParts[i], im: imParts[i] };
  }
  return seals;
}

/** Reconstruct exact arbitrary-precision fixed-point integer at qBits = 736 + dyadicExp. */
export function exactFromChart(
  chart: DyadicChartDescriptor,
  localReQ: bigint,
  localImQ: bigint,
): ExactDyadicCoord {
  const qBits = CHART_BASE_FRAC + chart.dyadicExp;
  if (chart.depth === 0) {
    return { re: localReQ, im: localImQ, qBits };
  }
  const prefRe = combinePrefix(chart.seals, "re");
  const prefIm = combinePrefix(chart.seals, "im");
  return {
    re: (prefRe << BigInt(CHART_BASE_FRAC)) + localReQ,
    im: (prefIm << BigInt(CHART_BASE_FRAC)) + localImQ,
    qBits,
  };
}

/** Normalize localQ into [0, 2^736) when depth > 0, propagating carries cleanly into sealed parent frames. */
export function normalizeDyadicPoint(
  chart: DyadicChartDescriptor,
  localReQ: bigint,
  localImQ: bigint,
): DyadicPoint {
  if (chart.depth === 0) {
    return { chart, localReQ, localImQ };
  }
  const carryRe = localReQ >> BigInt(CHART_BASE_FRAC);
  const carryIm = localImQ >> BigInt(CHART_BASE_FRAC);
  if (carryRe === 0n && carryIm === 0n) {
    return { chart, localReQ, localImQ };
  }
  const nextLocalRe = localReQ - (carryRe << BigInt(CHART_BASE_FRAC));
  const nextLocalIm = localImQ - (carryIm << BigInt(CHART_BASE_FRAC));
  const prefRe = combinePrefix(chart.seals, "re") + carryRe;
  const prefIm = combinePrefix(chart.seals, "im") + carryIm;
  return {
    chart: {
      depth: chart.depth,
      dyadicExp: chart.dyadicExp,
      seals: buildSealsFromPrefixes(prefRe, prefIm, chart.depth),
    },
    localReQ: nextLocalRe,
    localImQ: nextLocalIm,
  };
}

/** Re-center a dyadic point cleanly to `newDepth` (promoting by sealing 128-bit boundaries or demoting). */
export function rechartDyadicPoint(
  chart: DyadicChartDescriptor,
  localReQ: bigint,
  localImQ: bigint,
  newDepth: number,
): DyadicPoint {
  const target = Math.max(0, Math.trunc(newDepth));
  if (target === chart.depth) {
    return normalizeDyadicPoint(chart, localReQ, localImQ);
  }
  const cur = normalizeDyadicPoint(chart, localReQ, localImQ);
  let depth = cur.chart.depth;
  let seals = cur.chart.seals.slice();
  let lRe = cur.localReQ;
  let lIm = cur.localImQ;

  // Promote: seal top 128 bits of localQ onto the chart stack and open fresh child displacement
  while (depth < target) {
    const sRe = lRe >> SEAL_SHIFT;
    const sIm = lIm >> SEAL_SHIFT;
    const remRe = lRe - (sRe << SEAL_SHIFT);
    const remIm = lIm - (sIm << SEAL_SHIFT);
    seals.push({ re: sRe, im: sIm });
    lRe = remRe << BigInt(CHART_STEP_BITS);
    lIm = remIm << BigInt(CHART_STEP_BITS);
    depth++;
  }

  // Demote: unseal top 128-bit parent boundary back into localQ (rounding half-up on discarded sub-bits)
  const half = 1n << BigInt(CHART_STEP_BITS - 1);
  while (depth > target) {
    const top = seals.pop()!;
    lRe = (top.re << SEAL_SHIFT) + ((lRe + half) >> BigInt(CHART_STEP_BITS));
    lIm = (top.im << SEAL_SHIFT) + ((lIm + half) >> BigInt(CHART_STEP_BITS));
    depth--;
  }

  return normalizeDyadicPoint(
    { depth, dyadicExp: depth * CHART_STEP_BITS, seals },
    lRe,
    lIm,
  );
}

/** Build a DyadicPoint at `depth` from an exact arbitrary-precision integer at `qBits`. */
export function exactToDyadicPoint(
  exactRe: bigint,
  exactIm: bigint,
  qBits: number,
  depth: number,
): DyadicPoint {
  const targetDepth = Math.max(0, Math.trunc(depth));
  const targetQ = CHART_BASE_FRAC + targetDepth * CHART_STEP_BITS;
  let r = exactRe;
  let i = exactIm;
  if (targetQ > qBits) {
    const sh = BigInt(targetQ - qBits);
    r <<= sh;
    i <<= sh;
  } else if (targetQ < qBits) {
    const sh = BigInt(qBits - targetQ);
    const half = 1n << (sh - 1n);
    r = r >= 0n ? (r + half) >> sh : -((-r + half) >> sh);
    i = i >= 0n ? (i + half) >> sh : -((-i + half) >> sh);
  }
  if (targetDepth === 0) {
    return { chart: emptyChart(), localReQ: r, localImQ: i };
  }
  const prefRe = r >> BigInt(CHART_BASE_FRAC);
  const prefIm = i >> BigInt(CHART_BASE_FRAC);
  const lRe = r - (prefRe << BigInt(CHART_BASE_FRAC));
  const lIm = i - (prefIm << BigInt(CHART_BASE_FRAC));
  return {
    chart: {
      depth: targetDepth,
      dyadicExp: targetDepth * CHART_STEP_BITS,
      seals: buildSealsFromPrefixes(prefRe, prefIm, targetDepth),
    },
    localReQ: lRe,
    localImQ: lIm,
  };
}

/** Add an IEEE-754 double * 2^extraExp displacement directly inside the active child chart. */
export function addDoubleExpToDyadic(
  chart: DyadicChartDescriptor,
  localReQ: bigint,
  localImQ: bigint,
  reVal: number,
  imVal: number,
  extraExp: number,
): DyadicPoint {
  const shiftExp = extraExp + chart.dyadicExp;
  const dRe = doubleExpToBigIntQ(reVal, shiftExp, CHART_BASE_FRAC);
  const dIm = doubleExpToBigIntQ(imVal, shiftExp, CHART_BASE_FRAC);
  return normalizeDyadicPoint(chart, localReQ + dRe, localImQ + dIm);
}

const F64_BUF = new ArrayBuffer(8);
const F64_ARR = new Float64Array(F64_BUF);
const U64_ARR = new BigUint64Array(F64_BUF);

/** Exact signed conversion of val * 2^extraExp into Q-bit fixed-point BigInt. */
export function doubleExpToBigIntQ(val: number, extraExp: number, qBits: number): bigint {
  if (!Number.isFinite(val) || val === 0) return 0n;
  F64_ARR[0] = val;
  const bits = U64_ARR[0];
  const neg = (bits >> 63n) !== 0n;
  const rawExp = Number((bits >> 52n) & 0x7ffn);
  const frac = bits & 0xfffffffffffffn;
  const mant = rawExp === 0 ? frac : (1n << 52n) | frac;
  const binExp = (rawExp === 0 ? -1074 : rawExp - 1075) + extraExp;
  const sh = qBits + binExp;
  let q: bigint;
  if (sh >= 0) {
    q = mant << BigInt(sh);
  } else {
    const rsh = BigInt(-sh);
    if (rsh > 60n) {
      q = 0n;
    } else {
      q = (mant + (1n << (rsh - 1n))) >> rsh;
    }
  }
  return neg && q !== 0n ? -q : q;
}

/** Convert exact fixed-point integer (at qBits) to full-53-bit IEEE-754 double. */
export function exactToDouble(q: bigint, qBits: number): number {
  if (q === 0n) return 0;
  const neg = q < 0n;
  const mag = neg ? -q : q;
  const bitLen = mag.toString(2).length;
  const shift = bitLen - 54;
  let mant: number;
  if (shift >= 0) {
    mant = Number(mag >> BigInt(shift));
  } else {
    mant = Number(mag) * Math.pow(2, -shift);
  }
  const val = mant * Math.pow(2, shift - qBits);
  return neg ? -val : val;
}

/** Exact decimal string with arbitrary fractional digit count (valid past 10^1000+). */
export function exactToDecimalString(q: bigint, qBits: number, fracDigits: number): string {
  const neg = q < 0n;
  const mag = neg ? -q : q;
  const qBig = BigInt(qBits);
  const one = 1n << qBig;
  const intPart = mag >> qBig;
  const fracMag = mag & (one - 1n);
  const d = Math.max(6, Math.trunc(fracDigits));
  const pow10 = 10n ** BigInt(d);
  const scaled = (fracMag * pow10 + (one >> 1n)) >> qBig;
  let finalInt = intPart;
  let finalFrac = scaled;
  if (finalFrac >= pow10) {
    finalInt += 1n;
    finalFrac -= pow10;
  }
  let fracStr = finalFrac.toString().padStart(d, "0").replace(/0+$/, "");
  if (fracStr.length === 0) fracStr = "0";
  const sign = neg && (finalInt !== 0n || finalFrac !== 0n) ? "-" : "";
  return `${sign}${finalInt.toString()}.${fracStr}`;
}

/** Parse arbitrary-length signed decimal string (with optional scientific exponent) to Q-bit BigInt. */
export function decimalStringToExact(raw: string, qBits: number): bigint {
  let s = raw.trim();
  if (!s) return 0n;
  let neg = false;
  if (s.startsWith("-")) {
    neg = true;
    s = s.slice(1);
  } else if (s.startsWith("+")) {
    s = s.slice(1);
  }
  let exp10 = 0;
  const eIdx = s.search(/[eE]/);
  if (eIdx >= 0) {
    exp10 = parseInt(s.slice(eIdx + 1), 10) || 0;
    s = s.slice(0, eIdx);
  }
  const parts = s.split(".");
  const intPart = (parts[0] || "0").replace(/[^0-9]/g, "") || "0";
  const fracPart = (parts[1] || "").replace(/[^0-9]/g, "");
  const digits = BigInt(intPart + fracPart);
  const netExp10 = exp10 - fracPart.length;
  const one = 1n << BigInt(qBits);
  let q: bigint;
  if (netExp10 >= 0) {
    q = digits * (10n ** BigInt(netExp10)) * one;
  } else {
    const den = 10n ** BigInt(-netExp10);
    q = (digits * one + (den >> 1n)) / den;
  }
  return neg && q !== 0n ? -q : q;
}

/** Serialize active child-chart descriptor into compact Uint32Array for N2 visit header / reload persistence. */
export function serializeChartDescriptor(chart: DyadicChartDescriptor): Uint32Array {
  if (chart.depth === 0) {
    return new Uint32Array([CHART_MAGIC, 1, 0, 0]);
  }
  // 4 header words + 12 words for signed seals[0] (2 * (sign + 5 limbs)) + 8 words per seals[1..d-1]
  const totalWords = 4 + 12 + (chart.depth - 1) * 8;
  const out = new Uint32Array(totalWords);
  out[0] = CHART_MAGIC;
  out[1] = 1;
  out[2] = chart.depth >>> 0;
  out[3] = chart.dyadicExp >>> 0;

  // seals[0] signed (sign + 5 big-endian 32-bit limbs = 160 bits per axis)
  let pos = 4;
  for (const val of [chart.seals[0].re, chart.seals[0].im]) {
    const neg = val < 0n;
    let mag = neg ? -val : val;
    out[pos] = neg && mag !== 0n ? 1 : 0;
    for (let k = 4; k >= 0; k--) {
      out[pos + 1 + k] = Number(mag & MASK_32) >>> 0;
      mag >>= 32n;
    }
    pos += 6;
  }

  // seals[1..d-1] unsigned 128-bit (4 big-endian 32-bit limbs per axis)
  for (let i = 1; i < chart.depth; i++) {
    for (const val of [chart.seals[i].re, chart.seals[i].im]) {
      let mag = val & MASK_128;
      for (let k = 3; k >= 0; k--) {
        out[pos + k] = Number(mag & MASK_32) >>> 0;
        mag >>= 32n;
      }
      pos += 4;
    }
  }
  return out;
}

/** Validate and deserialize compact Uint32Array back to DyadicChartDescriptor. */
export function deserializeChartDescriptor(words: Uint32Array): DyadicChartDescriptor | null {
  if (!(words instanceof Uint32Array) || words.length < 4) return null;
  if (words[0] !== CHART_MAGIC || words[1] !== 1) return null;
  const depth = words[2] >>> 0;
  const dyadicExp = words[3] >>> 0;
  if (dyadicExp !== depth * CHART_STEP_BITS || depth > 8192) return null;
  if (depth === 0) {
    return words.length === 4 ? emptyChart() : null;
  }
  const need = 4 + 12 + (depth - 1) * 8;
  if (words.length !== need) return null;

  const seals: DyadicSeal[] = new Array(depth);
  let pos = 4;
  const readSigned5 = (): bigint => {
    const neg = words[pos] !== 0;
    let mag = 0n;
    for (let k = 0; k < 5; k++) {
      mag = (mag << 32n) | BigInt(words[pos + 1 + k] >>> 0);
    }
    pos += 6;
    return neg && mag !== 0n ? -mag : mag;
  };
  seals[0] = { re: readSigned5(), im: readSigned5() };

  const readUnsigned4 = (): bigint => {
    let mag = 0n;
    for (let k = 0; k < 4; k++) {
      mag = (mag << 32n) | BigInt(words[pos + k] >>> 0);
    }
    pos += 4;
    return mag;
  };
  for (let i = 1; i < depth; i++) {
    seals[i] = { re: readUnsigned4(), im: readUnsigned4() };
  }
  return { depth, dyadicExp, seals };
}

/** Compute difference (a - b) of two exact dyadic coordinates as double * 2^exp. */
export function exactDiffToDouble(
  aRe: bigint,
  aIm: bigint,
  aQ: number,
  bRe: bigint,
  bIm: bigint,
  bQ: number,
): [number, number] {
  const q = Math.max(aQ, bQ);
  const ar = aQ < q ? aRe << BigInt(q - aQ) : aRe;
  const ai = aQ < q ? aIm << BigInt(q - aQ) : aIm;
  const br = bQ < q ? bRe << BigInt(q - bQ) : bRe;
  const bi = bQ < q ? bIm << BigInt(q - bQ) : bIm;
  return [exactToDouble(ar - br, q), exactToDouble(ai - bi, q)];
}

/** BigInt exact arbitrary-precision Pass H 1024-step page streamer for all escape-time & rational families.
 *  Never allocates an O(maxIter) JS array: reuses a single 1024-step (16 KB) Float64 page buffer
 *  and emits pages sequentially into the WASM resident slab / BLA hierarchy. */
export interface PassHStreamParams {
  family: FractalFamilyId;
  exactRe: bigint;
  exactIm: bigint;
  qBits: number;
  maxIter: number;
  juliaRe: number;
  juliaIm: number;
  power: number;
  novaFlag: boolean;
}

export interface PassHCheckpoint {
  readonly zr: bigint;
  readonly zi: bigint;
}

export interface PassHStreamResult {
  readonly totalLen: number;
  readonly escaped: boolean;
  readonly pageCount: number;
  readonly qWork: number;
  readonly crWork: bigint;
  readonly ciWork: bigint;
  readonly checkpoints: Map<number, PassHCheckpoint>;
}

const PASS_H_PAGE_BUF = new Float64Array(PASS_H_PAGE_LEN * 2);

const bigAbs = (x: bigint): bigint => (x < 0n ? -x : x);

/** Stream exact arbitrary-precision reference orbit in bounded 1024-step Pass H pages. */
export function streamPassHReferenceOrbit(
  params: PassHStreamParams,
  onPage: (pageIdx: number, pageLen: number, isFinal: boolean, data: Float64Array) => void,
): PassHStreamResult {
  const { family, maxIter, power, novaFlag } = params;
  // Pad working precision by 64 guard bits for faithful intermediate rounding
  const pad = 64;
  const Q = params.qBits + pad;
  const Qb = BigInt(Q);
  const Qm1 = Qb - 1n;
  const one = 1n << Qb;
  const fourSq = 4n << (2n * Qb);

  const cr0 = params.exactRe << BigInt(pad);
  const ci0 = params.exactIm << BigInt(pad);

  let zr = 0n;
  let zi = 0n;
  let cr = cr0;
  let ci = ci0;

  if (family === "julia") {
    zr = cr0;
    zi = ci0;
    cr = doubleExpToBigIntQ(params.juliaRe, 0, Q);
    ci = doubleExpToBigIntQ(params.juliaIm, 0, Q);
  } else if (family === "newton") {
    zr = novaFlag ? one : cr0;
    zi = novaFlag ? 0n : ci0;
    cr = novaFlag ? cr0 : 0n;
    ci = novaFlag ? ci0 : 0n;
  }

  const deg = power === 4 ? 4 : 3;
  const nwDeg = BigInt(power === 5 ? 5 : 3);
  const nwKm1 = nwDeg - 1n;
  const nwFive = power === 5;
  const convTolSq = 1n << BigInt(Math.max(0, 2 * Q - 120));

  let totalLen = 0;
  let pageIdx = 0;
  let pagePos = 0;
  let escaped = false;
  const checkpoints = new Map<number, PassHCheckpoint>();

  // Brent cycle checkpoint for Julia fixed points so trapped references stream cleanly
  let cpR = zr;
  let cpI = zi;
  let cpStep = 0;
  let cyclePeriod = 0;

  for (let n = 0; n < maxIter; n++) {
    if (pagePos === 0 && pageIdx >= 6) {
      checkpoints.set(pageIdx, { zr, zi });
    }
    const dr = exactToDouble(zr, Q);
    const di = exactToDouble(zi, Q);

    if (family === "newton" && (!Number.isFinite(dr + di) || Math.max(Math.abs(dr), Math.abs(di)) > 1e14)) {
      escaped = true;
      if (pagePos > 0) {
        onPage(pageIdx, pagePos, true, PASS_H_PAGE_BUF);
        pageIdx++;
        pagePos = 0;
      }
      break;
    }

    PASS_H_PAGE_BUF[pagePos * 2] = dr;
    PASS_H_PAGE_BUF[pagePos * 2 + 1] = di;
    pagePos++;
    totalLen = n + 1;

    let stopNow = false;
    if (family === "newton") {
      // Compute next Newton/Nova iterate at full Q bits
      let r = (zr * zr - zi * zi) >> Qb;
      let s = (zr * zi) >> Qm1;
      if (nwFive) {
        const rr = (r * r - s * s) >> Qb;
        s = (r * s) >> Qm1;
        r = rr;
      }
      const den = r * r + s * s;
      if (den === 0n) {
        stopNow = true;
        escaped = true;
      } else {
        const invR = (r << (2n * Qb)) / den;
        const invI = (-s << (2n * Qb)) / den;
        const nx = (nwKm1 * zr + invR) / nwDeg + cr;
        const ny = (nwKm1 * zi + invI) / nwDeg + ci;
        const dx = nx - zr;
        const dy = ny - zi;
        if ((dx === 0n && dy === 0n) || dx * dx + dy * dy < convTolSq) {
          stopNow = true;
          escaped = true;
        }
        zr = nx;
        zi = ny;
      }
    } else {
      const zr2 = zr * zr;
      const zi2 = zi * zi;
      if (zr2 + zi2 > fourSq) {
        stopNow = true;
        escaped = true;
      } else if (family === "burning_ship") {
        const ax = bigAbs(zr);
        const ay = bigAbs(zi);
        const nx = ((ax * ax - ay * ay) >> Qb) + cr;
        const ny = ((ax * ay) >> Qm1) + ci;
        zr = nx;
        zi = ny;
      } else if (family === "tricorn") {
        const nx = ((zr2 - zi2) >> Qb) + cr;
        const ny = -((zr * zi) >> Qm1) + ci;
        zr = nx;
        zi = ny;
      } else if (family === "multibrot") {
        let tr = (zr2 - zi2) >> Qb;
        let ti = (zr * zi) >> Qm1;
        for (let k = 2; k < deg; k++) {
          const nr = (tr * zr - ti * zi) >> Qb;
          const ni = (tr * zi + ti * zr) >> Qb;
          tr = nr;
          ti = ni;
        }
        zr = tr + cr;
        zi = ti + ci;
      } else {
        // Mandelbrot & Julia: z^2 + c
        const nx = ((zr2 - zi2) >> Qb) + cr;
        const ny = ((zr * zi) >> Qm1) + ci;
        zr = nx;
        zi = ny;
        if (family === "julia" && cyclePeriod === 0) {
          if (n > 0 && zr === cpR && zi === cpI) {
            cyclePeriod = n - cpStep;
          } else if ((n & (n + 1)) === 0) {
            cpStep = n;
            cpR = zr;
            cpI = zi;
          }
        }
      }
    }

    const isLastIter = stopNow || n + 1 === maxIter;
    if (pagePos === PASS_H_PAGE_LEN || isLastIter) {
      onPage(pageIdx, pagePos, isLastIter, PASS_H_PAGE_BUF);
      pageIdx++;
      pagePos = 0;
    }
    if (stopNow) break;
  }

  if (totalLen === 0) {
    PASS_H_PAGE_BUF[0] = 0;
    PASS_H_PAGE_BUF[1] = 0;
    onPage(0, 1, true, PASS_H_PAGE_BUF);
    return { totalLen: 1, escaped: true, pageCount: 1, qWork: Q, crWork: cr, ciWork: ci, checkpoints };
  }
  return { totalLen, escaped, pageCount: pageIdx, qWork: Q, crWork: cr, ciWork: ci, checkpoints };
}

/** Regenerate a single 1024-step Pass H page on demand from its BigInt checkpoint. */
export function regeneratePassHPage(
  family: FractalFamilyId,
  power: number,
  qWork: number,
  cr: bigint,
  ci: bigint,
  startZr: bigint,
  startZi: bigint,
  maxSteps: number,
  outBuf: Float64Array,
): number {
  const Qb = BigInt(qWork);
  const Qm1 = Qb - 1n;
  const fourSq = 4n << (2n * Qb);
  const deg = power === 4 ? 4 : 3;
  const nwDeg = BigInt(power === 5 ? 5 : 3);
  const nwKm1 = nwDeg - 1n;
  const nwFive = power === 5;
  const limit = Math.min(PASS_H_PAGE_LEN, Math.max(1, maxSteps));
  let zr = startZr;
  let zi = startZi;
  let count = 0;

  for (let k = 0; k < limit; k++) {
    const dr = exactToDouble(zr, qWork);
    const di = exactToDouble(zi, qWork);
    if (family === "newton" && (!Number.isFinite(dr + di) || Math.max(Math.abs(dr), Math.abs(di)) > 1e14)) break;
    outBuf[count * 2] = dr;
    outBuf[count * 2 + 1] = di;
    count++;

    if (family === "newton") {
      let r = (zr * zr - zi * zi) >> Qb;
      let s = (zr * zi) >> Qm1;
      if (nwFive) {
        const rr = (r * r - s * s) >> Qb;
        s = (r * s) >> Qm1;
        r = rr;
      }
      const den = r * r + s * s;
      if (den === 0n) break;
      const invR = (r << (2n * Qb)) / den;
      const invI = (-s << (2n * Qb)) / den;
      zr = (nwKm1 * zr + invR) / nwDeg + cr;
      zi = (nwKm1 * zi + invI) / nwDeg + ci;
    } else {
      const zr2 = zr * zr;
      const zi2 = zi * zi;
      if (zr2 + zi2 > fourSq) break;
      if (family === "burning_ship") {
        const ax = bigAbs(zr);
        const ay = bigAbs(zi);
        zr = ((ax * ax - ay * ay) >> Qb) + cr;
        zi = ((ax * ay) >> Qm1) + ci;
      } else if (family === "tricorn") {
        zr = ((zr2 - zi2) >> Qb) + cr;
        zi = -((zr * zi) >> Qm1) + ci;
      } else if (family === "multibrot") {
        let tr = (zr2 - zi2) >> Qb;
        let ti = (zr * zi) >> Qm1;
        for (let m = 2; m < deg; m++) {
          const nr = (tr * zr - ti * zi) >> Qb;
          const ni = (tr * zi + ti * zr) >> Qb;
          tr = nr;
          ti = ni;
        }
        zr = tr + cr;
        zi = ti + ci;
      } else {
        const nx = ((zr2 - zi2) >> Qb) + cr;
        zi = ((zr * zi) >> Qm1) + ci;
        zr = nx;
      }
    }
  }
  return count;
}

/** Dynamic-precision boundary filament finder for Nebulabrot/Buddhabrot at arbitrary child-chart depth.
 *  Finds an escaping Mandelbrot parameter c_seed whose iterate z_k(c_seed) lands at the active
 *  child-chart viewport center (targetRe, targetIm) at full precision Q = qBits + 64, returning
 *  the local linear map dz_k/dc so Metropolis proposals stay locked onto boundary filaments past 10^1000. */
export interface DyadicFilamentSeed {
  readonly k: number;
  readonly escapeIter: number;
  readonly seedRe: bigint;
  readonly seedIm: bigint;
  readonly qBits: number;
  readonly jacRe: number;
  readonly jacIm: number;
  readonly jacExp: number;
  readonly curvRe: number;
  readonly curvIm: number;
}

const FILAMENT_BOUNDARY_RING: ReadonlyArray<readonly [number, number]> = [
  [-0.75, 0.12], [-0.12, 0.74], [-1.25, 0.04], [-0.52, 0.56],
  [0.28, 0.53], [-1.76, 0.01], [-0.15, 1.03], [-0.39, 0.60],
  [0.37, 0.21], [-0.81, 0.19], [-1.16, 0.29], [-1.54, 0.005],
  [-1.94, 0.004], [0.26, 0.01], [-0.10, 0.95], [-0.62, 0.43],
  [-0.745, 0.113], [-0.748, 0.095], [0.32, 0.045], [0.355, 0.355],
  [-0.04, 0.68], [-0.56, 0.64], [-1.38, 0.018], [-1.402, 0.004],
  [0.275, 0.007], [-0.23, 0.82], [-0.95, 0.26], [-1.05, 0.25],
  [-0.72, 0.24], [0.18, 0.58], [-0.48, 0.53], [-1.62, 0.02],
];

function liftFilamentCandidate(
  cr0: number,
  ci0: number,
  k: number,
  escGuess: number,
  targetRe: bigint,
  targetIm: bigint,
  qBits: number,
): DyadicFilamentSeed | null {
  const pad = 64;
  const Q = qBits + pad;
  const tRe = targetRe << BigInt(pad);
  const tIm = targetIm << BigInt(pad);
  let cRe = doubleExpToBigIntQ(cr0, 0, Q);
  let cIm = doubleExpToBigIntQ(ci0, 0, Q);

  const stages: number[] = [];
  for (let p = 96; p < Q; p = Math.min(Q, p * 2)) stages.push(p);
  stages.push(Q);

  let finalDx = 1;
  let finalDy = 0;
  let finalExp = 0;

  for (const prec of stages) {
    const shiftDown = BigInt(Q - prec);
    const pb = BigInt(prec);
    const pm1 = pb - 1n;
    const pOne = 1n << pb;
    const pFour = 4n << (2n * pb);
    let a = cRe >> shiftDown;
    let b = cIm >> shiftDown;
    const tr = tRe >> shiftDown;
    const ti = tIm >> shiftDown;

    for (let it = 0; it < 6; it++) {
      let x = 0n, y = 0n, dx = 0n, dy = 0n;
      let bad = false;
      for (let j = 0; j < k; j++) {
        const ndx = pOne + ((x * dx - y * dy) >> pm1);
        const ndy = (x * dy + y * dx) >> pm1;
        dx = ndx; dy = ndy;
        const nx = a + ((x * x - y * y) >> pb);
        const ny = b + ((x * y) >> pm1);
        x = nx; y = ny;
        if (x * x + y * y > pFour) { bad = true; break; }
      }
      if (bad) return null;
      const er = x - tr;
      const ei = y - ti;
      const den = dx * dx + dy * dy;
      if (den === 0n) return null;
      const dcr = ((er * dx + ei * dy) << pb) / den;
      const dci = ((ei * dx - er * dy) << pb) / den;
      a -= dcr;
      b -= dci;
      if (prec === Q) {
        const dm = Math.max(bigAbs(dx).toString(2).length, bigAbs(dy).toString(2).length);
        const normSh = Math.max(0, dm - 52);
        finalDx = Number(dx >> BigInt(normSh)) * Math.pow(2, normSh - prec);
        finalDy = Number(dy >> BigInt(normSh)) * Math.pow(2, normSh - prec);
        const mag = Math.hypot(finalDx, finalDy);
        if (mag > 0) {
          finalExp = Math.floor(Math.log2(mag));
          finalDx *= Math.pow(2, -finalExp);
          finalDy *= Math.pow(2, -finalExp);
        }
      }
      if (bigAbs(dcr) + bigAbs(dci) <= 8n) break;
    }
    cRe = a << shiftDown;
    cIm = b << shiftDown;
  }

  const cdR = exactToDouble(cRe, Q);
  const cdI = exactToDouble(cIm, Q);
  let x = 0, y = 0, u = 0, v = 0, h = 0, j = 0;
  for (let n = 0; n < k; n++) {
    const nh = 2 * (x * h - y * j) + u * u - v * v;
    const nj = 2 * (x * j + y * h + u * v);
    h = nh; j = nj;
    const nu = 1 + 2 * (x * u - y * v);
    const nv = 2 * (x * v + y * u);
    u = nu; v = nv;
    const nx = x * x - y * y + cdR;
    y = 2 * x * y + cdI;
    x = nx;
  }
  const l1Sq = u * u + v * v;
  let curvRe = 0.08;
  let curvIm = -0.05;
  if (Number.isFinite(h + j) && l1Sq > 1e-12 && l1Sq < 1e120) {
    const l2r = u * u - v * v, l2i = 2 * u * v;
    const den2 = l2r * l2r + l2i * l2i;
    if (den2 > 0) {
      const cr = (h * l2r + j * l2i) / den2;
      const ci = (j * l2r - h * l2i) / den2;
      const cm = Math.hypot(cr, ci);
      if (Number.isFinite(cm) && cm > 1e-9) {
        const cap = Math.min(0.28, 0.06 + 0.18 * Math.tanh(Math.log10(1 + cm) * 0.25));
        curvRe = (cr / cm) * cap;
        curvIm = (ci / cm) * cap;
      }
    }
  }

  return {
    k,
    escapeIter: escGuess,
    seedRe: cRe >> BigInt(pad),
    seedIm: cIm >> BigInt(pad),
    qBits,
    jacRe: finalDx,
    jacIm: finalDy,
    jacExp: finalExp,
    curvRe,
    curvIm,
  };
}

export function solveDyadicFilamentSheets(
  targetRe: bigint,
  targetIm: bigint,
  qBits: number,
  maxSheets = 4,
  minIter = 45,
  maxIter = 2400,
): DyadicFilamentSeed[] {
  const tx = exactToDouble(targetRe, qBits);
  const ty = Math.abs(exactToDouble(targetIm, qBits));
  const tySign = targetIm < 0n ? -1 : 1;

  const candidates: Array<[number, number, number, number]> = [];
  const seeds: Array<readonly [number, number]> = [
    ...FILAMENT_BOUNDARY_RING,
    [tx, ty],
    [tx - 0.04, ty + 0.03],
    [tx + 0.04, ty - 0.03],
    [tx - 0.02, ty - 0.04],
  ];

  for (const [a0, b0] of seeds) {
    if (candidates.length >= maxSheets * 2) break;
    let x = 0, y = 0, dx = 0, dy = 0;
    for (let n = 1; n <= 160; n++) {
      const ndx = 2 * (x * dx - y * dy) + 1;
      const ndy = 2 * (x * dy + y * dx);
      dx = ndx; dy = ndy;
      const nx = x * x - y * y + a0;
      const ny = 2 * x * y + b0;
      x = nx; y = ny;
      if (x * x + y * y > 4) break;
      if (n >= 4) {
        const dist = Math.hypot(x - tx, Math.abs(y) - ty);
        const dm = Math.hypot(dx, dy);
        if (dist < 0.35 && dm > 1 && dm < 1e13) {
          let cr = a0, ci = b0;
          const sy = y < 0 ? -1 : 1;
          let ok = false;
          for (let step = 0; step < 12; step++) {
            let rx = 0, ry = 0, ux = 0, uy = 0;
            let esc = false;
            for (let j = 0; j < n; j++) {
              const nux = 2 * (rx * ux - ry * uy) + 1;
              const nuy = 2 * (rx * uy + ry * ux);
              ux = nux; uy = nuy;
              const nrx = rx * rx - ry * ry + cr;
              const nry = 2 * rx * ry + ci;
              rx = nrx; ry = nry;
              if (rx * rx + ry * ry > 4) { esc = true; break; }
            }
            if (esc) break;
            const er = rx - tx, ei = ry - sy * ty;
            const m2 = ux * ux + uy * uy;
            if (!(m2 > 1e-12 && m2 < 1e28)) break;
            if (Math.hypot(er, ei) < 1e-11) { ok = true; break; }
            cr -= (er * ux + ei * uy) / m2;
            ci -= (ei * ux - er * uy) / m2;
          }
          if (ok) {
            let rx = 0, ry = 0, escAt = -1;
            for (let j = 0; j < maxIter; j++) {
              if (rx * rx + ry * ry > 4) { escAt = j; break; }
              const nrx = rx * rx - ry * ry + cr;
              ry = 2 * rx * ry + ci;
              rx = nrx;
            }
            const signedCi = sy * ci * tySign;
            const dup = candidates.some(([pr, pi, pk]) => pk === n && Math.hypot(pr - cr, pi - signedCi) < 1e-5);
            if (!dup && escAt >= minIter && escAt > n) {
              candidates.push([cr, signedCi, n, escAt]);
              break;
            }
          }
        }
      }
    }
  }

  const out: DyadicFilamentSeed[] = [];
  for (const [cr0, ci0, k, escGuess] of candidates) {
    if (out.length >= maxSheets) break;
    const lifted = liftFilamentCandidate(cr0, ci0, k, escGuess, targetRe, targetIm, qBits);
    if (lifted) out.push(lifted);
  }
  return out;
}

export function solveDyadicFilamentSeed(
  targetRe: bigint,
  targetIm: bigint,
  qBits: number,
  minIter = 45,
  maxIter = 2400,
): DyadicFilamentSeed | null {
  return solveDyadicFilamentSheets(targetRe, targetIm, qBits, 1, minIter, maxIter)[0] ?? null;
}
