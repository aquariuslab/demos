declare module "*/shared/runtime-bus.mjs" {
  export interface BrotLiquidLightWorld {
    submit(
      plate: Uint32Array,
      width: number,
      height: number,
      boxes?: ReadonlyArray<readonly [number, number, number, number]> | null,
    ): void;
  }

  export interface LiquidLightBus {
    ensureLattice(width: number, height: number): void;
    createBrotWorld(options?: Record<string, unknown>): BrotLiquidLightWorld;
    invalidateDeviceRect(x0: number, y0: number, x1: number, y1: number): void;
    stepFrame(ticks?: number): void;
    stats(): Record<string, unknown>;
  }

  export interface SoftshellWorldBinding {
    sync(
      stateKey: string,
      payload?: {
        readout?: string;
        guide?: string;
        dock?: string;
        drawer?: boolean;
      },
    ): boolean;
    beginBranch(): number;
    commitBranch(branchId: number): unknown;
    rollbackBranch(branchId: number): unknown;
    rewind(steps?: number): unknown;
    stats(): Record<string, unknown>;
    dispose(): void;
  }

  export interface SoftshellBus {
    bindWorld(options: {
      program: string;
      onRewind?: () => void;
    }): SoftshellWorldBinding;
  }

  export interface AquariusRuntimeBus {
    readonly liquidlight: LiquidLightBus;
    readonly shell: SoftshellBus;
  }

  export function acquireAquariusRuntimeBus(
    stage: unknown,
    spaceBase?: string,
  ): Promise<AquariusRuntimeBus | null>;
}
