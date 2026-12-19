import { ShoreSun } from "./sun";
import { readout as formatReadout } from "../reading";
import {
  acquireAquariusRuntimeBus,
  type AquariusRuntimeBus,
  type BeachLiquidLightFeed,
  type SoftshellWorldBinding,
} from "../../../shared/runtime-bus.mjs";
// The D12 coastal worker owns the contact lattice. Gestures pick the current surface.
// The optional cutaway observes the running machine independently of the beach view.

import {
  SoftspaceBeachPool,
  type BeachBackendKind,
  type BeachPickResult,
  type BeachSelfTestResult,
  type ProbedBeachParticle,
} from "./beachPool";
import {
  AquariusComputerCore,
  type ComputerBackendKind,
  type ComputerCameraPreset,
} from "./computerCore";
import {
  ADDRESSABLE_PARTICLES,
  CAMERA_ORDER,
  CAMERA_PRESETS,
  DEFAULT_ARRIVAL_STEP,
  DEFAULT_BEACH_SEED,
  LATTICE_HZ,
  LIGHTING_ORDER,
  LIGHTING_PRESETS,
  MAX_FOOTPRINTS,
  MAX_RIPPLES,
  REWIND_CAPACITY_SEC,
  createInitialWorldState,
  type BeachWorldState,
  type BeachFootprint,
  type CameraPreset,
  type LightingPreset,
} from "./presets";

export type {
  BeachBackendKind,
  BeachPickResult,
  BeachSelfTestResult,
  CameraPreset,
  ComputerBackendKind,
  ComputerCameraPreset,
  LightingPreset,
  ProbedBeachParticle,
};

export type TimeDirection = 1 | -1;

export interface BeachComputerSnapshot {
  readonly addressablePopulation: bigint;
  readonly scaleLabel: "1.00e18";
  readonly particleArrayBytes: 0;

  /** Honest literal byte sum of live interior working softspace slabs (0 B particle array). */
  readonly workingSlabBytes: number;
  readonly workingSlabMb: number;

  /** Live measured cadence (Hz). */
  readonly fps: number;
  /** Mean main-thread work per delivered frame over the same window (ms). */
  readonly workMs: number;

  /** Exact signed lattice clock (seconds, timeS === simStep / 120) & 120 Hz step counter. */
  readonly timeS: number;
  readonly simStep: number;
  readonly timeDirection: TimeDirection;
  readonly scrub: { offset: number; depth: number|null } | null;
  readonly paused: boolean;

  /** Atmosphere & camera presets + live physical world state. */
  readonly lightingPreset: LightingPreset;
  readonly cameraPreset: CameraPreset;
  readonly sunLive: boolean;
  readonly sunMinute: number;
  readonly sunElev: number;
  readonly sunAzim: number;
  readonly tideM: number;
  readonly windMps: number;
  readonly camYaw: number;
  readonly camPitch: number;
  readonly camY: number;

  /** Interactive coastal entities & 5-second rewind ring telemetry. */
  readonly footprintsCount: number;
  readonly ripplesCount: number;
  readonly rewindDepthSec: number;
  readonly rewindCapacitySec: number;

  /** Always-on 12-vessel RingModesSolver + FrameLatticeUpdater telemetry. */
  readonly computerVisible: boolean;
  readonly computerBackend: ComputerBackendKind;
  readonly computerTicks: number;
  readonly droppedTicks: number;
  readonly simUnits: number;
  readonly vesselQ: Float64Array;
  readonly vesselFlux: Float64Array;
  readonly vesselMeterNorm: Float32Array;
  readonly stateMutationSeq: number;

  /** Freestanding softspace_beach.wasm parallel worker pool & determinism telemetry. */
  readonly beachBackend: BeachBackendKind;
  readonly renderStage: 0 | 1 | 2;
  readonly plateWidth: number;
  readonly plateHeight: number;
  readonly framesRendered: number;
  readonly workersReady: number;
  readonly laneCount: number;
  readonly sharedSlabActive: boolean;
  readonly isSettled: boolean;
  readonly plateDigest: string;
  readonly latticeDigest: string;
  readonly latticeInjections: number;
}

export type BeachDockSnapshot = Pick<BeachComputerSnapshot,
  "fps" | "workMs" | "timeS" | "timeDirection" | "scrub" |
  "sunMinute" | "sunLive" | "paused" | "lightingPreset" | "cameraPreset" | "windMps" |
  "computerVisible" | "plateWidth" | "plateHeight">;

export interface BeachComputerMount {
  readonly beachCanvas: HTMLCanvasElement;
  readonly computerCanvas: HTMLCanvasElement;
  readonly onSnapshot?: (snapshot: BeachComputerSnapshot) => void;
  readonly onDock?: (snapshot: BeachDockSnapshot) => void;
}

export interface BeachComputerController {
  start(): void;
  setMachineHeld(held: boolean): void;
  setApertureHeld(held: boolean): void;
  stop(): void;
  dispose(): void;
  setComputerVisible(visible: boolean): Promise<void>;
  toggleComputerVisible(): Promise<boolean>;
  setLightingPreset(preset: LightingPreset): LightingPreset;
  setSunTime(minute:number|null):void;
  stepLightingPreset(): LightingPreset;
  setCameraPreset(preset: CameraPreset): CameraPreset;
  stepCameraPreset(): CameraPreset;
  setCameraView(view: { yaw?: number; pitch?: number; camY?: number }): void;
  resetView(): void;
  triggerWaveImpulse(): void;
  pressFootprint(x: number, z: number, radius?: number, depth?: number): boolean;
  dropSplash(x: number, z: number, amp?: number): boolean;
  pickSurface(nx: number, ny: number): BeachPickResult;
  interactAt(nx: number, ny: number): BeachPickResult;
  beginScrub(): boolean;
  scrubBy(pixels: number): void;
  finishScrub(cancel: boolean): Promise<void>;
  toggleRewind(): TimeDirection;
  setTimeDirection(dir: TimeDirection): TimeDirection;
  rewindSeconds(deltaSec?: number): boolean;
  seekTime(timeS: number): Promise<void>;
  setSeed(seed: bigint): void;
  togglePause(): boolean;
  setPaused(paused: boolean): boolean;
  setComputerCameraPreset(preset: ComputerCameraPreset): void;
  probeParticle(id: bigint): ProbedBeachParticle | null;
  runLatticeSelfTest(parity?: boolean): Promise<BeachSelfTestResult>;
  setWorkerCountOverride(count: number | null): Promise<number>;
  resize(): void;
  getDockSnapshot(): BeachDockSnapshot;
  getSnapshot(): BeachComputerSnapshot;
  waitForReady(timeoutMs?: number): Promise<boolean>;
  waitForSettledStage2(timeoutMs?: number): Promise<boolean>;
  syncShellUi?(state: {
    readout: string;
    guide: string;
    dock: string;
    sunMinute: number;
    computerVisible: boolean;
  }): void;
}

function clamp(v: number, lo: number, hi: number): number {
  return Math.min(hi, Math.max(lo, v));
}

export class BeachComputerApp implements BeachComputerController {
  private readonly beachCanvas: HTMLCanvasElement;
  private readonly beachCtx: import("./nativePlate").NativePlate;
  private readonly computerCanvas: HTMLCanvasElement;
  private readonly stageEl: HTMLElement | null;
  private readonly onSnapshot?: (snapshot: BeachComputerSnapshot) => void;
  private readonly onDock?: (snapshot: BeachDockSnapshot) => void;

  private readonly pool: SoftspaceBeachPool;
  private readonly computer: AquariusComputerCore;

  private readonly world: BeachWorldState = createInitialWorldState();
  private seed: bigint = (() => {
    const field=globalThis.window?.__aquariusStage?.material;
    return field ? BigInt(field[2048]) | (BigInt(field[2049])<<32n) : DEFAULT_BEACH_SEED;
  })();
  private readonly sky=new ShoreSun();
  private lightingPresetVal: LightingPreset = "low_sun";
  private cameraPresetVal: CameraPreset = "shoreline";

  // Exact signed integer 120 Hz lattice clock (timeS === targetStep / 120, unbounded t in (-inf, +inf))
  private targetStep = DEFAULT_ARRIVAL_STEP;
  private liveAnchorMs = 0;
  private liveAnchorStep = DEFAULT_ARRIVAL_STEP;
  private arrivalAnchored = false;
  private liveSyncTimer: number | null = null;
  private timeDirection: TimeDirection = 1;
  private paused = false;
  private bootedSim = false;
  private impulseCounter = 0;

  // Viewport geometry
  private cssW = 1440;
  private cssH = 900;
  private dpr = 1;
  private backingW = 1440;
  private backingH = 900;

  // the first contact owns the material under it. adding a second hand
  // always turns the camera and cancels a pending tap or pour.
  private readonly hands = new Map<number, { x: number; y: number }>();
  private get pointerDown(): boolean { return this.hands.size > 0; }
  private orbiting = false;
  private stroke: {
    x: number; y: number;
    hit: BeachPickResult; last: BeachPickResult;
    dragged: boolean; pending: boolean; nextDrop: number; layers: number;
    carried: BeachFootprint[];
  } | null = null;
  private lastSite: BeachPickResult | null = null;
  private scrub: { from:number; wasPaused:boolean; site:BeachPickResult|null }|null=null;
  private scrubRevision=0;

  beginScrub(): boolean {
    if(this.scrub || this.pointerDown || !this.running || this.machineHeld ||
        !this.pool.latticeReady || document.hidden) return false;
    this.scrubRevision++;
    this.scrub={from:this.pool.simStep,wasPaused:this.paused,site:this.lastSite};
    this.setPaused(true);
    return true;
  }

  scrubBy(pixels: number): void {
    if(!this.scrub || !Number.isFinite(pixels))return;
    const at=this.scrub.from+Math.round(pixels*2);
    if(at!==this.targetStep)void this.seekTime(at/LATTICE_HZ);
  }

  async finishScrub(cancel:boolean):Promise<void>{
    const scr=this.scrub;
    if(!scr) return;
    this.scrub=null;
    const revision=++this.scrubRevision;
    // Wait until the last requested lattice has actually arrived. Otherwise
    // lifting on a fast stroke can resume at the penultimate sample.
    const at=cancel ? scr.from : this.targetStep;
    await this.seekTime(at/LATTICE_HZ);
    if(revision!==this.scrubRevision || this.disposed || !this.running || this.machineHeld)return;
    this.setPaused(scr.wasPaused);
  }

  // Fixed 60 Hz computer loop + smooth 120 Hz lattice stepping cadence
  private rafId = 0;
  private readonly stage = globalThis.window?.__aquariusStage;
  private readonly display = this.stage?.display;
  private runtimeBus: AquariusRuntimeBus | null = null;
  private beachFeed: BeachLiquidLightFeed | null = null;
  private shellWorld: SoftshellWorldBinding | null = null;
  private lastFedLatGen = -1;
  private pendingShellState: {
    readout: string;
    guide: string;
    dock: string;
    sunMinute: number;
    computerVisible: boolean;
  } | null = null;
  private cancelFrame():void {
    if(this.display)this.display.cancel(this.rafId);
    else cancelAnimationFrame(this.rafId);
    this.rafId=0;
  }
  private running = false;
  private disposed = false;
  private lastFrameMs = 0;
  private lastRendered = 0;
  private machineHeld = false;
  private apertureHeld = false;
  private droppedTicksVal = 0;
  private measuredFps = 0;
  private measuredWorkMs = 0;
  private workSum = 0;
  private workFrames = 0;
  private resizeObserver: ResizeObserver | null = null;

  constructor(mount: BeachComputerMount) {
    this.beachCanvas = mount.beachCanvas;
    this.computerCanvas = mount.computerCanvas;
    this.onSnapshot = mount.onSnapshot;
    this.onDock = mount.onDock;
    this.stageEl =
      this.beachCanvas.closest<HTMLElement>("#stage") ??
      (typeof document !== "undefined" ? document.getElementById("stage") : null);

    this.computer = new AquariusComputerCore(this.computerCanvas);
    this.pool = new SoftspaceBeachPool(
      () => this.handleLatticeUpdate(),
      () => this.handleFrameCompleted(),
    );

    this.sky.read(this.world,Date.now(),false);
    this.pool.bindContacts(this.world);
    this.beachCtx = this.pool.optics.attach(this.beachCanvas);
    this.beachCtx.onWarm = () => {
      if (this.running && !this.disposed && !this.paused && !this.machineHeld && this.pool.latticeReady && !this.scrub) {
        if (!this.arrivalAnchored) {
          this.arrivalAnchored = true;
          this.targetStep = this.pool.simStep;
          this.world.timeS = this.targetStep / LATTICE_HZ;
        }
        this.liveAnchorMs = performance.now();
        this.liveAnchorStep = this.targetStep;
        this.clearLiveSyncTimer();
        this.scheduleLiveLatticePump();
      }
    };
    this.pool.onMachine = (ex,mod,bytes) => this.computer.bindMachine(ex,mod,bytes);
    this.pool.onCommit = state => this.computer.observe(state);
    this.syncStageLayoutAttr(false);
    this.resize();
    this.bindBeachPointerEvents();

    if (typeof ResizeObserver !== "undefined") {
      this.resizeObserver = new ResizeObserver(() => this.resize());
      this.resizeObserver.observe(this.beachCanvas);
      this.resizeObserver.observe(this.computerCanvas);
    }
    window.addEventListener("resize", this.handleWindowResize, { passive: true });
    window.visualViewport?.addEventListener("resize", this.handleWindowResize, { passive: true });
    if (typeof window !== "undefined") {
      void this.initRuntimeBus();
    }
  }

  private async initRuntimeBus(): Promise<void> {
    const bus = await acquireAquariusRuntimeBus(this.stage, "./space");
    if (!bus || this.disposed) return;
    this.runtimeBus = bus;
    bus.liquidlight.ensureLattice(this.backingW, this.backingH);
    this.beachFeed = bus.liquidlight.createBeachFeed({
      project: (dx, dz, depth) => this.projectShoreColumn(dx, dz, depth),
      step: 4,
    });
    this.shellWorld = bus.shell.bindWorld({ program: "beach" });
    this.lastFedLatGen = -1;
    if (this.pendingShellState) {
      this.syncShellUi(this.pendingShellState);
    }
  }

  private camBasisKey = "";
  private camBasis = new Float64Array(10);

  private updateCamBasis(): void {
    const key = `${this.world.camYaw}|${this.world.camPitch}|${this.world.camY}`;
    if (key === this.camBasisKey) return;
    this.camBasisKey = key;
    const roX = -6.0;
    const roY = this.world.camY;
    const roZ = -7.2;
    const d0x = 4.5 - roX;
    const d0y = 0.35 - roY;
    const d0z = 9.0 - roZ;
    const d0Len = Math.hypot(d0x, d0y, d0z) || 1;
    const n0x = d0x / d0Len;
    const n0y = d0y / d0Len;
    const n0z = d0z / d0Len;
    const cy = Math.cos(this.world.camYaw);
    const sy = Math.sin(this.world.camYaw);
    const fw0x = n0x * cy + n0z * sy;
    const fw0y = n0y;
    const fw0z = -n0x * sy + n0z * cy;
    const rtLen = Math.hypot(-fw0z, fw0x) || 1;
    const rtx = -fw0z / rtLen;
    const rtz = fw0x / rtLen;
    const up0x = -rtz * fw0y;
    const up0y = rtz * fw0x - rtx * fw0z;
    const up0z = rtx * fw0y;
    const cp = Math.cos(this.world.camPitch);
    const sp = Math.sin(this.world.camPitch);
    let fwx = fw0x * cp + up0x * sp;
    let fwy = fw0y * cp + up0y * sp;
    let fwz = fw0z * cp + up0z * sp;
    const fwLen = Math.hypot(fwx, fwy, fwz) || 1;
    fwx /= fwLen;
    fwy /= fwLen;
    fwz /= fwLen;
    const b = this.camBasis;
    b[0] = roY;
    b[1] = fwx;
    b[2] = fwy;
    b[3] = fwz;
    b[4] = rtx;
    b[5] = rtz;
    b[6] = -rtz * fwy;
    b[7] = rtz * fwx - rtx * fwz;
    b[8] = rtx * fwy;
  }

  private projectShoreColumn(
    dx: number,
    dz: number,
    depth: number,
  ): { x: number; y: number; depth: number } | null {
    const w = this.backingW;
    const h = this.backingH;
    if (w < 1 || h < 1) return null;
    this.updateCamBasis();
    const b = this.camBasis;
    const wx = this.pool.latticeX0 + dx + 0.05;
    const wz = this.pool.latticeZ0 + dz + 0.05;
    const wy = Math.max(-0.075 * wz, this.world.tideM) + depth * 0.5;
    const vx = wx + 6.0;
    const vy = wy - b[0];
    const vz = wz + 7.2;
    const cz = vx * b[1] + vy * b[2] + vz * b[3];
    if (!(cz > 0.05)) return null;
    const inv = 1 / (0.72 * cz);
    const ndcX = (vx * b[4] + vz * b[5]) * inv;
    const ndcY = (vx * b[6] + vy * b[7] + vz * b[8]) * inv;
    const devX = 0.5 * (ndcX * h + w);
    const devY = 0.5 * (h - ndcY * h);
    if (devX < -32 || devX > w + 32 || devY < -32 || devY > h + 32) return null;
    return { x: devX, y: devY, depth: cz };
  }

  syncShellUi(state: {
    readout: string;
    guide: string;
    dock: string;
    sunMinute: number;
    computerVisible: boolean;
  }): void {
    this.pendingShellState = state;
    if (!this.shellWorld) return;
    const stateKey = `${state.readout}\n${state.guide}\n${state.dock}|${state.sunMinute}|${state.computerVisible}`;
    this.shellWorld.sync(stateKey, {
      readout: state.readout,
      guide: state.guide,
      dock: state.dock,
      drawer: state.computerVisible,
    });
  }

  private readonly handleWindowResize = (): void => {
    this.resize();
  };

  private activeWorldForStep(step: number): BeachWorldState {
    const footprints:BeachFootprint[]=[];
    let moved:Set<number>|undefined;
    const marks=this.world.footprints;
    for(let i=marks.length;i-- && footprints.length<MAX_FOOTPRINTS;){
      const f=marks[i];
      if((f.bornStep??-Infinity)>step || moved?.has(f.source??i))continue;
      if(f.source!==undefined)(moved??=new Set()).add(f.source);
      footprints.push(f);
    }
    footprints.reverse();
    const ripples=this.world.ripples.filter(r=>Math.round(r.t0*LATTICE_HZ)<=step).slice(-MAX_RIPPLES);
    return {...this.world,timeS:step/LATTICE_HZ,footprints,ripples};
  }

  private clearLiveSyncTimer(): void {
    if (this.liveSyncTimer !== null) {
      window.clearTimeout(this.liveSyncTimer);
      this.liveSyncTimer = null;
    }
  }

  private resetLiveAnchor(step = this.targetStep): void {
    this.pool.cancelNext();
    this.liveAnchorMs = performance.now();
    this.liveAnchorStep = step;
    this.clearLiveSyncTimer();
  }

  // Both native and worker observations publish through the same writer.
  // A completion may wake it, but cannot present between refreshes.
  private requestFrame():void {
    if(!this.running || this.disposed || this.rafId)return;
    this.rafId=this.display ? this.display.request(this.beachCanvas,this.frameLoop) : requestAnimationFrame(this.frameLoop);
  }

  private scheduleLiveLatticePump(): void {
    if (!this.running || this.machineHeld || this.disposed || this.paused || !this.pool.latticeReady || this.pool.simBusy) return;
    if (!this.arrivalAnchored && !this.beachCtx.warmReady) return;
    const now = performance.now();
    if (!this.arrivalAnchored) {
      this.arrivalAnchored = true;
      this.resetLiveAnchor(this.pool.simStep);
    }
    const elapsed = ((now - this.liveAnchorMs) * LATTICE_HZ) / 1000;
    const sent = (this.targetStep - this.liveAnchorStep) * this.timeDirection;
    const delta = Math.round(elapsed) - sent;

    // Retain every step after a slow paint. The chunk only divides work.
    if (delta >= 1) {
      this.clearLiveSyncTimer();
      const chunk = Math.min(14, delta);
      this.targetStep += this.timeDirection * chunk;
      this.world.timeS = this.targetStep / LATTICE_HZ;
      this.world.frameId++;
      void this.pool.requestLatticeSync(
        this.activeWorldForStep(this.targetStep),
        this.seed,
        false,
        true,
      );
      return;
    }

    // Prepare one exact successor in the normal spare slot. It must
    // remain invisible to time, optics, picking and edits until due.
    if (delta===0 && this.timeDirection===1 && this.pool.simStep===this.targetStep) {
      const step=this.targetStep+1;
      const world=this.activeWorldForStep(step);
      world.frameId++;
      const remaining=()=>((sent+.5)-((performance.now()-this.liveAnchorMs)*LATTICE_HZ)/1000)*1000/LATTICE_HZ;
      if (this.pool.prepareNext(world,this.seed,remaining,()=>{
        this.targetStep=step;
        this.world.timeS=step/LATTICE_HZ;
        this.world.frameId++;
      })) return;
    }
    if (this.liveSyncTimer === null) {
      // The next rounded tick begins at sent + 1/2. Waiting a full
      // lattice period after the worker returns adds its whole cost to
      // the clock. Wake on the existing absolute boundary and recheck.
      const waitMs = Math.max(0, Math.ceil((sent + .5 - elapsed) * 1000 / LATTICE_HZ));
      this.liveSyncTimer = window.setTimeout(() => {
        this.liveSyncTimer = null;
        this.scheduleLiveLatticePump();
      }, waitMs);
    }
  }

  private handleLatticeUpdate(): void {
    if (this.disposed) return;
    if (!this.bootedSim) {
      this.bootedSim = true;
      // The first view is the same native key that the next live step advances.
      void this.pool.requestLatticeSync(this.activeWorldForStep(this.targetStep), this.seed, false, false);
      return;
    }
    if (!this.paused && this.pool.latticeReady) {
      if (!this.arrivalAnchored && this.beachCtx.warmReady) {
        this.arrivalAnchored = true;
        this.targetStep = this.pool.simStep;
        this.world.timeS = this.targetStep / LATTICE_HZ;
        this.resetLiveAnchor(this.targetStep);
      }
      this.scheduleLiveLatticePump();
      if (!this.pool.optics.available) this.requestFrame();
    } else if (this.paused) {
      this.requestFrame();
    }
  }

  private handleFrameCompleted(): void {
    this.requestFrame();
  }

  private syncStageLayoutAttr(computerOpen: boolean): void {
    if (!this.stageEl) return;
    this.stageEl.dataset.computerOpen = computerOpen ? "true" : "false";
    this.stageEl.classList.toggle("computer-open", computerOpen);
  }

  setApertureHeld(held: boolean): void {
    this.apertureHeld = held;
  }

  setMachineHeld(held: boolean): void {
    if (this.machineHeld === held) return;
    if(held){
      this.resetHands();
      if(this.scrub) this.paused=this.scrub.wasPaused;
      this.scrub=null;
      this.scrubRevision++;

    }
    this.machineHeld = held;
    this.computer.hold(held);
    this.pool.setMachineHeld(held);
    this.clearLiveSyncTimer();
    if (!held) {
      this.resetLiveAnchor(this.targetStep);
      this.scheduleLiveLatticePump();
    }
  }

  start(): void {
    if (this.running || this.disposed) return;
    this.running = true;
    this.lastFrameMs = performance.now();
    this.scheduleLiveLatticePump();
    this.requestFrame();
  }

  stop(): void {
    this.resetHands();
    this.scrub=null;
    this.scrubRevision++;
    this.running = false;
    this.pool.cancelNext();
    this.clearLiveSyncTimer();
    if(this.rafId)this.cancelFrame();
  }

  releaseStage(){return this.pool.releaseStage();}

  dispose(): void {
    if (this.disposed) return;
    this.stop();
    this.disposed = true;
    this.clearLiveSyncTimer();
    this.unbindBeachPointerEvents();
    this.resizeObserver?.disconnect();
    this.resizeObserver = null;
    window.removeEventListener("resize", this.handleWindowResize);
    window.visualViewport?.removeEventListener("resize", this.handleWindowResize);
    this.beachFeed?.clear();
    this.beachFeed = null;
    this.shellWorld?.dispose();
    this.shellWorld = null;
    this.runtimeBus = null;
    this.pool.dispose();
    this.computer.dispose();
  }

  resize(): void {
    this.sizeFor(this.display?.read(this.beachCanvas));
  }
  private fullRect():DOMRect {
    return this.display?.rect?.(this.beachCanvas) ?? this.beachCanvas.getBoundingClientRect();
  }

  // only the output follows the browser window. the contact camera
  // and all pointer distances remain on the original full plane.
  private place(view?:StageView):void {
    if(view && (view.visibleWidth<1 || view.visibleHeight<1))return;
    const p=view && this.display?.project?.(this.beachCanvas,view);
    const w=p?.width??this.backingW,h=p?.height??this.backingH;
    const x=p?.x??0,y=p?.y??0;
    if(w===this.beachCanvas.width && h===this.beachCanvas.height &&
       x===this.beachCtx.originX && y===this.beachCtx.originY)return;
    if(w!==this.beachCanvas.width)this.beachCanvas.width=w;
    if(h!==this.beachCanvas.height)this.beachCanvas.height=h;
    this.beachCtx.originX=x;this.beachCtx.originY=y;
    this.pool.moveWindow();
  }

  private sizeFor(view?:StageView):void {
    const rect = this.fullRect();
    const cssW = Math.max(1, rect.width || window.innerWidth);
    const cssH = Math.max(1, rect.height || window.innerHeight);
    const dpr = view?.dpr ?? (window.devicePixelRatio || 1);
    const backingW = view?.width ?? Math.max(1, Math.round(cssW * dpr));
    const backingH = view?.height ?? Math.max(1, Math.round(cssH * dpr));

    const changed =
      cssW !== this.cssW ||
      cssH !== this.cssH ||
      dpr !== this.dpr ||
      backingW !== this.backingW ||
      backingH !== this.backingH;

    this.cssW = cssW;
    this.cssH = cssH;
    this.dpr = dpr;
    this.backingW = backingW;
    this.backingH = backingH;

    this.place(view);

    if (changed) {
      this.pool.invalidatePlate();
      this.computer.resize();
      if (this.runtimeBus) {
        this.runtimeBus.liquidlight.ensureLattice(this.backingW, this.backingH);
        this.lastFedLatGen = -1;
      }
    }
  }

  async setComputerVisible(visible: boolean): Promise<void> {
    this.syncStageLayoutAttr(visible);
    await this.computer.setVisible(visible);
    this.computer.noteInput();
    this.resize();
    this.requestFrame();
    this.emitSnapshot();
  }

  async toggleComputerVisible(): Promise<boolean> {
    const next = !this.computer.visible;
    if(next)await this.computer.expand();
    await this.setComputerVisible(next);
    return next;
  }

  setSunTime(minute:number|null):void {
    if(this.disposed || this.machineHeld || (minute!==null && !Number.isFinite(minute)))return;
    this.sky.set(this.world,minute,Date.now());
    this.updateSunGlyph();
    this.pool.markInteractiveDirty();
    this.requestFrame();
    this.emitSnapshot();
  }

  private updateSunGlyph():void{
    this.lightingPresetVal=this.world.windMps>9?"overcast":
      this.world.sunElev>.6?"noon":this.world.sunElev>.2?"evening":"low_sun";
  }

  setLightingPreset(preset: LightingPreset): LightingPreset {
    if (this.machineHeld) return this.lightingPresetVal;
    const spec = LIGHTING_PRESETS[preset];
    this.pool.cancelNext();
    this.lightingPresetVal = spec.preset;
    const tideChanged = Math.abs(this.world.tideM - spec.tideM) > 1e-6;
    // Keyboard presets are shortcuts on the same continuous solar arc.
    this.sky.set(this.world,({noon:720,evening:975,low_sun:1035,overcast:900})[preset],Date.now());
    this.world.windMps = spec.windMps;
    this.world.tideM = spec.tideM;
    this.world.frameId++;
    this.pool.invalidatePlate();
    if (tideChanged) {
      void this.pool.requestLatticeSync(this.activeWorldForStep(this.targetStep), this.seed, false, false);
    }
    this.computer.noteInput();
    this.requestFrame();
    this.emitSnapshot();
    return this.lightingPresetVal;
  }

  stepLightingPreset(): LightingPreset {
    const idx = LIGHTING_ORDER.indexOf(this.lightingPresetVal);
    const next = LIGHTING_ORDER[(idx + 1) % LIGHTING_ORDER.length];
    return this.setLightingPreset(next);
  }

  setCameraPreset(preset: CameraPreset): CameraPreset {
    const spec = CAMERA_PRESETS[preset];
    this.cameraPresetVal = spec.preset;
    this.world.camYaw = spec.camYaw;
    this.world.camPitch = spec.camPitch;
    this.world.camY = spec.camY;
    this.world.frameId++;
    this.pool.invalidatePlate();
    this.computer.noteInput();
    this.requestFrame();
    this.emitSnapshot();
    return this.cameraPresetVal;
  }

  stepCameraPreset(): CameraPreset {
    const idx = CAMERA_ORDER.indexOf(this.cameraPresetVal);
    const next = CAMERA_ORDER[(idx + 1) % CAMERA_ORDER.length];
    return this.setCameraPreset(next);
  }

  setCameraView(view: { yaw?: number; pitch?: number; camY?: number }): void {
    if (typeof view.yaw === "number" && Number.isFinite(view.yaw)) {
      this.world.camYaw = view.yaw;
    }
    if (typeof view.pitch === "number" && Number.isFinite(view.pitch)) {
      this.world.camPitch = clamp(view.pitch, -0.82, 0.55);
    }
    if (typeof view.camY === "number" && Number.isFinite(view.camY)) {
      this.world.camY = clamp(view.camY, 0.5, 12.0);
    }
    this.world.frameId++;
    this.pool.invalidatePlate();
    this.requestFrame();
    this.emitSnapshot();
  }

  resetView(): void {
    const spec = CAMERA_PRESETS[this.cameraPresetVal];
    this.world.camYaw = spec.camYaw;
    this.world.camPitch = spec.camPitch;
    this.world.camY = spec.camY;
    this.world.frameId++;
    this.pool.invalidatePlate();
    this.computer.noteInput();
    this.requestFrame();
    this.emitSnapshot();
  }

  pressFootprint(x: number, z: number, radius = 0.32, depth = 0.14): boolean {
    if (this.machineHeld) return false;
    if (!Number.isFinite(x) || !Number.isFinite(z)) return false;
    const curStep = this.pool.latticeReady ? this.pool.simStep : this.targetStep;
    this.world.footprints.push({ x, z, radius, depth, bornStep: curStep });
    this.commitContact();
    return true;
  }

  dropSplash(x: number, z: number, amp = 0.15): boolean {
    if (this.machineHeld) return false;
    if (!Number.isFinite(x) || !Number.isFinite(z)) return false;
    const curStep = this.pool.latticeReady ? this.pool.simStep : this.targetStep;
    const t0 = curStep / LATTICE_HZ;
    this.world.ripples.push({ x, z, t0, amp });
    this.commitContact();
    return true;
  }

  private commitContact(): void {
    this.world.frameId++;
    this.pool.invalidatePlate();
    void this.pool.requestLatticeSync(
      this.activeWorldForStep(this.targetStep),
      this.seed,
      false,
      !this.paused,
    );
    this.computer.noteInput();
    this.requestFrame();
    this.emitSnapshot();
  }

  triggerWaveImpulse(): void {
    if (this.machineHeld) return;
    const k = this.impulseCounter++;
    // Place a visible foreground shoreline footprint + an in-grid surf crater splash
    const fpX = -2.2 + (k % 5) * 0.65;
    const fpZ = -2.6 + (k % 3) * 0.55;
    const spX = 0.6 + ((k * 1.35) % 4.0) - 1.5;
    const spZ = 2.8 + (k % 3) * 1.1;
    const curStep = this.pool.latticeReady ? this.pool.simStep : this.targetStep;

    this.world.footprints.push({ x: fpX, z: fpZ, radius: 0.33, depth: 0.15, bornStep: curStep });

    this.world.ripples.push({ x: spX, z: spZ, t0: curStep / LATTICE_HZ, amp: 0.18 });

    // Unpause on dock wave impulse so visitors immediately see crater rings expand across the surf
    this.timeDirection = 1;
    this.paused = false;
    this.resetLiveAnchor(this.targetStep);
    this.world.frameId++;
    this.pool.invalidatePlate();
    void this.pool.requestLatticeSync(this.activeWorldForStep(this.targetStep), this.seed, false, true);
    this.computer.noteInput();
    this.emitSnapshot();
  }

  pickSurface(nx: number, ny: number): BeachPickResult {
    return this.pool.pickSurface(
      clamp(nx, 0, 1),
      clamp(ny, 0, 1),
      this.cssW,
      this.cssH,
      this.activeWorldForStep(this.pool.latticeReady ? this.pool.simStep : this.targetStep),
      this.seed,
    );
  }

  interactAt(nx: number, ny: number): BeachPickResult {
    const hit = this.pickSurface(nx, ny);
    if (hit.hitKind === 1) {
      this.pressFootprint(hit.x, hit.z, 0.32, 0.14);
    } else if (hit.hitKind === 2) {
      this.dropSplash(hit.x, hit.z, 0.16);
    } else {
      this.computer.noteInput();
    }
    return hit;
  }

  toggleRewind(): TimeDirection {
    const next: TimeDirection = this.timeDirection === 1 ? -1 : 1;
    return this.setTimeDirection(next);
  }

  setTimeDirection(dir: TimeDirection): TimeDirection {
    this.timeDirection = dir;
    if (dir === -1) {
      this.paused = false;
    }
    this.resetLiveAnchor(this.pool.latticeReady ? this.pool.simStep : this.targetStep);
    this.pool.invalidatePlate();
    this.computer.noteInput();
    if (!this.paused) this.scheduleLiveLatticePump();
    this.emitSnapshot();
    return this.timeDirection;
  }

  rewindSeconds(deltaSec = 0.25): boolean {
    if (this.machineHeld) return false;
    const deltaSteps = Math.max(1, Math.round(Math.abs(deltaSec) * LATTICE_HZ));
    this.targetStep -= deltaSteps;
    this.world.timeS = this.targetStep / LATTICE_HZ;
    this.world.frameId++;
    this.resetLiveAnchor(this.targetStep);
    this.pool.invalidatePlate();
    void this.pool.requestLatticeSync(
      this.activeWorldForStep(this.targetStep),
      this.seed,
      false,
      !this.paused,
    );
    this.computer.noteInput();
    this.requestFrame();
    this.emitSnapshot();
    return true;
  }

  async seekTime(timeS: number): Promise<void> {
    if (this.machineHeld) return;
    if (!Number.isFinite(timeS)) return;
    this.targetStep = Math.round(timeS * LATTICE_HZ);
    this.world.timeS = this.targetStep / LATTICE_HZ;
    this.world.frameId++;
    this.resetLiveAnchor(this.targetStep);
    this.pool.invalidatePlate();
    this.computer.noteInput();
    this.emitSnapshot();
    await this.pool.requestLatticeSync(this.activeWorldForStep(this.targetStep), this.seed, false, false);
    this.requestFrame();
    this.emitSnapshot();
  }

  setSeed(seed: bigint): void {
    if (this.machineHeld) return;
    this.pool.cancelNext();
    this.seed = seed;
    this.world.frameId++;
    this.pool.invalidatePlate();
    this.requestFrame();
    this.emitSnapshot();
  }

  togglePause(): boolean {
    return this.setPaused(!this.paused);
  }

  setPaused(paused: boolean): boolean {
    if (this.machineHeld) return this.paused;
    this.paused = paused;
    if (paused) {
      this.clearLiveSyncTimer();
      // Lock targetStep to current exact lattice step and ensure fresh digest for Stage 2 settle
      if (this.pool.latticeReady) {
        this.targetStep = this.pool.simStep;
        this.world.timeS = this.targetStep / LATTICE_HZ;
        void this.pool.requestLatticeSync(
          this.activeWorldForStep(this.targetStep),
          this.seed,
          false,
          false,
        );
      }
      this.requestFrame();
    } else {
      this.resetLiveAnchor(this.pool.latticeReady ? this.pool.simStep : this.targetStep);
      this.pool.invalidatePlate();
      this.scheduleLiveLatticePump();
    }
    this.emitSnapshot();
    return this.paused;
  }

  setComputerCameraPreset(preset: ComputerCameraPreset): void {
    this.computer.setCameraPreset(preset);
  }

  probeParticle(id: bigint): ProbedBeachParticle | null {
    return this.pool.probeParticle(id, this.activeWorldForStep(this.pool.latticeReady ? this.pool.simStep : this.targetStep), this.seed);
  }

  runLatticeSelfTest(parity = false): Promise<BeachSelfTestResult> {
    return this.pool.runSelfTest(parity);
  }

  async setWorkerCountOverride(count: number | null): Promise<number> {
    const n = await this.pool.setWorkerCountOverride(count);
    this.requestFrame();
    this.emitSnapshot();
    return n;
  }

  waitForReady(timeoutMs = 15000): Promise<boolean> {
    return this.pool.waitForReady(timeoutMs);
  }

  waitForSettledStage2(timeoutMs = 30000): Promise<boolean> {
    return this.pool.waitForSettledStage2(timeoutMs);
  }

  private computeIsSettled(): boolean {
    return (
      this.paused &&
      !this.pointerDown &&
      this.pool.latticeReady &&
      !this.pool.simBusy &&
      this.pool.simStep === this.targetStep &&
      this.pool.presentedStage === 2 &&
      this.pool.plateDigest !== ""
    );
  }

  getDockSnapshot(): BeachDockSnapshot {
    const simStep = this.pool.latticeReady ? this.pool.simStep : this.targetStep;
    return {
      fps: Number(this.measuredFps.toFixed(1)),
      workMs: Number(this.measuredWorkMs.toFixed(2)),
      timeS: simStep / LATTICE_HZ,
      timeDirection: this.timeDirection,
      scrub: this.scrub ? { offset: (simStep-this.scrub.from)/LATTICE_HZ,
        depth: this.scrub.site ? this.pool.depthAt(this.scrub.site.x,this.scrub.site.z) : null } : null,
      paused: this.paused,
      sunLive:this.sky.live, sunMinute:this.sky.minute,
      lightingPreset: this.lightingPresetVal,
      cameraPreset: this.cameraPresetVal,
      windMps: this.world.windMps,
      computerVisible: this.computer.visible,
      plateWidth: this.pool.plateWidth,
      plateHeight: this.pool.plateHeight,
    };
  }

  getSnapshot(): BeachComputerSnapshot {
    const dock = this.getDockSnapshot();
    const simStep = this.pool.latticeReady ? this.pool.simStep : this.targetStep;
    const workingSlabBytes = this.pool.workingSlabBytes + this.computer.workingSlabBytes;
    const world = this.activeWorldForStep(simStep);
    return {
      ...dock,
      addressablePopulation: ADDRESSABLE_PARTICLES,
      scaleLabel: "1.00e18",
      particleArrayBytes: 0,
      workingSlabBytes,
      workingSlabMb: Number((workingSlabBytes / 1048576).toFixed(1)),
      simStep,
      sunElev: this.world.sunElev,
      sunAzim: this.world.sunAzim,
      tideM: this.world.tideM,
      camYaw: this.world.camYaw,
      camPitch: this.world.camPitch,
      camY: this.world.camY,
      footprintsCount: world.footprints.length,
      ripplesCount: world.ripples.length,
      rewindDepthSec: this.pool.rewindDepthSec,
      rewindCapacitySec: Math.max(this.pool.rewindDepthSec,REWIND_CAPACITY_SEC),
      computerBackend: this.computer.backend,
      computerTicks: this.computer.ticks,
      droppedTicks: this.droppedTicksVal,
      ...this.computer.snapshot(),
      stateMutationSeq: this.computer.stateMutationSeq,
      beachBackend: this.pool.backend,
      renderStage: this.pool.presentedStage,
      framesRendered: this.pool.framesRendered,
      workersReady: this.pool.workersReady,
      laneCount: this.pool.laneCount,
      sharedSlabActive: this.pool.sharedSlabActive,
      isSettled: this.computeIsSettled(),
      plateDigest: this.pool.plateDigest,
      latticeDigest: this.pool.latticeDigest,
      latticeInjections: this.pool.latticeInjections,
    };
  }

  private emitSnapshot(): void {
    if (this.onDock) {
      this.onDock(this.getDockSnapshot());
    } else if (this.shellWorld) {
      const s = this.getDockSnapshot();
      const minute = Math.floor(s.sunMinute);
      const t = s.timeS - 5.25;
      const mag = Math.abs(t).toFixed(1);
      const clock = (t < 0 && mag !== "0.0" ? "−" : "") + mag + " s";
      const text = formatReadout(
        s.plateWidth,
        s.plateHeight,
        s.fps,
        s.workMs,
        s.timeDirection < 0 || t < 0 ? clock : "",
        s.paused,
      );
      this.syncShellUi({
        readout: text,
        guide: "",
        dock: `${s.computerVisible}|${s.timeDirection}|${s.paused}|${s.lightingPreset}|${s.cameraPreset}|${s.sunLive}`,
        sunMinute: minute,
        computerVisible: s.computerVisible,
      });
    }
    this.onSnapshot?.(this.getSnapshot());
  }

  // ---- direct manipulation of the displayed surface ----
  private contactAt(x: number, y: number): BeachPickResult | null {
    const r=this.fullRect();
    const nx=(x-r.left)/r.width,ny=(y-r.top)/r.height;
    if(!(nx>=0 && nx<1 && ny>=0 && ny<1))return null;
    return this.pickSurface(nx,ny);
  }

  private resetHands(): void {
    this.hands.clear();
    this.stroke=null;
    this.orbiting=false;
  }

  private readonly interruptHands=():void=>{
    this.resetHands();
  };

  private touchTime(e: PointerEvent): number {
    const now = performance.now();
    return e.timeStamp > 0 && e.timeStamp <= now ? e.timeStamp : now;
  }

  private readonly onPointerDown = (e: PointerEvent): void => {
    if (e.button!==0 || this.machineHeld || !this.running || this.scrub || document.hidden) return;
    this.hands.set(e.pointerId,{x:e.clientX,y:e.clientY});
    try { this.beachCanvas.setPointerCapture(e.pointerId); } catch { /* synthetic input */ }
    if(this.hands.size>1){
      this.stroke=null;
      this.orbiting=true;
      return;
    }
    const hit=this.contactAt(e.clientX,e.clientY);
    if(!hit){this.resetHands();return;}
    if(hit.hitKind)this.lastSite=hit;
    const started=this.touchTime(e);
    this.stroke={x:e.clientX,y:e.clientY,hit,last:hit,dragged:false,pending:false,
      nextDrop:started+280,layers:0,carried:[]};
  };

  // Pick up one existing column at its current washed strength. A dated
  // replacement preserves both the old site in the past and the active
  // contact limit. A carried grain never leaves a trail of duplicates.
  private grab(hit: BeachPickResult): BeachFootprint[] {
    const marks=this.activeWorldForStep(this.pool.simStep).footprints;
    let best=Infinity,centre:BeachFootprint|undefined;
    for(let i=0;i<marks.length;i++){
      const f=marks[i];
      if(f.depth>=0 || this.pool.sandRemaining(i)<=0)continue;
      const d=Math.hypot(f.x-hit.x,f.z-hit.z);
      if(d<best && d<.86*f.radius){centre=f;best=d;}
    }
    if(!centre)return [];
    const lifted:BeachFootprint[]=[];
    for(let i=0;i<marks.length;i++){
      const f=marks[i], keep=this.pool.sandRemaining(i);
      if(f.depth>=0 || keep<=0 || Math.hypot(f.x-centre.x,f.z-centre.z)>.12)continue;
      lifted.push({...f,depth:f.depth*keep,source:f.source??this.world.footprints.indexOf(f)});
    }
    return lifted;
  }

  private pour(now: number): void {
    const s=this.stroke;
    if(!s || s.hit.hitKind!==1 || s.dragged || s.layers>=7 || now<s.nextDrop ||
        !this.pool.latticeReady || document.hidden || this.machineHeld)return;
    // The hold owns the deadlines. Commit the layers that arrived
    // since the last observation together at the current world step.
    const bornStep=this.pool.simStep;
    while(s.layers<7 && now>=s.nextDrop){
      const i=s.layers++;
      const angle=s.hit.x*1.7+s.hit.z*2.3+i*2.399963;
      const shift=i===0?0:.019+.01*(i%3);
      s.nextDrop+=132;
      this.world.footprints.push({
        x:s.hit.x+shift*Math.cos(angle),z:s.hit.z+shift*Math.sin(angle),
        radius:.354-.031*i,depth:-(.137-.013*i),bornStep
      });
    }
    this.commitContact();
  }

  private strokeToward(x: number, y: number, release: boolean): void {
    const s=this.stroke;
    if(!s?.dragged || !s.pending || document.hidden || this.machineHeld)return;
    s.pending=false;
    const hit=this.contactAt(x,y);
    if(!hit?.hitKind)return;
    const step=this.pool.latticeReady?this.pool.simStep:this.targetStep;
    const depth=this.pool.depthAt(hit.x,hit.z);
    this.lastSite=hit;
    if(s.carried.length){
      // Project the visible ray onto the original grab plane. The moving
      // crown can otherwise pull its own pick towards the observer.
      const scale=(this.world.camY-s.hit.y)/(this.world.camY-hit.y);
      if(!Number.isFinite(scale) || scale<=0)return;
      const dx=(hit.x+6)*scale-(s.hit.x+6),dz=(hit.z+7.2)*scale-(s.hit.z+7.2);
      const px=s.hit.x+dx,pz=s.hit.z+dz;
      if(this.pool.depthAt(px,pz)===null || Math.hypot(px-s.last.x,pz-s.last.z)<(release?.003:.045))return;
      const active=this.activeWorldForStep(step).footprints;
      for(const f of s.carried){
        const i=active.findIndex(p=>p.source===f.source);
        const amount=i<0?f.depth:active[i].depth*this.pool.sandRemaining(i);
        if(amount<0)this.world.footprints.push({...f,x:f.x+dx,z:f.z+dz,depth:amount,bornStep:step});
      }
      s.last={...hit,x:px,z:pz};
      this.commitContact();
      return;
    }
    // The spacing is measured on the bed. Fast swipes deliver the same
    // connected ridge as a slow stroke, in one publication per sample.
    const dx=hit.x-s.last.x,dz=hit.z-s.last.z;
    const distance=Math.hypot(dx,dz);
    if(depth===null){s.last=hit;return;}
    if(hit.hitKind===2){
      if(s.last.hitKind===2 && distance<.42)return;
      this.dropSplash(hit.x,hit.z,.115);
      s.last=hit;
      return;
    }
    if(s.last.hitKind!==1){s.last=hit;this.pressFootprint(hit.x,hit.z,.27,-.11);return;}
    const spacing=.16;
    const count=Math.floor(distance/spacing);
    if(!count && (!release || distance<.025))return;
    let used=0;
    for(let i=1;i<=Math.max(count,1);i++){
      used=Math.min(i*spacing,distance)/distance;
      this.world.footprints.push({x:s.last.x+dx*used,z:s.last.z+dz*used,
        radius:.27,depth:-.112,bornStep:step});
    }
    s.last={...hit,x:s.last.x+dx*used,z:s.last.z+dz*used};
    this.commitContact();
  }

  private readonly onPointerMove = (e: PointerEvent): void => {
    const hand=this.hands.get(e.pointerId);
    if(!hand)return;
    let dx=e.clientX-hand.x,dy=e.clientY-hand.y;
    hand.x=e.clientX;hand.y=e.clientY;
    const s=this.stroke;
    if(s && !s.dragged){
      dx=hand.x-s.x;dy=hand.y-s.y;
      if(Math.hypot(dx,dy)<5)return;
      s.dragged=true;
      if(!s.hit.hitKind)this.orbiting=true;
      else if(s.hit.hitKind===2){
        // Even a fast stroke ending on land displaced the starting water.
        this.dropSplash(s.hit.x,s.hit.z,.105);
      }else if(!s.layers)s.carried=this.grab(s.hit);
    }
    if(this.orbiting){
      const r=this.fullRect();
      this.world.camYaw+=2.4*dx/(this.hands.size*Math.max(1,r.width));
      this.world.camPitch=clamp(this.world.camPitch+1.6*dy/(this.hands.size*Math.max(1,r.height)),-.78,.45);
      this.world.frameId++;
      this.pool.markInteractiveDirty();
      this.requestFrame();
    }else if(s)s.pending=true;
  };

  private readonly onPointerCancel = (e: PointerEvent): void => {
    if(!this.hands.delete(e.pointerId))return;
    if(!this.hands.size)this.resetHands();
  };

  private readonly onPointerUp = (e: PointerEvent): void => {
    if(!this.hands.has(e.pointerId))return;
    const s=this.stroke;
    if(s && !this.orbiting){
      if(!s.dragged && Math.hypot(e.clientX-s.x,e.clientY-s.y)>=5)this.onPointerMove(e);
      if(s.dragged && !this.orbiting){
        s.pending=true;
        this.strokeToward(e.clientX,e.clientY,true);
      }else if(!s.dragged){
        this.pour(this.touchTime(e));
        if(!s.layers){
          if(s.hit.hitKind===1)this.pressFootprint(s.hit.x,s.hit.z);
          else if(s.hit.hitKind===2)this.dropSplash(s.hit.x,s.hit.z,.16);
        }
      }
    }
    this.onPointerCancel(e);
  };

  private advanceHands(now: number):void {
    if(!this.stroke || this.orbiting)return;
    if(this.stroke.pending){
      const hand=this.hands.values().next().value;
      if(hand)this.strokeToward(hand.x,hand.y,false);
    }else this.pour(now);
  }

  private readonly onWheel = (e: WheelEvent): void => {
    e.preventDefault();
    if (this.machineHeld) return;
    const magSteps = clamp(Math.round(Math.abs(e.deltaY) / 14), 1, 24);
    if (e.deltaY < 0) {
      this.rewindSeconds(magSteps / LATTICE_HZ);
    } else {
      this.timeDirection = 1;
      this.targetStep += magSteps;
      this.world.timeS = this.targetStep / LATTICE_HZ;
      this.world.frameId++;
      this.resetLiveAnchor(this.targetStep);
      this.pool.invalidatePlate();
      void this.pool.requestLatticeSync(
        this.activeWorldForStep(this.targetStep),
        this.seed,
        false,
        !this.paused,
      );
      this.computer.noteInput();
      this.requestFrame();
      this.emitSnapshot();
    }
  };

  private readonly onContextMenu = (e: MouseEvent): void => {
    e.preventDefault();
  };

  private bindBeachPointerEvents(): void {
    window.addEventListener("blur",this.interruptHands);
    this.beachCanvas.addEventListener("lostpointercapture", this.onPointerCancel);
    this.beachCanvas.addEventListener("pointerdown", this.onPointerDown);
    window.addEventListener("pointermove", this.onPointerMove, { passive: true });
    window.addEventListener("pointerup", this.onPointerUp, { passive: true });
    window.addEventListener("pointercancel", this.onPointerCancel, { passive: true });
    this.beachCanvas.addEventListener("wheel", this.onWheel, { passive: false });
    this.beachCanvas.addEventListener("contextmenu", this.onContextMenu);
  }

  private unbindBeachPointerEvents(): void {
    window.removeEventListener("blur",this.interruptHands);
    this.beachCanvas.removeEventListener("lostpointercapture", this.onPointerCancel);
    this.beachCanvas.removeEventListener("pointerdown", this.onPointerDown);
    window.removeEventListener("pointermove", this.onPointerMove);
    window.removeEventListener("pointerup", this.onPointerUp);
    window.removeEventListener("pointercancel", this.onPointerCancel);
    this.beachCanvas.removeEventListener("wheel", this.onWheel);
    this.beachCanvas.removeEventListener("contextmenu", this.onContextMenu);
  }

  private readonly frameLoop = (nowMs: number,view?:StageView): void => {
    if (!this.running || this.disposed) return;
    const began=performance.now();
    this.rafId=0;
    this.requestFrame();
    if(view){
      if(this.backingW!==view.width || this.backingH!==view.height || this.dpr!==view.dpr)this.sizeFor(view);
      else this.place(view);
    }else if(this.dpr!==(window.devicePixelRatio||1))this.resize();
    this.beachCtx.observe(view);

    this.advanceHands(nowMs);
    this.pool.publishDue();
    if (this.runtimeBus && this.beachFeed) {
      const latGen = this.pool.latticeGen;
      const advanced = latGen > 0 && latGen !== this.lastFedLatGen;
      if (advanced) {
        this.lastFedLatGen = latGen;
        const skin = this.pool.publishedSkin();
        if (skin) this.beachFeed.update(skin);
      }
      this.runtimeBus.liquidlight.stepFrame(advanced ? 1 : 0);
    }
    this.computer.present();
    if (nowMs - this.lastFrameMs >= 500) {
      const frames = this.pool.framesRendered;
      this.measuredFps = 1000 * (frames - this.lastRendered) / (nowMs - this.lastFrameMs);
      this.measuredWorkMs = this.workFrames ? this.workSum / this.workFrames : 0;
      this.workSum = this.workFrames = 0;
      this.lastFrameMs = nowMs;
      this.lastRendered = frames;
    }
    if (this.apertureHeld || (view && (view.visibleWidth<1 || view.visibleHeight<1))) return;

    // 3. ALWAYS render/blit #beach-viewport (NEVER skipped when co-visible 3D computer split is ON!)
    const isRest =
      this.paused &&
      !this.pointerDown &&
      this.pool.latticeReady &&
      !this.pool.simBusy &&
      this.pool.simStep === this.targetStep;

    if(this.sky.live && !this.machineHeld){
      this.sky.read(this.world,Date.now(),isRest || !this.pool.optics.available);
      this.updateSunGlyph();
    }
    const activeWorld = this.activeWorldForStep(this.pool.latticeReady ? this.pool.simStep : this.targetStep);
    this.pool.renderOrBlit(this.beachCtx, this.backingW, this.backingH, {
      cssWidth: this.cssW,
      cssHeight: this.cssH,
      dpr: this.dpr,
      world: activeWorld,
      seed: this.seed,
      isRest,
    });
    this.workSum+=performance.now()-began;
    this.workFrames++;

    this.emitSnapshot();
  };
}
