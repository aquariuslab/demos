declare module "*/shared/runtime-bus.mjs" {
  export interface BeachLiquidLightFeed {
    update(skin: Float32Array): void;
    clear(): void;
  }

  export interface LiquidLightBus {
    ensureLattice(width: number, height: number): void;
    createBeachFeed(options: {
      project: (
        dx: number,
        dz: number,
        depth: number,
      ) => { x: number; y: number; depth: number } | null;
      step?: number;
    }): BeachLiquidLightFeed;
    stepFrame(ticks?: number): void;
    stats(): Record<string, number>;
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
    ): void;
    stats(): Record<string, number>;
    dispose(): void;
  }

  export interface SoftshellBus {
    bindWorld(options: { program: string }): SoftshellWorldBinding;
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
