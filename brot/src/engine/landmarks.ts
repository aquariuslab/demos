// src/engine/landmarks.ts
// All 8 fractal families, curated high-precision landmarks (205 exact decimal digits for
// deep perturbation + BLA + rebasing up to 1e150+), exact Q32.736 BigInt fixed-point
// conversions, and overflow-free zoomLabel formatting.

export type FractalFamilyId =
  | "mandelbrot"
  | "nebulabrot"
  | "buddhabrot"
  | "burning_ship"
  | "julia"
  | "tricorn"
  | "multibrot"
  | "newton";

export type PaletteId =
  | "obsidian_silver"
  | "aquarius_amber"
  | "spectral_blackbody"
  | "distance_relief";

export interface LandmarkSpec {
  readonly id: string;
  readonly family: FractalFamilyId;
  readonly label: string;
  readonly centerRe: string;
  readonly centerIm: string;
  readonly log10Zoom: number;
  readonly maxIter: number;
  readonly juliaRe?: number;
  readonly juliaIm?: number;
  readonly power?: number;
  readonly exposure?: number;
}

export const FAMILY_ORDER: readonly FractalFamilyId[] = [
  "mandelbrot",
  "nebulabrot",
  "buddhabrot",
  "burning_ship",
  "julia",
  "tricorn",
  "multibrot",
  "newton",
] as const;

export const PALETTE_ORDER: readonly PaletteId[] = [
  "obsidian_silver",
  "aquarius_amber",
  "spectral_blackbody",
  "distance_relief",
] as const;

export function familyIndexOf(family: FractalFamilyId): number {
  const idx = FAMILY_ORDER.indexOf(family);
  return idx >= 0 ? idx : 0;
}

export function paletteIndexOf(palette: PaletteId): number {
  const idx = PALETTE_ORDER.indexOf(palette);
  return idx >= 0 ? idx : 0;
}

export function isMetropolisFamily(family: FractalFamilyId): boolean {
  return family === "nebulabrot" || family === "buddhabrot";
}

/** Exact log10Zoom formatting matching /^\d\.\d\de[+-]\d{2,}$/ with zero float overflow past 1e308. */
export function formatZoomLabel(log10Zoom: number): string {
  const safe = Number.isFinite(log10Zoom) ? log10Zoom : 0;
  let e = Math.floor(safe + 1e-9);
  let m = Math.pow(10, safe - e);
  if (m.toFixed(2) === "10.00") {
    m /= 10;
    e += 1;
  }
  const sign = e < 0 ? "-" : "+";
  const expStr = String(Math.abs(e)).padStart(2, "0");
  return `${m.toFixed(2)}e${sign}${expStr}`;
}

/** Aspect-safe base half-height at zoom=1 so the full set clears top readout (~40px)
 *  and bottom dock (~70px) with >=8% margin in the shorter dimension on desktop & portrait mobile. */
export function computeBaseHalfHeight(family: FractalFamilyId, cssW: number, cssH: number): number {
  const aspect = Math.max(0.25, cssW / Math.max(1, cssH));
  if (family === "nebulabrot" || family === "buddhabrot") {
    // Upright seated figure: Re spans [-2.02, +1.06] (3.08), Im spans [-1.32, +1.32] (2.64)
    return Math.max(1.74, 1.56 / aspect);
  }
  if (family === "burning_ship") {
    // Upright ship: Re spans [-1.85, +0.95] (2.80), Im spans [-1.75, +0.75] (2.50)
    return Math.max(1.48, 1.62 / aspect);
  }
  if (family === "julia") {
    return Math.max(1.36, 1.68 / aspect);
  }
  if (family === "tricorn") {
    // Tricorn tips span Re in [-2.0, +1.0] (half-width 1.50), Im in [-1.732, +1.732]
    return Math.max(2.18, 1.82 / aspect);
  }
  if (family === "multibrot") {
    // Cubic multibrot spans Re in [-0.72, +0.72], Im in [-1.323, +1.323]; clear top readout & bottom dock
    return Math.max(1.72, 1.48 / aspect);
  }
  if (family === "newton") {
    return Math.max(1.52, 1.64 / aspect);
  }
  // Mandelbrot: Re in [-2.01, +0.51] (width 2.52, mid -0.75), Im in [-1.14, +1.14] (height 2.28)
  return Math.max(1.425, 1.50 / aspect);
}

/** Decompose pixelScale = (2 * baseHalfH / height) * 10^(-log10Zoom) into exact (mantissa, binaryExp)
 *  so deep zooms past 1e-150..1e-1000 never underflow IEEE-754 double. */
export function computePixelScaleExp(
  family: FractalFamilyId,
  cssW: number,
  cssH: number,
  backingH: number,
  log10Zoom: number,
  fraction?: (f:number)=>number,
): { mant: number; exp: number } {
  const baseHalfH = computeBaseHalfHeight(family, cssW, cssH);
  const basePx = (2.0 * baseHalfH) / Math.max(1, backingH);
  const log2Val = Math.log2(basePx) - log10Zoom * Math.LOG2E * Math.LN10;
  const exp = Math.floor(log2Val);
  const mant = fraction ? fraction(log2Val-exp) : Math.pow(2, log2Val - exp);
  return { mant, exp };
}

// =========================================================================
// Misiurewicz spiral coordinates. S7 is the root z9(c) = z7(c) refined to 244 places.
// =========================================================================

// Seahorse double-spiral M_{24, 1}. The 24th critical iterate is a repelling fixed point.
const M24_RE =
  "-0.77568376800905379746948350393474104572824650461580039479495200140066601722281958989488315936878225502825229668905097250894299179080463737937506494827746685139773763998859783006009639912986589473947569709540636450322124667242485670498553839973297998";
const M24_IM =
  "0.13646736829469012473327440961784876519777211159246769640780019540083566597481550087544861124417865662570682305975983600990246939255110814982775378114528664999381429666664101583986544393243424092770082732322464837208685040898301427236203238260319438";

// Scepter galaxy vortex M_{7, 2} (|mult| = 1.7620, arg = +126.2 deg, self-similar to infinity!)
const S7_RE =
  "-1.2603629819786142992922805931492937686671725938912268388364106587403779125702338749071865475513603719093381051405969732581009383186113175110862425349265274389124075916736912345395226077214334618975478201411483202402134528262003323445322776357596";
const S7_IM =
  "0.3553264757232394845225749193452434694745135820979494532026197399066210241361529388023197015063259877636710141792032820586739562392714961720798393799817653288140247567947523870751570380113094570482753654804790202887490026032562811705948779502987";

// Scepter deep spiral M_{5, 2} (|mult| = 1.9056, arg = +122.4 deg)
const S5_RE =
  "-1.25558197675386163110606792710471828571672603762440640916511400031451737954549290129325943171344169151977459493796436547962461187244069706869642490909910116871257498582992175193697161099177897572992891024181611474189644480323963687520855544401422879";
const S5_IM =
  "0.40203885926581352646311287149011366360570340202772974151364759635279673459028670660847986186586889654066499499533445875518139019142262750906778178855963123208255963419703118865328009952310061674160200322715649677985436005427819006140234611104125775";

// Burning Ship deep Armada Misiurewicz (8, 3)
const BS_DEEP_RE =
  "-1.7543041098059973773422594024626136042583760589052727464622478178493211169894260950573998982811641";
const BS_DEEP_IM =
  "-0.0258636192217058259001742042771205392612303004123052733500389803505832377069159836471134209189162";

export const CURATED_LANDMARKS: Readonly<Record<FractalFamilyId, readonly LandmarkSpec[]>> = {
  mandelbrot: [
    {
      id: "mandelbrot_full",
      family: "mandelbrot",
      label: "Full Cardioid",
      centerRe: "-0.75",
      centerIm: "0.0",
      log10Zoom: 0.0,
      maxIter: 512,
      exposure: 1.0,
    },
    {
      id: "mandelbrot_seahorse",
      family: "mandelbrot",
      label: "Seahorse Valley",
      centerRe: "-0.743643887037158704752191506114774",
      centerIm: "0.131825904205311970493132056385139",
      log10Zoom: 5.2,
      maxIter: 1024,
      exposure: 1.05,
    },
    {
      id: "mandelbrot_spiral_1e18",
      family: "mandelbrot",
      label: "Seahorse Double Spiral 1e18",
      centerRe: M24_RE,
      centerIm: M24_IM,
      log10Zoom: 18.4,
      maxIter: 2048,
      exposure: 1.1,
    },
    {
      id: "mandelbrot_deep_1e35",
      family: "mandelbrot",
      label: "Deep Scepter Vortex 1e35",
      centerRe: S7_RE,
      centerIm: S7_IM,
      log10Zoom: 35.5,
      maxIter: 1280,
      exposure: 1.12,
    },
    {
      id: "mandelbrot_deep_1e62",
      family: "mandelbrot",
      label: "Deep Perturbation Spiral 1e62",
      centerRe: S5_RE,
      centerIm: S5_IM,
      log10Zoom: 62.0,
      maxIter: 1536,
      exposure: 1.12,
    },
    {
      id: "mandelbrot_deep_1e120",
      family: "mandelbrot",
      label: "Ultra-Deep Filament Vortex 1e120",
      centerRe: S7_RE,
      centerIm: S7_IM,
      log10Zoom: 120.0,
      maxIter: 2048,
      exposure: 1.12,
    },
  ],
  nebulabrot: [
    {
      id: "nebulabrot_portrait",
      family: "nebulabrot",
      label: "Spectral Nebulabrot Portrait",
      centerRe: "-0.48",
      centerIm: "0.0",
      log10Zoom: 0.0,
      maxIter: 14000,
      exposure: 1.0,
    },
    {
      id: "nebulabrot_crown",
      family: "nebulabrot",
      label: "Nebulabrot Crown Detail",
      centerRe: "-1.12",
      centerIm: "0.0",
      log10Zoom: 0.36,
      maxIter: 14000,
      exposure: 1.05,
    },
  ],
  buddhabrot: [
    {
      id: "buddhabrot_silver",
      family: "buddhabrot",
      label: "Silver-Ink Buddhabrot Portrait",
      centerRe: "-0.48",
      centerIm: "0.0",
      log10Zoom: 0.0,
      maxIter: 14000,
      exposure: 1.0,
    },
    {
      id: "buddhabrot_core",
      family: "buddhabrot",
      label: "Buddhabrot Lotus Core",
      centerRe: "-0.22",
      centerIm: "0.0",
      log10Zoom: 0.34,
      maxIter: 14000,
      exposure: 1.05,
    },
  ],
  burning_ship: [
    {
      id: "burning_ship_armada",
      family: "burning_ship",
      label: "Armada Galleon",
      centerRe: "-1.758",
      centerIm: "-0.032",
      log10Zoom: 1.32,
      maxIter: 2560,
      exposure: 1.0,
    },
    {
      id: "burning_ship_full",
      family: "burning_ship",
      label: "Full Burning Ship",
      centerRe: "-0.45",
      centerIm: "-0.48",
      log10Zoom: 0.0,
      maxIter: 512,
      exposure: 1.05,
    },
    {
      id: "burning_ship_deep_1e32",
      family: "burning_ship",
      label: "Deep Armada Rigging 1e32",
      centerRe: BS_DEEP_RE,
      centerIm: BS_DEEP_IM,
      log10Zoom: 32.0,
      maxIter: 1280,
      exposure: 1.12,
    },
  ],
  julia: [
    {
      id: "julia_dendrite",
      family: "julia",
      label: "Live Harmonic Spiral",
      centerRe: "0.0",
      centerIm: "0.0",
      log10Zoom: 0.0,
      maxIter: 512,
      juliaRe: -0.74543,
      juliaIm: 0.11301,
      exposure: 1.08,
    },
    {
      id: "julia_san_marco",
      family: "julia",
      label: "Golden Seahorse Julia",
      centerRe: "0.0",
      centerIm: "0.0",
      log10Zoom: 0.0,
      maxIter: 512,
      juliaRe: -0.8,
      juliaIm: 0.156,
      exposure: 1.08,
    },
    {
      id: "julia_rabbit",
      family: "julia",
      label: "Douady Rabbit",
      centerRe: "0.0",
      centerIm: "0.0",
      log10Zoom: 0.0,
      maxIter: 512,
      juliaRe: -0.122561,
      juliaIm: 0.744862,
      exposure: 1.05,
    },
  ],
  tricorn: [
    {
      id: "tricorn_full",
      family: "tricorn",
      label: "Full Tricorn",
      centerRe: "-0.48",
      centerIm: "0.0",
      log10Zoom: 0.0,
      maxIter: 512,
      exposure: 1.05,
    },
    {
      id: "tricorn_horn",
      family: "tricorn",
      label: "Tricorn Horn Cusp",
      centerRe: "-0.882",
      centerIm: "0.618",
      log10Zoom: 1.4,
      maxIter: 768,
      exposure: 1.1,
    },
  ],
  multibrot: [
    {
      id: "multibrot_cubic",
      family: "multibrot",
      label: "Cubic Multibrot (z^3 + c)",
      centerRe: "0.0",
      centerIm: "0.0",
      log10Zoom: 0.0,
      maxIter: 512,
      power: 3,
      exposure: 1.05,
    },
    {
      id: "multibrot_quartic",
      family: "multibrot",
      label: "Quartic Multibrot (z^4 + c)",
      centerRe: "0.0",
      centerIm: "0.0",
      log10Zoom: 0.0,
      maxIter: 512,
      power: 4,
      exposure: 1.05,
    },
  ],
  newton: [
    {
      id: "newton_cubic",
      family: "newton",
      label: "Cubic Newton on P^1",
      centerRe: "0.0",
      centerIm: "0.0",
      log10Zoom: 0.0,
      maxIter: 128,
      power: 3,
      exposure: 1.05,
    },
    {
      id: "newton_nova",
      family: "newton",
      label: "Nova Rational Basins",
      centerRe: "-0.25",
      centerIm: "0.0",
      log10Zoom: 0.0,
      maxIter: 128,
      power: 3,
      exposure: 1.1,
    },
    {
      id: "newton_quintic",
      family: "newton",
      label: "Quintic Newton on P^1",
      centerRe: "0.0",
      centerIm: "0.0",
      log10Zoom: 0.0,
      maxIter: 128,
      power: 5,
      exposure: 1.05,
    },
  ],
};

// =========================================================================
// Exact Q32.736 Fixed-Point <-> Decimal String & BigInt Conversions
// 24 uint32 limbs: limb[0] = integer part, limb[1..23] = 736 fractional bits (~221 digits)
// =========================================================================

export const BIG_LIMBS = 24;
export const BIG_WORDS = 25; // [0]=sign (0/1), [1..24]=limbs
export const FRAC_BITS = (BIG_LIMBS - 1) * 32; // 736
const ONE_Q736 = 1n << BigInt(FRAC_BITS);
const MASK32 = 0xffffffffn;

const F64_CONV = new ArrayBuffer(8);
const F64_VIEW = new Float64Array(F64_CONV);
const U64_VIEW = new BigUint64Array(F64_CONV);

/** Parse a signed decimal string (arbitrary length, optional scientific exponent) to exact signed Q32.736 BigInt. */
export function decimalStringToQ736(raw: string): bigint {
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

  let q: bigint;
  if (netExp10 >= 0) {
    q = digits * (10n ** BigInt(netExp10)) * ONE_Q736;
  } else {
    const den = 10n ** BigInt(-netExp10);
    // Round half-up for canonical bit-exact representation
    q = (digits * ONE_Q736 + (den >> 1n)) / den;
  }
  return neg && q !== 0n ? -q : q;
}

/** Convert signed Q32.736 BigInt to exact decimal string with `fracDigits` fractional digits (trimmed cleanly). */
export function q736ToDecimalString(q: bigint, fracDigits = 160): string {
  const neg = q < 0n;
  const mag = neg ? -q : q;
  const intPart = mag >> BigInt(FRAC_BITS);
  const fracMag = mag & (ONE_Q736 - 1n);
  const d = Math.max(6, Math.min(224, fracDigits));
  const scaled = (fracMag * (10n ** BigInt(d)) + (ONE_Q736 >> 1n)) >> BigInt(FRAC_BITS);
  const pow10 = 10n ** BigInt(d);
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

/** Write signed Q32.736 BigInt into a 25-word Uint32Array ([0]=sign, [1..24]=big-endian 32-bit limbs). */
export function q736ToWords(q: bigint, out: Uint32Array, offset = 0): void {
  const neg = q < 0n;
  let mag = neg ? -q : q;
  out[offset] = neg && mag !== 0n ? 1 : 0;
  for (let i = BIG_LIMBS - 1; i >= 0; i--) {
    out[offset + 1 + i] = Number(mag & MASK32) >>> 0;
    mag >>= 32n;
  }
}

/** Read 25-word Uint32Array back to signed Q32.736 BigInt. */
export function wordsToQ736(words: Uint32Array, offset = 0): bigint {
  const neg = words[offset] !== 0;
  let mag = 0n;
  for (let i = 0; i < BIG_LIMBS; i++) {
    mag = (mag << 32n) | BigInt(words[offset + 1 + i] >>> 0);
  }
  return neg && mag !== 0n ? -mag : mag;
}

/** Convert Q32.736 BigInt to IEEE-754 double (full 53-bit precision). */
export function q736ToDouble(q: bigint): number {
  const neg = q < 0n;
  const mag = neg ? -q : q;
  const intPart = Number(mag >> BigInt(FRAC_BITS));
  const topFrac = Number((mag >> BigInt(FRAC_BITS - 53)) & ((1n << 53n) - 1n));
  const v = intPart + topFrac * Math.pow(2, -53);
  return neg ? -v : v;
}

/** Convert exact `val * 2^extraExp` (where `val` is an IEEE-754 double) into signed Q32.736 BigInt. */
export function doubleExpToQ736(val: number, extraExp: number): bigint {
  if (!Number.isFinite(val) || val === 0) return 0n;
  F64_VIEW[0] = val;
  const bits = U64_VIEW[0];
  const neg = (bits >> 63n) !== 0n;
  const rawExp = Number((bits >> 52n) & 0x7ffn);
  const frac = bits & 0xfffffffffffffn;
  const mant = rawExp === 0 ? frac : (1n << 52n) | frac;
  const binExp = (rawExp === 0 ? -1074 : rawExp - 1075) + extraExp;
  const shift = FRAC_BITS + binExp;
  let q: bigint;
  if (shift >= 0) {
    q = mant << BigInt(shift);
  } else {
    const rshift = BigInt(-shift);
    if (rshift > 60n) {
      q = 0n;
    } else {
      const half = 1n << (rshift - 1n);
      q = (mant + half) >> rshift;
    }
  }
  return neg && q !== 0n ? -q : q;
}
