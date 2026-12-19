// A material address stays attached to one live parcel across the visit.
// The Hilbert key is its current spatial index, separate from its identity.
export type ScaleTierIndex = 0 | 1 | 2 | 3;

export interface ScaleTierSpec {
  readonly index: ScaleTierIndex;
  readonly label: "1.00e15" | "1.00e18" | "1.00e21" | "1.00e24";
  readonly population: bigint;
  /** Physical vessel volume expansion multiplier rendered live in softspace_optics.wasm. */
  readonly volumeScale: number;
}

export const SCALE_TIERS: readonly [ScaleTierSpec, ScaleTierSpec, ScaleTierSpec, ScaleTierSpec] = [
  { index: 0, label: "1.00e15", population: 1_000_000_000_000_000n, volumeScale: 1.00 },
  { index: 1, label: "1.00e18", population: 1_000_000_000_000_000_000n, volumeScale: 1.16 },
  { index: 2, label: "1.00e21", population: 1_000_000_000_000_000_000_000n, volumeScale: 1.34 },
  { index: 3, label: "1.00e24", population: 1_000_000_000_000_000_000_000_000n, volumeScale: 1.54 },
] as const;

export interface ProbedMolecule {
  readonly id: bigint;
  readonly cell: number;
  readonly x: number;
  readonly y: number;
  readonly z: number;
  readonly hilbertKey48: bigint;
  /** Exact contact in the co-moving one-dimensional channel. */
  readonly contact?: NonNullable<ReturnType<import("./fluidKernel").FluidKernel["materialContact"]>>;
  /** Cumulative heat of the parent parcel, shared by its subaddresses. */
  readonly parcelViscousHeatJ?: number;
}

function clampU16(v: number): number {
  return v <= 0 ? 0 : v >= 65535 ? 65535 : (v + 0.5) | 0;
}

let nativeHilbert48: ((qx: number, qy: number, qz: number) => bigint) | null = null;

/** Bind native WASM pbit_hilbert48_encode for O(1) branchless 3D Hilbert keys. */
export function bindNativeHilbert48(fn: ((qx: number, qy: number, qz: number) => bigint) | null): void {
  nativeHilbert48 = fn;
}

/** Exact 48-bit Skilling 3D Hilbert curve index over 16-bit (x, y, z) lattice coordinates. */
export function skillingHilbert3D48(xIn: number, yIn: number, zIn: number): bigint {
  const fn = nativeHilbert48 ?? (globalThis as { __ssPbitHilbert48?: (qx: number, qy: number, qz: number) => bigint }).__ssPbitHilbert48;
  if (fn) return fn(xIn & 0xffff, yIn & 0xffff, zIn & 0xffff);
  let x = xIn & 0xffff;
  let y = yIn & 0xffff;
  let z = zIn & 0xffff;

  let m = 1 << 15;
  for (let q = m; q > 1; q >>= 1) {
    const p = q - 1;
    if (x & q) x ^= p;
    if (y & q) x ^= p;
    else {
      const t = (x ^ y) & p;
      x ^= t;
      y ^= t;
    }
    if (z & q) x ^= p;
    else {
      const t = (x ^ z) & p;
      x ^= t;
      z ^= t;
    }
  }
  y ^= x;
  z ^= y;
  let t = 0;
  for (let q = m; q > 1; q >>= 1) {
    if (z & q) t ^= q - 1;
  }
  x ^= t;
  y ^= t;
  z ^= t;

  let h = 0n;
  for (let bit = 15; bit >= 0; bit--) {
    const b0 = BigInt((x >>> bit) & 1);
    const b1 = BigInt((y >>> bit) & 1);
    const b2 = BigInt((z >>> bit) & 1);
    h = (h << 3n) | (b0 << 2n) | (b1 << 1n) | b2;
  }
  return h;
}

// A Tide-style address partition lifted to three dimensions. The
// 8192 equal blocks each have (6250 k)^2 (3125 k) sites at tier k.
// Split into small exact indices before converting to floating point.
export function probeMoleculeO1(
  id: bigint, tier: ScaleTierIndex,
  px: Float32Array, py: Float32Array, pz: Float32Array,
  spacing: number, volumeScale: number, offset2=0,
): ProbedMolecule | null {
  const population=SCALE_TIERS[tier].population;
  if(id<0n || id>=population || px.length!==8192)return null;
  const block=population/8192n;
  const parcelIdx=Number(id/block),lane=id%block;
  const width=6250n*10n**BigInt(tier);
  const pitch=.84*spacing;
  // A site pitch is 1,280 units. The signed displacement is in half
  // units. Preserve it in binary64 up to the final world-space addition.
  const x=px[parcelIdx]+pitch*((Number(lane%width)+.5+offset2/2560)/Number(width)-.5);
  const y=py[parcelIdx]+pitch*((Number(lane/(width*width))+.5)/Number(width/2n)-.5);
  const z=pz[parcelIdx]+pitch*((Number(lane/width%width)+.5)/Number(width)-.5);

  const span = 2.4 * Math.max(1.0, volumeScale);
  const qx = clampU16(((x + span) / (span * 2)) * 65535);
  const qy = clampU16(((y + 0.6) / (3.0 * Math.max(1.0, volumeScale))) * 65535);
  const qz = clampU16(((z + span) / (span * 2)) * 65535);
  const hilbertKey48 = skillingHilbert3D48(qx, qy, qz);

  return {
    id,
    cell: parcelIdx,
    x,
    y,
    z,
    hilbertKey48,
  };
}

// Independent discrete partition for the address read by ss_surface_packet.
export function glintAddress(cell:number, word:number, tier:ScaleTierIndex):bigint {
  const w=6250n*10n**BigInt(tier);
  const x=BigInt(word&65535)*w>>16n, z=BigInt(word>>>16)*w>>16n;
  return (BigInt(cell)+1n)*(w*w*(w/2n))-w*w+z*w+x;
}
