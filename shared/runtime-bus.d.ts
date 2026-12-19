export const N3A: {
  readonly SLEEP: 0;
  readonly PHASE_TRACK: 1;
  readonly DELTA_COMMIT: 2;
  readonly DISCONTINUITY: 3;
};

export function packRadiance(r: number, g: number, b: number): number;

export interface AquariusWorldFeed {
  feed: unknown;
  update(input: any): number;
  clear(): void;
}

export interface AquariusLiquidLightBus {
  core: any;
  readonly scaleX: number;
  readonly scaleY: number;
  ensureLattice(deviceWidth: number, deviceHeight: number): any;
  createWaterFeed(opts: {
    project: (x: number, y: number, z: number) => { x: number; y: number; depth: number } | null;
    material?: number;
    footprint?: number;
    count?: number;
    journal?: boolean;
  }): AquariusWorldFeed;
  createBeachFeed(opts: {
    project: (x: number, z: number, depth: number) => { x: number; y: number; depth: number } | null;
    material?: number;
    latX0?: number;
    latZ0?: number;
    levels?: number;
    maxDepth?: number;
    step?: number;
    journal?: boolean;
  }): AquariusWorldFeed;
  createFluidFeed(opts: {
    project: (x: number, y: number, z: number) => any;
    depthOf?: ((x: number, y: number, z: number) => number) | null;
    material?: number;
    footprint?: number;
    capacity?: number;
    journal?: boolean;
  }): AquariusWorldFeed;
  createBrotWorld(opts?: any): any;
  invalidateDeviceRect(x0: number, y0: number, x1: number, y1: number): void;
  stepFrame(ticks?: number): {
    active: number;
    woken: number;
    n3a: number[];
    maxSteps: number;
    sleepRatio: number;
  };
  anchor(): number;
  rewind(): number;
  stats(): Record<string, any>;
}

export interface AquariusWorldBinding {
  port: any;
  sync(
    stateKey: string,
    payload?: { readout?: string; guide?: string; dock?: string; drawer?: boolean },
    wakeMode?: number,
  ): boolean;
  setAperture(rect: { x: number; y: number; w: number; h: number; zLayer?: number }): void;
  anchor(): number;
  rewind(steps?: number): number;
  beginBranch(): number;
  previewBranch(branchId: number, fn: () => void): any;
  commitBranch(branchId: number): number;
  rollbackBranch(branchId: number): number;
  stats(): Record<string, any>;
  dispose(): void;
}

export interface AquariusSoftshellBus {
  core: any;
  bridge: any;
  reconciler: any;
  bindWorld(config: {
    program: 'water' | 'beach' | 'brot' | 'fluid';
    aperture?: { x: number; y: number; w: number; h: number; zLayer?: number } | null;
    onRewind?: ((steps: number) => void) | null;
  }): AquariusWorldBinding;
  beginBranch(): number;
  previewBranch(branchId: number, fn: () => void): any;
  commitBranch(branchId: number): number;
  rollbackBranch(branchId: number): number;
  rewind(steps?: number): number;
  stats(): Record<string, any>;
}

export interface AquariusRuntimeBus {
  liquidlight: AquariusLiquidLightBus;
  shell: AquariusSoftshellBus;
}

export function createAquariusRuntimeBus(options: {
  liquidlightWasm: Uint8Array | ArrayBuffer | WebAssembly.Module | string | URL;
  softshellWasm: Uint8Array | ArrayBuffer | WebAssembly.Module | string | URL;
  display?: any;
  siteMemory?: WebAssembly.Memory | null;
  mirrorOffset?: number;
  latticeShift?: number;
}): Promise<AquariusRuntimeBus>;

export function acquireAquariusRuntimeBus(
  stage?: any,
  wasmBase?: string,
): Promise<AquariusRuntimeBus | null>;
