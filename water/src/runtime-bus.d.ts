declare module "*shared/runtime-bus.mjs" {
  export const N3A: {
    readonly SLEEP: 0;
    readonly PHASE_TRACK: 1;
    readonly DELTA_COMMIT: 2;
    readonly DISCONTINUITY: 3;
  };

  export interface LiquidLightStats {
    readonly width: number;
    readonly height: number;
    readonly deviceWidth: number;
    readonly deviceHeight: number;
    readonly frameEpoch: number;
    readonly worldTick: number;
    readonly n3a: readonly [number, number, number, number];
    readonly sleepRatio: number;
    readonly woken: number;
    readonly maxSteps: number;
    readonly querySteps: number;
    readonly queryCount: number;
    readonly depositUpdates: number;
    readonly sealOk: boolean;
    readonly chain: string;
  }

  export interface SoftshellBridgeStats {
    readonly commitsObserved: number;
    readonly sleepingCommitsSkipped: number;
    readonly apertureWakes: number;
    readonly phaseTrackWakes: number;
    readonly rectsInvalidated: number;
    readonly displayOpportunitiesRequested: number;
    readonly presentsCompleted: number;
    readonly rewindsSynced: number;
    readonly offCallbackWrites: number;
  }

  export interface SoftshellStats {
    readonly mountedNodes: number;
    readonly residentNodeBytes: number;
    readonly residentCellBytes: number;
    readonly arenaBytes: number;
    readonly epoch: number;
    readonly n2Depth: number;
    readonly n5SlotsInUse: number;
    readonly n3a: readonly [number, number, number, number];
    readonly sleepRatio: number;
    readonly quiescentCommits: number;
    readonly quiescentSkips: number;
    readonly activeUiCommits: number;
    readonly sealBytes: number;
    readonly sealOk: boolean;
    readonly chain: string;
    readonly bridge: SoftshellBridgeStats;
  }

  export interface WaterParticleProjection {
    readonly x: number;
    readonly y: number;
    readonly depth: number;
  }

  export interface WaterParticleFeed {
    update(input: {
      readonly px: Float32Array;
      readonly py: Float32Array;
      readonly pz: Float32Array;
      readonly n3a?: Uint8Array | null;
    }): number;
    clear(): void;
  }

  export interface ShellWorldPayload {
    readonly readout?: string;
    readonly guide?: string;
    readonly dock?: string;
    readonly drawer?: boolean;
  }

  export interface ShellWorldBinding {
    sync(stateKey: string, payload?: ShellWorldPayload, wakeMode?: number): boolean;
    setAperture(rect: { x: number; y: number; width: number; height: number }): void;
    anchor(): number;
    rewind(steps?: number): number;
    beginBranch(): number;
    previewBranch(branchId: number, fn: () => void): unknown;
    commitBranch(branchId: number): number;
    rollbackBranch(branchId: number): number;
    stats(): SoftshellStats;
    dispose(): void;
  }

  export interface AquariusRuntimeBus {
    readonly liquidlight: {
      ensureLattice(deviceWidth: number, deviceHeight: number): void;
      createWaterFeed(opts: {
        count?: number;
        material?: number;
        footprint?: number;
        project: (x: number, y: number, z: number) => WaterParticleProjection | null;
      }): WaterParticleFeed;
      invalidateDeviceRect(rect: { x: number; y: number; width: number; height: number }): void;
      stepFrame(dtTicks?: number): unknown;
      anchor(): number;
      rewind(steps?: number): number;
      stats(): LiquidLightStats;
    };
    readonly shell: {
      bindWorld(opts?: {
        program?: string;
        aperture?: { x: number; y: number; width: number; height: number } | null;
        onRewind?: ((steps: number) => void) | null;
      }): ShellWorldBinding;
      beginBranch(): number;
      commitBranch(branchId: number): number;
      rollbackBranch(branchId: number): number;
      rewind(steps?: number): number;
      stats(): SoftshellStats;
    };
  }

  export function acquireAquariusRuntimeBus(
    stage?: unknown,
    wasmBase?: string,
  ): Promise<AquariusRuntimeBus | null>;
}
