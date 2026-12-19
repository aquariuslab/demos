// src/engine/presets.ts
// Locked atmosphere/lighting and camera vantage presets for aquarius beach,
// matching the reference coastal thermodynamics, optics, and contact-lattice framing.

export type LightingPreset = "noon" | "evening" | "low_sun" | "overcast";
export type CameraPreset = "shoreline" | "waterline" | "high_coast" | "looking_down";

export interface LightingSpec {
  readonly preset: LightingPreset;
  readonly sunElev: number;
  readonly sunAzim: number;
  readonly windMps: number;
  readonly tideM: number;
}

export interface CameraSpec {
  readonly preset: CameraPreset;
  readonly camYaw: number;
  readonly camPitch: number;
  readonly camY: number;
}

export interface BeachFootprint {
  readonly x: number;
  readonly z: number;
  readonly radius: number;
  readonly depth: number;
  readonly bornStep?: number;
  /** Original event index of a carried mound. */
  readonly source?: number;
}

export interface BeachRipple {
  readonly x: number;
  readonly z: number;
  readonly t0: number;
  readonly amp: number;
}

export interface BeachWorldState {
  timeS: number;
  sunElev: number;
  sunAzim: number;
  tideM: number;
  windMps: number;
  camYaw: number;
  camPitch: number;
  camY: number;
  frameId: number;
  footprints: BeachFootprint[];
  ripples: BeachRipple[];
}

export const ADDRESSABLE_PARTICLES = 1_000_000_000_000_000_000n;
export const LATTICE_HZ = 120;
export const REWIND_CAPACITY_SEC = 5.0;
export const DEFAULT_ARRIVAL_STEP = 630; // exact t = 5.25 s (630 / 120)
export const DEFAULT_BEACH_SEED = 7n;

export const MAX_FOOTPRINTS = 128;
export const MAX_RIPPLES = 64;

export const LIGHTING_ORDER: readonly LightingPreset[] = [
  "noon",
  "evening",
  "low_sun",
  "overcast",
];

export const LIGHTING_PRESETS: Record<LightingPreset, LightingSpec> = {
  noon: {
    preset: "noon",
    sunElev: 1.05,
    sunAzim: 0.42,
    windMps: 4.8,
    tideM: 0.12,
  },
  evening: {
    preset: "evening",
    sunElev: 0.34,
    sunAzim: 0.42,
    windMps: 6.5,
    tideM: 0.12,
  },
  low_sun: {
    preset: "low_sun",
    sunElev: 0.128,
    sunAzim: 1.055,
    windMps: 4.8,
    tideM: 0.12,
  },
  overcast: {
    preset: "overcast",
    sunElev: 0.34,
    sunAzim: 0.42,
    windMps: 10.5,
    tideM: 0.12,
  },
};

export const CAMERA_ORDER: readonly CameraPreset[] = [
  "shoreline",
  "waterline",
  "high_coast",
  "looking_down",
];

export const CAMERA_PRESETS: Record<CameraPreset, CameraSpec> = {
  shoreline: {
    preset: "shoreline",
    camYaw: 0.36,
    camPitch: -0.145,
    camY: 1.68,
  },
  waterline: {
    preset: "waterline",
    camYaw: 0.0,
    camPitch: 0.05,
    camY: 1.0,
  },
  high_coast: {
    preset: "high_coast",
    camYaw: 0.0,
    camPitch: -0.25,
    camY: 6.0,
  },
  looking_down: {
    preset: "looking_down",
    camYaw: 0.0,
    camPitch: -0.45,
    camY: 2.35,
  },
};

export function createInitialWorldState(): BeachWorldState {
  const light = LIGHTING_PRESETS.low_sun;
  const cam = CAMERA_PRESETS.shoreline;
  return {
    timeS: DEFAULT_ARRIVAL_STEP / LATTICE_HZ,
    sunElev: light.sunElev,
    sunAzim: light.sunAzim,
    tideM: light.tideM,
    windMps: light.windMps,
    camYaw: cam.camYaw,
    camPitch: cam.camPitch,
    camY: cam.camY,
    frameId: 1,
    footprints: [
      { x: -2.6, z: -3.2, radius: 0.32, depth: 0.14 },
      { x: -1.9, z: -2.5, radius: 0.32, depth: 0.14 },
      { x: -1.2, z: -1.9, radius: 0.34, depth: 0.13 },
    ],
    ripples: [
      { x: 1.5, z: 3.8, t0: 1.8, amp: 0.14 },
      { x: 4.2, z: 7.5, t0: 2.4, amp: 0.11 },
    ],
  };
}
