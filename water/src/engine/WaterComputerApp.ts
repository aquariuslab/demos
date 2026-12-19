// The D12 module advances the glass, fluid parcels and hard-rod channels.
// The world and its cutaway share one native machine and separate apertures.

import {
  AquariusComputerCore,
  type ComputerBackendKind,
  type ComputerCameraPreset,
} from "./computerCore";
import {
  CONTAINER_ORDER,
  CONTAINER_PROFILES,
  FluidKernel,
  type ContainerForm,
  type ContainerIndex,
} from "./fluidKernel";
import {
  SCALE_TIERS,
  probeMoleculeO1,
  type ProbedMolecule,
  type ScaleTierIndex,
} from "./hilbertProbe";
import { SoftspaceOpticsPool, type OpticsBackendKind } from "./opticsPool";
import {
  acquireAquariusRuntimeBus,
  N3A,
} from "../../../shared/runtime-bus.mjs";
import { power, readout, SEP } from "../reading";

type RuntimeBus = NonNullable<Awaited<ReturnType<typeof acquireAquariusRuntimeBus>>>;
type WaterFeed = ReturnType<RuntimeBus["liquidlight"]["createWaterFeed"]>;
type ShellBinding = ReturnType<RuntimeBus["shell"]["bindWorld"]>;

export type {
  ComputerBackendKind,
  ComputerCameraPreset,
  ContainerForm,
  ContainerIndex,
  OpticsBackendKind,
  ProbedMolecule,
  ScaleTierIndex,
};

export type TimeDirection = 1 | -1;

export interface WaterComputerSnapshot {
  readonly scaleTier: ScaleTierIndex;
  readonly scaleLabel: "1.00e15" | "1.00e18" | "1.00e21" | "1.00e24";
  readonly volumeScale: number;
  readonly addressablePopulation: bigint;

  /** Logical working arrays. Native memory and retained history are reported separately. */
  readonly workingSlabBytes: number;
  readonly workingSlabKb: number;

  /** Live measured frame rate (Hz). */
  readonly fps: number;
  /** Mean main-thread work per delivered frame over the same window (ms). */
  readonly workMs: number;

  /** Signed reversible simulation step clock & time state. */
  readonly simStep: number;
  readonly timeDirection: TimeDirection;
  readonly paused: boolean;

  /** Container geometry state (tumbler / goblet / bowl / flask / open vanish-to-spill). */
  readonly containerForm: ContainerForm;
  readonly containerIndex: ContainerIndex;
  readonly pourActive: boolean;

  /** Always-on 12-vessel RingModesSolver + FrameLatticeUpdater live compute telemetry. */
  readonly computerVisible: boolean;
  readonly computerBackend: ComputerBackendKind;
  readonly computerTicks: number;
  readonly droppedTicks: number;
  readonly simUnits: number;
  readonly vesselQ: Float64Array;
  readonly vesselFlux: Float64Array;
  readonly vesselMeterNorm: Float32Array;
  readonly stateMutationSeq: number;

  /** Photorealistic glass-of-water optics telemetry (softspace_optics.wasm workers). */
  readonly opticsBackend: OpticsBackendKind;
  readonly opticsStage: 0 | 1 | 2;
  readonly opticsPlateWidth: number;
  readonly opticsPlateHeight: number;
  readonly opticsFramesRendered: number;
  readonly opticsWorkersReady: number;
  readonly sharedSlabActive: boolean;
  readonly isSettled: boolean;

  /** Physical pose, live spill telemetry & exact N2 XOR rewind capacity. */
  readonly fragments: number;
  readonly impactSpeed: number;
  readonly tiltRad: number;
  readonly liftY: number;
  readonly shellX: number;
  readonly shellZ: number;
  readonly parcelInteractions: number;
  /** Cumulative loss to pair viscosity and table shear for this fill, in J. */
  readonly viscousHeatJ: number;
  /** Fraction of this fill supported in the displayed shallow layer. */
  readonly pooledFraction: number;
  readonly parcelCount: number;
  readonly historyBytes: number;
  readonly contactBytes: number;
  readonly returnPoint: {x:number; y:number; steps:number} | null;
  readonly comparison: number;
  readonly canReturn: boolean;
  readonly heldContact: {upper:boolean; folds:number; id:bigint; shift:number; steps:number; sector:number} | null;
  readonly rodStep: number;
  readonly machineBytes: number;
  readonly airborneParcels: number;
  readonly spilledParcels: number;
  readonly rewindDepth: number;
  readonly rewindCapacity: number;
  readonly yaw: number;
  readonly pitch: number;
  readonly zoom: number;
}

export type WaterDockSnapshot = Pick<WaterComputerSnapshot,
  "scaleTier" | "scaleLabel" | "fps" | "workMs" | "simStep" |
  "timeDirection" | "paused" | "containerForm" | "computerVisible" |
  "opticsPlateWidth" | "opticsPlateHeight" | "fragments" | "parcelInteractions" |
  "viscousHeatJ" | "pooledFraction" | "parcelCount" | "contactBytes" |
  "returnPoint" | "comparison" | "canReturn" | "heldContact">;

export interface WaterComputerMount {
  readonly waterCanvas: HTMLCanvasElement;
  readonly computerCanvas: HTMLCanvasElement;
  readonly onSnapshot?: (snapshot: WaterComputerSnapshot) => void;
  readonly onDock?: (snapshot: WaterDockSnapshot) => void;
}

export interface WaterComputerController {
  start(): void;
  setMachineHeld(held: boolean): void;
  setApertureHeld(held: boolean): void;
  stop(): void;
  dispose(): void;
  setComputerVisible(visible: boolean): Promise<void>;
  toggleComputerVisible(): Promise<boolean>;
  setContainer(kind: ContainerForm): ContainerForm;
  stepContainer(): ContainerForm;
  stepScale(): ScaleTierIndex;
  setScaleTier(tier: ScaleTierIndex): ScaleTierIndex;
  triggerPourImpulse(targetAngleRad?: number): void;
  triggerSplash(nx?: number, ny?: number, strength?: number): void;
  pinFuture(): number;
  savedFuture(index?:number): number;
  openFuture(ticket:number): boolean;
  compare(side:1|-1): boolean;
  returnToTouch(): boolean;
  toggleRewind(): TimeDirection;
  setTimeDirection(dir: TimeDirection): TimeDirection;
  rewindSteps(steps?: number): boolean;
  togglePause(): boolean;
  setPaused(paused: boolean): boolean;
  setComputerCameraPreset(preset: ComputerCameraPreset): void;
  probeMolecule(id: bigint, substep?: number): ProbedMolecule | null;
  surfaceProbe(parcel:number):ProbedMolecule|null;
  /** Order zero edits one packet. Order e edits a descending run of
   * 2^e origins of the same parity with alternating signed displacement. */
  setContact(id:bigint, displacement:number, order?:number):boolean;
  /** Query a hard rod under the current edit field. Two layers form one forward step. */
  readRod(id: bigint, layer?: bigint): ReturnType<FluidKernel["readRod"]>;
  stateDigest(): string;
  stepExact(n: number): void;
  resize(): void;
  getDockSnapshot(): WaterDockSnapshot;
  getSnapshot(): WaterComputerSnapshot;
  waitForOpticsReady(timeoutMs?: number): Promise<boolean>;
  syncShellUi?(
    stateKey: string,
    payload: { readout: string; guide: string; dock: string; drawer: boolean },
    wakeMode?: number,
  ): boolean;
  getRuntimeLedger?(): {
    liquidlight: ReturnType<RuntimeBus["liquidlight"]["stats"]> | null;
    softshell: ReturnType<RuntimeBus["shell"]["stats"]> | null;
  };
}

type PointerMode = "none" | "shell_grab" | "orbit" | "touch_field";

export class WaterComputerApp implements WaterComputerController {
  private readonly waterCanvas: HTMLCanvasElement;
  private readonly waterCtx: import("./nativePlate").NativePlate;
  private readonly computerCanvas: HTMLCanvasElement;
  private readonly onSnapshot?: (snapshot: WaterComputerSnapshot) => void;
  private readonly onDock?: (snapshot: WaterDockSnapshot) => void;

  private readonly fluid = new FluidKernel();
  private readonly optics = new SoftspaceOpticsPool();
  private readonly computer: AquariusComputerCore;

  private cssW = 1440;
  private cssH = 900;
  private dpr = 1;
  private backingW = 1440;
  private backingH = 900;

  // Camera state (matched to softspace_optics_wasm.c perspective math)
  private yaw = 0.28;
  private pitch = 0.32;
  private manualZoom: number | null = null;
  private get zoom(): number {
    // Read the restored pose, including before the next dock update.
    if (this.manualZoom !== null) return this.manualZoom;
    const base = this.cssW / Math.max(1, this.cssH) < 0.85 ? 1.035 : 1.36;
    return base / (1 + (this.fluid.volumeScale - 1) * 0.42);
  }
  private userOrbited = false;

  // Scale & time state
  private scaleTier: ScaleTierIndex = 3;
  private timeDirection: TimeDirection = 1;
  private paused = false;

  // Pointer interaction state on #water-viewport only (zero keyboard listeners in engine)
  private pointerId: number | null = null;
  private pointerMode: PointerMode = "none";
  private pointerLastX = 0.5;
  private pointerLastY = 0.5;
  private pointerDownX = 0;
  private pointerDownY = 0;
  private pointerDownMs = 0;
  private pointerMovedPx = 0;
  private pinTimer = 0;
  private lastTouch: {folds:number; step:number; token:number; shift:number; x:number; y:number; source:bigint; steps:number} | null=null;
  private returning=false;
  private get returnPoint() {
    const p=this.lastTouch;
    return this.returning && this.paused && p && p.step===this.fluid.simStep &&
      this.fluid.hasTouch(p.step,p.token) ? p : null;
  }
  private nearRing() {
    const p=this.returnPoint;
    return p && Math.hypot((p.x-this.pointerLastX)*this.cssW,(p.y-this.pointerLastY)*this.cssH)<=24 ? p : null;
  }
  private heightDrag: {id:number; y:number; source:bigint; before:bigint} | null = null;
  private pin: {folds:number; startFolds:number; initial:number; crossing:number; source:bigint; id:bigint; shift:number; steps:number; sector:number; wasPaused:boolean} | null = null;

  private readonly pickOne = (): void => {
    this.pinTimer=0;
    if (this.pointerId===null || this.pointerMovedPx>=3 || this.pivot || this.machineHeld ||
        this.fluid.fragmentCount || this.hidden || !this.running) return;
    const picked=this.pointerMode==="shell_grab";
    const ring=this.nearRing();
    if (!ring && !picked && this.fluid.shellVisible) return;
    const id=ring?.source ?? this.surfaceProbe(this.fluid.pickContact(this.pointerLastX,this.pointerLastY,picked))?.id;
    if (id===undefined) return;
    const crossing=ring?.folds ? this.fluid.contactTree(id,ring.folds) :
      ring?.steps ? this.fluid.contactCrossing(id,ring.steps) : null;
    const shift=ring?.shift??32,steps=crossing?.steps??0;
    const folds=ring?.folds??0;
    this.pin={source:id,id:crossing?.id??id,initial:shift,crossing:folds?0:steps,shift,steps,folds,startFolds:folds,
      sector:crossing?.sector??0,wasPaused:this.paused};
    this.setPaused(true);
  };

  private finishPin(commit=false): void {
    if (this.pinTimer) window.clearTimeout(this.pinTimer);
    this.pinTimer=0;
    const pin=this.pin;
    if (!pin) return;
    this.pin=null;
    this.heightDrag=null;
    this.pointerId=null;
    this.pointerMode="none";
    const revisit=this.returnPoint, ring=this.nearRing();
    if(commit && ring && ring.source===pin.source && ring.shift===pin.shift && ring.steps===pin.steps && ring.folds===pin.folds){
      this.toggleRewind();
      return;
    }
    if (commit && this.changeContact(pin.id,pin.shift,pin.folds,pin.folds||1)){
      this.fluid.markTouch(ring?.x??this.pointerLastX,ring?.y??this.pointerLastY,
        pin.source,pin.steps,pin.shift,pin.folds);
      this.lastTouch=this.fluid.lastMark();
      this.returning=false;
      if(!ring)this.cancelComparison();
      if(ring && this.stopAtOriginal())return;
    }
    this.setPaused(pin.wasPaused && !(commit && revisit));
    if (commit) this.respond();
  }
  private pivot: {id:number; x:number; y:number; angle:number} | null = null;
  private turn = 0;
  private turnBias = 0;

  private stroke(x: number, rect: DOMRect): number {
    const r = x/(.45*Math.min(rect.width,rect.height));
    const d = Math.max(0,Math.abs(r)-.25);
    return r*(1.12+1.62*Math.abs(r)) + Math.sign(r)*Math.min(.76,6*d*d);
  }

  // Loop, fixed 60 Hz accumulator & FPS metrology
  private rafId = 0;
  private readonly stage = typeof window !== "undefined" ? window.__aquariusStage : undefined;
  private readonly display = this.stage?.display;
  private runtimeBus: RuntimeBus | null = null;
  private waterFeed: WaterFeed | null = null;
  private shellBinding: ShellBinding | null = null;
  private busLoading = false;
  private hasExternalUi = false;
  private pendingShellSync: {
    key: string;
    payload: { readout: string; guide: string; dock: string; drawer: boolean };
    wakeMode: number;
  } | null = null;
  private inShellRewind = false;
  private readonly futureBranches = new Map<number, number>();
  private lastFeedStep = NaN;
  private liquidlightSettled = false;
  private pendingRewindSteps = 0;

  private camEx = 0;
  private camEy = 0.48;
  private camEz = 3.15;
  private camFx = 0;
  private camFy = 0;
  private camFz = -1;
  private camRx = 1;
  private camRy = 0;
  private camRz = 0;
  private camUx = 0;
  private camUy = 1;
  private camUz = 0;
  private camInvU = 1 / 0.55;
  private camInvV = 1 / 0.55;
  private camW = 1440;
  private camH = 900;

  private updateCameraBasis(w: number, h: number): void {
    const ratio = w / Math.max(1, h);
    const d = 3.15 / Math.max(1e-4, this.framingZoom);
    const cp = Math.cos(this.pitch), sp = Math.sin(this.pitch);
    const sy = Math.sin(this.yaw), cy = Math.cos(this.yaw);
    const ox = d * sy * cp, oy = 0.48 + d * sp, oz = d * cy * cp;
    let fx = -ox, fy = 0.48 - oy, fz = -oz;
    const fl = Math.hypot(fx, fy, fz) || 1;
    fx /= fl; fy /= fl; fz /= fl;
    let rx = -fz, rz = fx;
    const rl = Math.hypot(rx, rz) || 1;
    rx /= rl; rz /= rl;
    const ux = -rz * fy;
    const uy = rz * fx - rx * fz;
    const uz = rx * fy;
    const s = Math.sin(this.fluid.angle);
    const narrow = Math.max(0, Math.min(1, (0.84 - ratio) / 0.38));
    const shift = 0.295 * narrow * s * s * s;
    this.camEx = ox + rx * shift;
    this.camEy = oy;
    this.camEz = oz + rz * shift;
    this.camFx = fx; this.camFy = fy; this.camFz = fz;
    this.camRx = rx; this.camRy = 0; this.camRz = rz;
    this.camUx = ux; this.camUy = uy; this.camUz = uz;
    this.camInvU = 1 / Math.max(1e-6, 0.55 * ratio);
    this.camInvV = 1 / 0.55;
    this.camW = w;
    this.camH = h;
  }

  private readonly projectWaterParcel = (
    x: number,
    y: number,
    z: number,
  ): { x: number; y: number; depth: number } | null => {
    const dx = x - this.camEx, dy = y - this.camEy, dz = z - this.camEz;
    const depth = this.camFx * dx + this.camFy * dy + this.camFz * dz;
    if (!(depth > 0.03)) return null;
    const u = (this.camRx * dx + this.camRy * dy + this.camRz * dz) * this.camInvU / depth;
    const v = (this.camUx * dx + this.camUy * dy + this.camUz * dz) * this.camInvV / depth;
    return {
      x: (0.5 + 0.5 * u) * this.camW,
      y: (0.5 - 0.5 * v) * this.camH,
      depth,
    };
  };

  private initRuntimeBus(): void {
    if (this.runtimeBus || this.busLoading || this.disposed) return;
    this.busLoading = true;
    void acquireAquariusRuntimeBus(this.stage as Parameters<typeof acquireAquariusRuntimeBus>[0], "./space")
      .then((bus) => {
        if (!bus || this.disposed) return;
        this.runtimeBus = bus;
        const w = Math.max(1, this.waterCanvas.width || this.backingW);
        const h = Math.max(1, this.waterCanvas.height || this.backingH);
        bus.liquidlight.ensureLattice(w, h);
        this.updateCameraBasis(w, h);
        this.waterFeed = bus.liquidlight.createWaterFeed({
          count: this.fluid.count,
          project: this.projectWaterParcel,
        });
        this.shellBinding = bus.shell.bindWorld({
          program: "water",
          aperture: { x: 0, y: 0, width: w, height: h },
          onRewind: (steps: number) => {
            if (this.inShellRewind) return;
            this.inShellRewind = true;
            try {
              this.rewindSteps(steps);
            } finally {
              this.inShellRewind = false;
            }
          },
        });
        if (this.pendingShellSync) {
          const { key, payload, wakeMode } = this.pendingShellSync;
          this.pendingShellSync = null;
          this.shellBinding.sync(key, payload, wakeMode);
        } else if (!this.hasExternalUi) {
          this.syncShellFallback(this.dockReading());
        }
        if (this.computer.machine) {
          this.waterFeed.update({
            px: this.fluid.px,
            py: this.fluid.py,
            pz: this.fluid.pz,
            n3a: this.fluid.n3a,
          });
          bus.liquidlight.stepFrame(1);
          for (let k = 0; k < 4 && bus.liquidlight.stats().sleepRatio < 1; k++) {
            bus.liquidlight.stepFrame(0);
          }
          this.lastFeedStep = this.fluid.simStep;
          this.liquidlightSettled = true;
        }
      })
      .catch(() => {
        this.busLoading = false;
      });
  }

  syncShellUi(
    stateKey: string,
    payload: { readout: string; guide: string; dock: string; drawer: boolean },
    wakeMode: number = N3A.DELTA_COMMIT,
  ): boolean {
    this.hasExternalUi = true;
    if (!this.shellBinding) {
      this.pendingShellSync = { key: stateKey, payload, wakeMode };
      return false;
    }
    return this.shellBinding.sync(stateKey, payload, wakeMode);
  }

  private syncShellFallback(s: WaterDockSnapshot): void {
    if (this.hasExternalUi) return;
    const t = s.simStep / 60;
    const mag = Math.abs(t).toFixed(1);
    const clock = (t < 0 && mag !== "0.0" ? "−" : "") + mag + " s";
    const text = readout(
      s.opticsPlateWidth,
      s.opticsPlateHeight,
      s.fps,
      s.workMs,
      s.timeDirection < 0 || t < 0 ? clock : "",
      s.paused,
    );
    const guide = s.computerVisible
      ? (s.fragments ? `${s.fragments} shards` : `${power(15 + 3 * s.scaleTier)} rods`) +
        SEP +
        `${s.parcelCount.toLocaleString("en-US")} parcels`
      : "";
    const dock = `${s.containerForm}|${s.scaleLabel}|${s.timeDirection}|${s.paused ? 1 : 0}|${s.computerVisible ? 1 : 0}`;
    const stateKey = `${text}\n${guide}\n${dock}`;
    const wake = s.paused || s.fps === 0 ? N3A.PHASE_TRACK : N3A.DELTA_COMMIT;
    if (!this.shellBinding) {
      this.pendingShellSync = {
        key: stateKey,
        payload: { readout: text, guide, dock, drawer: s.computerVisible },
        wakeMode: wake,
      };
      return;
    }
    this.shellBinding.sync(
      stateKey,
      { readout: text, guide, dock, drawer: s.computerVisible },
      wake,
    );
  }

  getRuntimeLedger(): {
    liquidlight: ReturnType<RuntimeBus["liquidlight"]["stats"]> | null;
    softshell: ReturnType<RuntimeBus["shell"]["stats"]> | null;
  } {
    return {
      liquidlight: this.runtimeBus?.liquidlight.stats() ?? null,
      softshell: this.shellBinding?.stats() ?? this.runtimeBus?.shell.stats() ?? null,
    };
  }
  private cancelFrame():void {
    if(this.display)this.display.cancel(this.rafId);
    else cancelAnimationFrame(this.rafId);
    this.rafId=0;
  }
  private running = false;
  private disposed = false;
  private samplingMotion = false;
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

  constructor(mount: WaterComputerMount) {
    this.waterCanvas = mount.waterCanvas;
    this.computerCanvas = mount.computerCanvas;
    this.onSnapshot = mount.onSnapshot;
    this.onDock = mount.onDock;

    this.waterCtx = this.optics.plate.attach(this.waterCanvas);
    this.computer = new AquariusComputerCore(this.computerCanvas);
    this.optics.plate.onInvalidate = this.requestFrame;
    document.addEventListener("visibilitychange", this.onVisibility);
    window.addEventListener("pagehide", this.onHide);
    window.addEventListener("pageshow", this.onVisibility);

    this.fluid.setVolumeScale(SCALE_TIERS[this.scaleTier].volumeScale,this.scaleTier);
    this.fluid.initContainedWater("tumbler");
    this.resize();
    this.bindWaterPointerEvents();
    if (typeof ResizeObserver !== "undefined") {
      this.resizeObserver = new ResizeObserver(() => this.resize());
      this.resizeObserver.observe(this.waterCanvas);
      this.resizeObserver.observe(this.computerCanvas);
    }
    window.addEventListener("resize", this.handleWindowResize, { passive: true });
    window.visualViewport?.addEventListener("resize", this.handleWindowResize, { passive: true });
    // The visible window can move across an unchanged raster.
    window.visualViewport?.addEventListener("scroll", this.handleWindowResize, { passive: true });
  }

  private readonly handleWindowResize = (): void => {
    this.resize();
  };

  setApertureHeld(held: boolean): void {
    this.apertureHeld = held;
    this.requestFrame();
  }

  setMachineHeld(held: boolean): void {
    if (this.machineHeld === held) return;
    this.finishPin();
    if (held) this.pendingRewindSteps = 0;
    this.machineHeld = held;
    this.computer.hold(held);
    if(!held)this.admitArrival();
    this.resetDeadline();
    this.requestFrame();
  }

  private hidden = document.hidden;
  private pendingInput = false;
  private wakeId = 0;
  // One observation opens one task for the next deadline. Only the
  // vessel's clock can admit a step. A missing callback leaves the same
  // deadline with the independent wake timer.
  private endOfFrame?: MessageChannel;
  private previousDisplay = 0;
  private lastDisplayStep = NaN;
  private displayInterval = 0;
  private endpointDue = false;
  private readonly afterPaint = ():void => {
    if(!this.running || this.disposed || this.machineHeld || this.hidden || this.paused || this.apertureHeld || !this.moving)return;
    // The last admitted step still contains an observable pressure
    // solve. Keep it for the next display. Consuming that step here can
    // leave the following early callback with only an old endpoint.
    if(!this.endpointDue){
      const due=this.computer.machine?.ss_site_plan(performance.now())??0;
      if(due>1 || due<0)this.advanceDue(true);
    }
    this.resetDeadline();
  };
  private get moving(): boolean {
    return this.pendingInput || !!this.computer.machine?.ss_site_active();
  }
  private readonly requestFrame = (): void => {
    if (!this.running || this.disposed || this.hidden || this.rafId) return;
    this.rafId=this.display ? this.display.request(this.waterCanvas,this.frameLoop) : requestAnimationFrame(this.frameLoop);
  };
  private readonly onHide = (): void => {
    this.finishPin();
    this.hidden = true;
    this.previousDisplay=0;this.displayInterval=0;this.endpointDue=false;
    this.samplingMotion=false;
    if(this.rafId)this.cancelFrame();
  };
  private readonly onVisibility = (): void => {
    if (document.hidden) return this.onHide();
    this.hidden = false;
    this.resetDeadline();
    this.resize();
    this.requestFrame();
  };

  // The display can be held or have no animation callbacks at all.
  // One deadline belongs to the machine. Drain overdue groups without
  // discarding ticks when the browser resumes a suspended page.
  private resetDeadline(): void {
    if (this.wakeId) window.clearTimeout(this.wakeId);
    this.wakeId = 0;
    this.arm();
  }

  private arm(): void {
    const m = this.computer.machine;
    if (this.wakeId || !m || !this.running || this.disposed || this.machineHeld) return;
    m.ss_site_play(this.timeDirection, Number(this.paused));
    const delay = m.ss_site_delay(performance.now());
    if(delay>=0){
      const observed=this.rafId && !this.hidden && !this.apertureHeld && !m.ss_site_lead();
      this.wakeId = window.setTimeout(this.pump,Math.ceil(delay+(observed?1000/60:0)));
    }
  }

  private readonly pump = (): void => {
    this.wakeId = 0;
    if (!this.running || this.disposed || this.machineHeld) return;
    // A late timer can run just before the display. In that case both
    // readers share the same rule for outstanding clock edges.
    if (this.advanceDue(!!this.rafId && !this.hidden && !this.apertureHeld)) {
      this.arm();
      // The timer keeps time when the browser withholds callbacks.
      // A queued display owns the next observation. Publishing here as
      // well would spend two images in the same display interval.
      if (!this.apertureHeld || this.computer.visible) this.requestFrame();
    }
    this.arm();
  };

  private excite(): void {
    const m = this.computer.machine;
    if (!m) this.pendingInput = true;
    else {
      if (!this.moving || this.paused) this.computer.sampleClock();
      m.ss_site_input();
      // An event may also change the direction or lift pause before it
      // returns. Issue the first slot as soon as those writes are complete.
      if (!this.wakeId && this.running) this.wakeId = window.setTimeout(this.pump, 0);
    }
    this.requestFrame();
  }

  private respond(): void {
    if (this.hidden || this.machineHeld || this.paused || !this.running ||
        !this.computer.machine?.ss_site_lead()) return;
    // Commit contact immediately. The next display observes the new
    // state even if a clock or another input arrived in the same turn.
    this.advanceDue(false);
    this.requestFrame();
    this.resetDeadline();
  }

  private advanceDue(display=false,observe?:(fraction:number,pose:Float32Array)=>void): boolean {
    const m = this.computer.machine;
    if (!m || this.machineHeld) return false;
    m.ss_site_play(this.timeDirection, Number(this.paused));
    const stamp=performance.now();
    const plan=display?m.ss_site_display(stamp):m.ss_site_plan(stamp);
    for (let i=0; i<Math.abs(plan); ++i) {
      if (!this.computer.advance()) break;
      if (plan < 0) this.fluid.rewindSteps(1);
      else {
        const interior=observe && i+1===plan && m.ss_site_interior(stamp,this.displayInterval);
        this.fluid.stepForward(true,interior?observe:undefined);
      }
      const active=m.ss_site_commit(Number(plan > 0 && this.fluid.canSleep()));
      if(this.returning && plan<0 && this.fluid.simStep===this.lastTouch?.step){
        // Stop within the current batch, immediately before the input.
        this.paused=true;
        this.timeDirection=1;
        m.ss_site_play(1,1);
        this.emitSnapshot();
        break;
      }
      if(plan>0 && this.stopAtOriginal())break;
      if(!active)break;
    }
    return !!plan;
  }

  private loading=false;
  private admitted=false;

  // Back may detach the stage at any point while the program streams.
  // Loading, binding the material seed and admitting the first tick are
  // each single-use. A held stage still owns the pending first tick.
  private admitArrival(){
    const m=this.computer.machine;
    if(!m || this.disposed || !this.running || this.machineHeld || this.admitted)return;
    this.admitted=true;
    this.computer.sampleClock();
    if(this.pendingInput){
      this.pendingInput=false;
      m.ss_site_input();
    }
    this.resetDeadline();
    if(!this.paused && !this.moving)this.fluid.stepForward(true);
    this.requestFrame();
  }

  start(): void {
    if (this.running || this.disposed) return;
    this.running=true;
    this.samplingMotion=false;
    this.initRuntimeBus();
    this.requestFrame();
    if(this.admitted){this.resetDeadline();return;}
    if(this.loading){this.admitArrival();return;}
    this.loading=true;
    void this.computer.initCore().then(()=>{
      const m=this.computer.machine;
      if(!m || this.disposed)return;
      const words=window.__aquariusStage?.material??crypto.getRandomValues(new Uint32Array(this.fluid.count));
      this.fluid.bindMachine(m,this.computer.compiled,words);
      this.optics.machine=m as typeof this.optics.machine;
      this.admitArrival();
    }).catch(error=>{
      if(!this.disposed){this.loading=false;throw error;}
    });
  }

  stop(): void {
    this.finishPin();
    this.running = false;
    this.resetDeadline();
    if(this.rafId)this.cancelFrame();
  }

  dispose(): void {
    if (this.disposed) return;
    this.stop();
    this.disposed = true;
    document.removeEventListener("visibilitychange", this.onVisibility);
    window.removeEventListener("pagehide", this.onHide);
    window.removeEventListener("pageshow", this.onVisibility);
    this.unbindWaterPointerEvents();
    this.resizeObserver?.disconnect();
    this.resizeObserver = null;
    window.removeEventListener("resize", this.handleWindowResize);
    window.visualViewport?.removeEventListener("resize", this.handleWindowResize);
    window.visualViewport?.removeEventListener("scroll", this.handleWindowResize);
    this.endOfFrame?.port1.close();
    this.endOfFrame?.port2.close();
    for (const branchId of this.futureBranches.values()) {
      this.shellBinding?.rollbackBranch(branchId);
    }
    this.futureBranches.clear();
    this.shellBinding?.dispose();
    this.shellBinding = null;
    this.waterFeed = null;
    this.runtimeBus = null;
    this.optics.dispose();
    this.computer.dispose();
  }

  // Attached, the opportunity that draws also sizes the raster. Assigning
  // the canvas between opportunities clears the image the screen still shows.
  private waterRect():DOMRect {
    return this.display?.rect?.(this.waterCanvas) ?? this.waterCanvas.getBoundingClientRect();
  }
  private sized=false;
  private sizeDue=false;
  resize(): void {
    if(this.display && this.sized){this.sizeDue=true;this.requestFrame();return;}
    this.sizeFor(this.display?.read(this.waterCanvas));
  }
  private sizeFor(view?:StageView,area=view&&this.display?.project?.(this.waterCanvas,view)):void {
    this.sized=true;this.sizeDue=false;
    const rect = this.waterRect();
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

    const aspect = cssW / Math.max(1, cssH);
    const isPortrait = aspect < 0.85;
    if (!this.userOrbited) {
      this.yaw = isPortrait ? 0.33 : 0.31;
    }

    const w=area?.width??backingW,h=area?.height??backingH;
    if(this.waterCanvas.width!==w)this.waterCanvas.width=w;
    if(this.waterCanvas.height!==h)this.waterCanvas.height=h;
    if (this.runtimeBus && (changed || this.camW !== w || this.camH !== h)) {
      this.runtimeBus.liquidlight.ensureLattice(w, h);
      this.shellBinding?.setAperture({ x: 0, y: 0, width: w, height: h });
      this.updateCameraBasis(w, h);
    }

    if (changed) {
      this.computer.resize();
      this.requestFrame();
    }
  }

  async setComputerVisible(visible: boolean): Promise<void> {
    const stage = this.waterCanvas.parentElement;
    if (stage) {
      stage.dataset.computerOpen = visible ? "true" : "false";
    }
    await this.computer.setVisible(visible);
    this.resize();
    this.computer.noteInput();
    this.emitSnapshot();
  }

  async toggleComputerVisible(): Promise<boolean> {
    const next = !this.computer.visible;
    if(next)await this.computer.expand();
    await this.setComputerVisible(next);
    return next;
  }

  setContainer(kind: ContainerForm): ContainerForm {
    this.finishPin();
    if (this.machineHeld) return this.fluid.containerForm;
    this.pendingRewindSteps = 0;
    if (kind !== "open") {
      for (const branchId of this.futureBranches.values()) {
        this.shellBinding?.rollbackBranch(branchId);
      }
      this.futureBranches.clear();
    }
    this.excite();
    this.cancelComparison();
    if (kind==="open") this.optics.plate.prepareLiquid();
    const result = this.fluid.setContainer(kind);
    this.timeDirection = 1;
    this.paused = false;
    this.computer.noteInput();
    this.emitSnapshot();
    return result;
  }

  stepContainer(): ContainerForm {
    if(this.fluid.fragmentCount)return this.setContainer(this.fluid.containerForm);
    const curIdx = CONTAINER_PROFILES[this.fluid.containerForm].index;
    const nextForm = CONTAINER_ORDER[(curIdx + 1) % CONTAINER_ORDER.length];
    return this.setContainer(nextForm);
  }

  stepScale(): ScaleTierIndex {
    const next = ((this.scaleTier + 1) % SCALE_TIERS.length) as ScaleTierIndex;
    return this.setScaleTier(next);
  }

  setScaleTier(tier: ScaleTierIndex): ScaleTierIndex {
    this.finishPin();
    if (this.machineHeld) return this.scaleTier;
    this.excite();
    this.cancelComparison();
    this.scaleTier = tier;
    const spec = SCALE_TIERS[tier];
    this.fluid.setVolumeScale(spec.volumeScale,tier);
    // Execute a genuine O(1) Skilling 3D Hilbert probe at the new population ceiling (0 B growth)
    this.probeMolecule(spec.population - 1n);
    this.computer.noteInput();
    this.emitSnapshot();
    return this.scaleTier;
  }

  triggerPourImpulse(targetAngleRad?: number): void {
    if (this.machineHeld) return;
    this.pendingRewindSteps = 0;
    this.excite();
    this.timeDirection = 1;
    this.paused = false;
    this.optics.plate.prepareLiquid();
    this.cancelComparison();
    this.fluid.triggerPourImpulse(targetAngleRad);
    this.computer.noteInput();
    this.emitSnapshot();
  }

  triggerSplash(nx = 0.5, ny = 0.48, strength = 1.15): void {
    if (this.machineHeld) return;
    this.pendingRewindSteps = 0;
    this.excite();
    this.timeDirection = 1;
    this.paused = false;
    const picked=this.pointerId!==null && this.pointerMode==="shell_grab";
    this.cancelComparison();
    this.fluid.applySplashImpulse(nx,ny,strength,picked);
    this.computer.noteInput();
    this.emitSnapshot();
  }

  pinFuture():number {
    if (this.machineHeld || this.pointerId !== null) return 0;
    const ticket = this.fluid.pinFuture();
    if (ticket > 0 && this.shellBinding && !this.futureBranches.has(ticket)) {
      if (this.futureBranches.size >= 4) {
        const oldest = this.futureBranches.entries().next().value;
        if (oldest) {
          this.futureBranches.delete(oldest[0]);
          this.shellBinding.rollbackBranch(oldest[1]);
        }
      }
      const branchId = this.shellBinding.beginBranch();
      if (branchId > 0) this.futureBranches.set(ticket, branchId);
    }
    return ticket;
  }
  savedFuture(index=0):number {return this.fluid.savedFuture(index);}
  private cancelComparison(){
    this.returning=false;
    this.computer.machine?.ss_compare_start(0);
  }
  private stopAtOriginal():boolean {
    const m=this.computer.machine;
    if(!m?.ss_compare_due(this.fluid.simStep))return false;
    if(!m.ss_compare_end(this.fluid.pinFuture())){
      this.cancelComparison();
      return false;
    }
    this.setPaused(true);
    return true;
  }
  openFuture(ticket:number):boolean {
    if(this.machineHeld || this.pointerId!==null || !this.fluid.openFuture(ticket))return false;
    this.pendingRewindSteps = 0;
    const branchId = this.futureBranches.get(ticket);
    if (branchId !== undefined) {
      this.futureBranches.delete(ticket);
      this.shellBinding?.commitBranch(branchId);
    }
    this.lastTouch=this.fluid.lastMark();
    this.returning=false;
    this.timeDirection=1;
    this.computer.noteInput();
    this.setPaused(true);
    return true;
  }
  compare(side:1|-1):boolean {
    if(!this.paused)return false;
    const id=this.computer.machine?.ss_compare_side(side,this.fluid.simStep)>>>0;
    return !!id && this.openFuture(id);
  }
  returnToTouch(): boolean {
    const p=this.lastTouch;
    if(this.machineHeld || this.pointerId!==null || !p || this.fluid.simStep<=p.step ||
       !this.fluid.hasTouch(p.step,p.token))return false;
    const id=this.pinFuture();
    if(!id)return false;
    this.setTimeDirection(-1);
    this.computer.machine!.ss_compare_start(id);
    this.returning=true;
    return true;
  }

  toggleRewind(): TimeDirection {
    if(this.returnPoint || (this.paused && this.computer.machine?.ss_compare_side(0,this.fluid.simStep))){
      this.cancelComparison();
      this.returning=false;
      this.excite();
      this.setPaused(false);
      this.computer.noteInput();
      return this.timeDirection;
    }
    const next: TimeDirection = this.timeDirection === 1 ? -1 : 1;
    return this.setTimeDirection(next);
  }

  setTimeDirection(dir: TimeDirection): TimeDirection {
    this.finishPin();
    if (dir === 1) this.pendingRewindSteps = 0;
    this.excite();
    this.returning=false;
    this.cancelComparison();
    this.timeDirection = dir;
    if (dir === -1) {
      this.paused = false;
      this.fluid.wake(1.0);
    }
    this.computer.noteInput();
    this.emitSnapshot();
    return this.timeDirection;
  }

  rewindSteps(steps = 1): boolean {
    if (this.machineHeld) return false;
    this.excite();
    this.cancelComparison();
    const ok = this.fluid.rewindSteps(steps);
    if (ok) {
      if (!this.inShellRewind && this.shellBinding) {
        this.inShellRewind = true;
        try {
          this.shellBinding.rewind(1);
        } finally {
          this.inShellRewind = false;
        }
      }
      this.computer.noteInput();
      this.emitSnapshot();
    }
    return ok;
  }

  togglePause(): boolean {
    this.finishPin();
    return this.setPaused(!this.paused);
  }

  setPaused(paused: boolean): boolean {
    if (this.paused && !paused) this.computer.sampleClock();
    this.paused = paused;
    if(!paused && this.timeDirection===1)this.returning=false;
    this.resetDeadline();
    this.emitSnapshot();
    return this.paused;
  }

  setComputerCameraPreset(preset: ComputerCameraPreset): void {
    this.computer.setCameraPreset(preset);
  }

  probeMolecule(id: bigint, substep=0): ProbedMolecule | null {
    const f=this.fluid,contact=f.materialContact(id,substep);
    if(!contact)return null;
    const point=probeMoleculeO1(id,f.scaleIndex,f.px,f.py,f.pz,f.parcelSpacing,f.volumeScale,contact.offset2);
    if(point) return {...point,contact,
      parcelViscousHeatJ:f.viscousHeat[point.cell]};
    return null;
  }

  setContact(id:bigint, displacement:number, order=0):boolean {
    const changed=this.changeContact(id,displacement,order);
    if(changed)this.cancelComparison();
    return changed;
  }
  private changeContact(id:bigint,displacement:number,order:number,depth=1):boolean {
    if(this.machineHeld)return false;
    const changed=order===0 ? this.fluid.setContact(id,displacement) :
      this.fluid.setStrip(id,order,displacement,depth);
    if(!changed)return false;
    this.excite();
    this.timeDirection=1;
    this.computer.noteInput();
    this.emitSnapshot();
    return true;
  }

  surfaceProbe(parcel:number):ProbedMolecule|null {
    const id=this.fluid.surfaceAddress(parcel);
    return id===null ? null : this.probeMolecule(id);
  }

  readRod(id: bigint, layer?: bigint) { return this.fluid.readRod(id, layer); }

  stateDigest(): string {
    return this.fluid.stateDigest();
  }

  stepExact(n: number): void {
    if (this.machineHeld) return;
    this.pendingRewindSteps = 0;
    this.excite();
    this.cancelComparison();
    this.fluid.stepExact(n);
    this.emitSnapshot();
  }

  waitForOpticsReady(timeoutMs = 10000): Promise<boolean> {
    return this.optics.waitForFrame(timeoutMs);
  }

  getDockSnapshot(): WaterDockSnapshot {
    return {...this.dockReading()};
  }

  // The UI reads the integral only while displaying the instrument.
  // Public snapshots still capture the number at their exact tick.
  private dockReading(): WaterDockSnapshot {
    const fluid=this.fluid;
    this.scaleTier=this.fluid.scaleIndex;
    const scale = SCALE_TIERS[this.scaleTier];
    const ring=this.pin ? null : this.returnPoint;
    return {
      scaleTier: this.scaleTier,
      scaleLabel: scale.label,
      fps: Number(this.measuredFps.toFixed(1)),
      workMs: Number(this.measuredWorkMs.toFixed(2)),
      simStep: this.fluid.simStep,
      timeDirection: this.timeDirection,
      paused: this.paused,
      containerForm: this.fluid.containerForm,
      computerVisible: this.computer.visible,
      opticsPlateWidth: this.waterCanvas.width,
      opticsPlateHeight: this.waterCanvas.height,
      fragments: this.fluid.shardCount,
      parcelInteractions: this.fluid.interactions,
      get viscousHeatJ(){return fluid.viscousHeatJ},
      pooledFraction: this.optics.plate.available ? this.optics.plate.pooled/this.fluid.count : 0,
      parcelCount: this.fluid.count,
      contactBytes: this.fluid.contactBytes,
      returnPoint: ring ? {x:ring.x,y:ring.y,steps:ring.steps} : null,
      comparison: this.paused ? this.computer.machine?.ss_compare_side(0,this.fluid.simStep)??0 : 0,
      canReturn: !!this.lastTouch && this.fluid.simStep>this.lastTouch.step &&
        this.fluid.hasTouch(this.lastTouch.step,this.lastTouch.token),
      heldContact: this.pin ? {upper:this.fluid.contactFace(this.pin.source,true)===this.pin.source,folds:this.pin.folds,id:this.pin.id,shift:this.pin.shift,steps:this.pin.steps,sector:this.pin.sector} : null,
    };
  }

  getSnapshot(): WaterComputerSnapshot {
    if (this.running && (!this.moving || this.paused)) this.computer.sampleClock();
    const dock = this.getDockSnapshot();
    const scale = SCALE_TIERS[dock.scaleTier];
    const prof = this.fluid.profile;
    const workingSlabBytes =
      this.fluid.workingSlabBytes +
      this.optics.uniformBytes +
      this.computer.workingSlabBytes;
    const { spilledParcels, airborneParcels } = this.fluid.getParcelCounts();
    return {
      ...dock,
      volumeScale: scale.volumeScale,
      addressablePopulation: scale.population,
      workingSlabBytes,
      workingSlabKb: Number((workingSlabBytes / 1024).toFixed(1)),
      containerIndex: prof.index,
      pourActive: this.fluid.pourActive,
      computerBackend: this.computer.backend,
      computerTicks: this.computer.ticks,
      droppedTicks: this.droppedTicksVal,
      ...this.computer.snapshot(),
      stateMutationSeq: this.computer.stateMutationSeq,
      opticsBackend: this.optics.backend,
      opticsStage: this.optics.presentedStage,
      opticsFramesRendered: this.optics.framesRendered,
      opticsWorkersReady: this.optics.workersReady,
      sharedSlabActive: this.optics.sharedSlabActive,
      isSettled: this.fluid.isCalm(),
      impactSpeed: this.fluid.impactSpeed,
      tiltRad: this.fluid.angle,
      liftY: this.fluid.liftY,
      shellX: this.fluid.x,
      shellZ: this.fluid.z,
      historyBytes: this.fluid.historyBytes,
      rodStep: this.fluid.rodStep,
      machineBytes: this.fluid.nativeBytes,
      airborneParcels,
      spilledParcels,
      rewindDepth: this.fluid.rewindDepth,
      rewindCapacity: this.fluid.rewindCapacity,
      yaw: this.yaw,
      pitch: this.pitch,
      zoom: this.framingZoom,
    };
  }

  private emitSnapshot(): void {
    this.requestFrame();
    const dock = this.dockReading();
    this.syncShellFallback(dock);
    this.onDock?.(dock);
    this.onSnapshot?.(this.getSnapshot());
  }

  // Once the first finger owns a packet, a second finger can select
  // the other side without changing displacement, depth or time.
  private selectFace(upper:boolean):void {
    if(this.pin)this.selectMaterial(this.fluid.contactFace(this.pin.source,upper));
  }
  private selectMaterial(source:bigint|null):void {
    const p=this.pin;
    if(!p || source===null || source===p.source)return;
    const target=p.folds ? this.fluid.contactTree(source,p.folds) :
      p.steps ? this.fluid.contactCrossing(source,p.steps) : null;
    if((p.folds || p.steps) && (!target || target.steps!==p.steps))return;
    p.source=source;
    p.id=target?.id??source;
    p.sector=target?.sector??0;
    this.emitSnapshot();
  }

  private readonly onPointerDown = (e: PointerEvent): void => {
    const rect = this.waterRect();
    if (this.pin) {
      if(e.pointerId!==this.pointerId && !this.heightDrag){
        const before=this.pin.source;
        if(e.clientY!==this.pointerDownY)this.selectFace(e.clientY<this.pointerDownY);
        this.heightDrag={id:e.pointerId,y:e.clientY,source:this.pin.source,before};
        if(e.isTrusted)this.waterCanvas.setPointerCapture(e.pointerId);
      }
      return;
    }
    if (this.pointerId !== null) {
      if (!this.pivot && !this.machineHeld && this.pointerMode==="shell_grab" && e.pointerId!==this.pointerId) {
        const x=e.clientX-rect.left, y=e.clientY-rect.top;
        this.pivot = {id:e.pointerId,x,y,angle:Math.atan2(y-this.pointerLastY*rect.height,x-this.pointerLastX*rect.width)};
        this.pointerMovedPx = Math.max(3,this.pointerMovedPx);
        if(e.isTrusted) this.waterCanvas.setPointerCapture(e.pointerId);
      }
      return;
    }
    this.turn = this.turnBias = 0;
    const nx = (e.clientX-rect.left)/rect.width, ny = (e.clientY-rect.top)/rect.height;
    this.pointerId = e.pointerId;
    this.pointerLastX = nx;
    this.pointerLastY = ny;
    this.pointerDownX = e.clientX;
    this.pointerDownY = e.clientY;
    this.pointerDownMs = performance.now();
    this.pointerMovedPx = 0;
    this.pointerMode = !this.machineHeld && !e.shiftKey && e.button===0 &&
      this.fluid.grab(nx,ny,rect.width/rect.height,this.yaw,this.pitch,this.framingZoom)
      ? "shell_grab" : "orbit";
    if(e.button===0 && !e.shiftKey && !this.machineHeld && !this.fluid.fragmentCount &&
        (this.pointerMode==="shell_grab" || !this.fluid.shellVisible || this.nearRing()))
      this.pinTimer=window.setTimeout(this.pickOne,380);
    if (this.waterCanvas.hasPointerCapture(e.pointerId) || !e.isTrusted) return;
    this.waterCanvas.setPointerCapture(e.pointerId);
  };

  private readonly onPointerMove = (e: PointerEvent): void => {
    if (this.pin && this.heightDrag?.id===e.pointerId){
      const {source,y}=this.heightDrag;
      this.selectMaterial(this.fluid.contactHeight(source,(y-e.clientY)/128));
      return;
    }
    if (this.pin && this.pointerId===e.pointerId) {
      const dx=e.clientX-this.pointerDownX;
      const shift=Math.max(-63, Math.min(63,this.pin.initial+Math.round(dx)));
      const pin=this.pin,dy=Math.round(this.pointerDownY-e.clientY);
      const travel=Math.sign(dy)*Math.max(0,Math.abs(dy)-10);
      const coordinate=travel+(pin.startFolds ? -3*pin.startFolds : pin.crossing);
      const tree=coordinate<0 ? this.fluid.contactTree(pin.source,Math.ceil(-coordinate/3)) : null;
      const steps=tree?.steps??Math.max(0,coordinate),folds=tree?.folds??0;
      if(steps===pin.steps && shift===pin.shift && folds===pin.folds)return;
      if(steps!==pin.steps || folds!==pin.folds){
        const crossing=tree??(steps ? this.fluid.contactCrossing(pin.source,steps) : null);
        pin.id=crossing?.id ?? pin.source;
        pin.steps=crossing?.steps ?? 0;
        pin.sector=crossing?.sector ?? 0;
        pin.folds=folds;
      }
      pin.shift=shift;
      this.emitSnapshot();
      return;
    }
    const second = e.pointerId === this.pivot?.id;
    if (e.pointerId !== this.pointerId && !second) return;
    const rect = this.waterRect();
    const nx = second ? this.pointerLastX : (e.clientX-rect.left)/rect.width;
    const ny = second ? this.pointerLastY : (e.clientY-rect.top)/rect.height;
    const x = nx*rect.width+rect.left-this.pointerDownX, y = ny*rect.height+rect.top-this.pointerDownY;
    if (second && this.pivot) {
      this.pivot.x=e.clientX-rect.left;
      this.pivot.y=e.clientY-rect.top;
    }
    this.pointerMovedPx = Math.max(this.pointerMovedPx,Math.hypot(x,y));
    if (this.pointerMovedPx < 3) return;
    if (this.pointerMode === "shell_grab") {
      if (this.machineHeld) return;
      this.excite();
      this.timeDirection = 1;
      this.paused = false;
      this.cancelComparison();
      this.fluid.setTouchActive(true);
      // A shallow response near upright leaves room to balance at the lip.
      // An absolute stroke can turn the same glass almost upside down.
      if (this.pivot) {
        const dx=this.pivot.x-nx*rect.width, dy=this.pivot.y-ny*rect.height;
        const a=Math.atan2(dy,dx), da=a-this.pivot.angle;
        if(dx*dx+dy*dy>64) this.turn+=Math.atan2(Math.sin(da),Math.cos(da));
        this.pivot.angle=a;
      } else this.turn = this.turnBias + this.stroke(x,rect);
      this.fluid.drag(nx,ny,this.turn);
      this.respond();
      if (Math.abs(this.turn)>.08 || this.fluid.liftTarget>.08) this.optics.plate.prepareLiquid();
    } else {
      this.requestFrame();
      this.userOrbited = true;
      this.yaw -= (nx-this.pointerLastX)*3.4;
      this.pitch = Math.max(-.35,Math.min(1.22,this.pitch+(ny-this.pointerLastY)*2.6));
    }
    this.pointerLastX = nx;
    this.pointerLastY = ny;
  };

  private readonly onPointerUp = (e: PointerEvent): void => {
    if(e.pointerId===this.heightDrag?.id){
      if(e.type==="pointercancel")this.selectMaterial(this.heightDrag.before);
      this.heightDrag=null;
      return;
    }
    if (e.pointerId === this.pivot?.id) {
      const rect=this.waterRect();
      this.turnBias=this.turn-this.stroke(this.pointerLastX*rect.width+rect.left-this.pointerDownX,rect);
      this.pivot=null;
      return;
    }
    if (e.pointerId !== this.pointerId) return;
    const held=!!this.pin;
    this.finishPin(e.type==="pointerup");
    if (held) return;
    this.pivot=null;
    const tap = e.type === "pointerup" && this.pointerMovedPx < 3 &&
      Math.hypot(e.clientX-this.pointerDownX,e.clientY-this.pointerDownY)<3 &&
      performance.now()-this.pointerDownMs < 280;
    if (this.pointerMode === "shell_grab" && this.pointerMovedPx>=3) this.fluid.release();
    if (tap && this.fluid.fragmentCount) this.setContainer(this.fluid.containerForm);
    else if (tap && (this.pointerMode==="shell_grab" || !this.fluid.shellVisible))
      this.triggerSplash(this.pointerLastX,this.pointerLastY,.55);
    if (tap) this.respond();
    this.pointerId = null;
    this.pointerMode = "none";
  };

  private readonly onWheel = (e: WheelEvent): void => {
    /* simultaneous split view keeps water viewport interactive */
    e.preventDefault();
    this.requestFrame();
    if (this.pin && !e.ctrlKey && !e.metaKey) {
      if(e.shiftKey && this.scaleTier>=2){
        this.selectMaterial(this.fluid.contactHeight(this.pin.source,-(e.deltaY||e.deltaX)/128));
      }else if(e.deltaY)this.selectFace(e.deltaY<0);
      return;
    }
    if (e.ctrlKey || e.metaKey) {
      this.manualZoom = Math.max(0.55, Math.min(2.2, this.zoom * Math.exp(-e.deltaY * 0.0014)));
    } else if (e.deltaY < 0) {
      if (!this.machineHeld) {
        const steps = Math.max(1, Math.min(6, Math.round(Math.abs(e.deltaY) / 28)));
        this.pendingRewindSteps += steps;
        this.cancelComparison();
        this.excite();
      }
    } else {
      this.timeDirection = 1;
      this.manualZoom = Math.max(0.55, Math.min(2.2, this.zoom * Math.exp(-e.deltaY * 0.0007)));
    }
  };

  private readonly onContextMenu = (e: MouseEvent): void => {
    e.preventDefault();
  };

  private bindWaterPointerEvents(): void {
    this.waterCanvas.addEventListener("pointerdown", this.onPointerDown);
    window.addEventListener("pointermove", this.onPointerMove, { passive: true });
    window.addEventListener("pointerup", this.onPointerUp, { passive: true });
    this.waterCanvas.addEventListener("lostpointercapture", this.onPointerUp);
    window.addEventListener("pointercancel", this.onPointerUp, { passive: true });
    this.waterCanvas.addEventListener("wheel", this.onWheel, { passive: false });
    this.waterCanvas.addEventListener("contextmenu", this.onContextMenu);
  }

  private unbindWaterPointerEvents(): void {
    this.waterCanvas.removeEventListener("pointerdown", this.onPointerDown);
    window.removeEventListener("pointermove", this.onPointerMove);
    window.removeEventListener("pointerup", this.onPointerUp);
    this.waterCanvas.removeEventListener("lostpointercapture", this.onPointerUp);
    window.removeEventListener("pointercancel", this.onPointerUp);
    this.waterCanvas.removeEventListener("wheel", this.onWheel);
    this.waterCanvas.removeEventListener("contextmenu", this.onContextMenu);
  }

  private readonly frameLoop = (nowMs: number,view?:StageView): void => {
    this.rafId = 0;
    if (!this.running || this.disposed || this.hidden) return;
    const began=performance.now();
    const area=view&&this.display?.project?.(this.waterCanvas,view);
    if(view){
      if(this.sizeDue || this.backingW!==view.width || this.backingH!==view.height || this.dpr!==view.dpr ||
        (area&&(this.waterCanvas.width!==area.width||this.waterCanvas.height!==area.height)))this.sizeFor(view,area);
    }else if(this.dpr!==(window.devicePixelRatio||1))this.resize();
    this.optics.plate.observe(view,area);
    if (this.pendingRewindSteps > 0 && !this.machineHeld && this.computer.machine) {
      const steps = this.pendingRewindSteps;
      this.pendingRewindSteps = 0;
      this.rewindSteps(steps);
    }

    if (!this.moving || this.paused) this.computer.sampleClock();
    this.computer.present();
    // After a parked interval, start the count at the first motion
    // opportunity. A slow callback during motion still counts in full.
    const moving=this.moving && !this.paused && !this.machineHeld && !this.apertureHeld;
    if (!moving || !this.samplingMotion) {
      this.samplingMotion=moving;
      this.lastRendered=this.optics.framesRendered;
      this.lastFrameMs=nowMs;
      this.measuredFps=0;
      this.measuredWorkMs=this.workSum=this.workFrames=0;
    } else if (nowMs - this.lastFrameMs >= 500) {
      const frames = this.optics.framesRendered;
      this.measuredFps = 1000 * (frames - this.lastRendered) / (nowMs - this.lastFrameMs);
      this.measuredWorkMs = this.workFrames ? this.workSum / this.workFrames : 0;
      this.workSum = this.workFrames = 0;
      this.lastFrameMs = nowMs;
      this.lastRendered = frames;
    }
    // An observation can consume the prepared endpoint or open the
    // next solve. Use the interval delivered to this very aperture.
    this.displayInterval=view?.interval??(this.previousDisplay?nowMs-this.previousDisplay:0);
    this.previousDisplay=nowMs;
    let exposed=false;
    if(!this.endpointDue && moving && this.lastDisplayStep===this.fluid.simStep){
      const observe=this.optics.plate.available ? (fraction:number,pose:Float32Array)=>{
        exposed=this.presentWater(fraction,pose);
      } : undefined;
      this.advanceDue(true,observe);
    }
    this.endpointDue=exposed;
    const ready=exposed || this.presentWater();
    this.lastDisplayStep=this.fluid.simStep;
    if (moving) {
      this.workSum+=performance.now()-began;
      this.workFrames++;
    }
    if (exposed || !ready || (!this.apertureHeld && this.moving && !this.paused && !this.machineHeld) || this.computer.visible) {
      this.requestFrame();
    } else {
      this.samplingMotion=false;
      this.measuredFps=0;
    }
    if(this.moving && !this.paused && !this.machineHeld && !this.apertureHeld){
      if(!this.endOfFrame){
        this.endOfFrame=new MessageChannel();
        this.endOfFrame.port1.onmessage=this.afterPaint;
      }
      this.endOfFrame.port2.postMessage(0);
    }
  };

  private get framingZoom(): number {return this.zoomAt(this.fluid.angle);}
  private zoomAt(angle:number): number {
    const narrow=Math.max(0,Math.min(1,(.84-this.cssW/this.cssH)/.38));
    if (this.fluid.containerForm === "open") {
      // A uniform disk has <r²> = R² / 2. Follow the mass, so a single
      // droplet cannot drag the camera away from the moving front.
      // Depending only on this pose makes a reverse pass retrace it.
      const spread=this.fluid.radialSpread;
      const aspect = this.cssW / this.cssH;
      const span = 3.15 * .55 * Math.min(.82,aspect);
      return this.zoom / Math.hypot(1, 1.08*spread/span);
    }
    return this.zoom*(1-.31*narrow*Math.sin(angle)**2);
  }

  private presentWater(fraction=0,pose?:Float32Array): boolean {
    if (this.apertureHeld || !this.computer.machine) return true;
    let ready: boolean;

    // 3. Keep glass optics continuously live alongside the 3D computer (simultaneous dual-aperture)
    {
      const isRest = !this.moving || this.paused || this.machineHeld;
      ready = this.optics.renderOrBlit(this.waterCtx, this.backingW, this.backingH, {
        cssWidth: this.cssW,
        cssHeight: this.cssH,
        dpr: this.dpr,
        branch: this.fluid.observationBranch,
        simStep: this.fluid.simStep+fraction,
        time: this.fluid.simTime+fraction/60,
        yaw: this.yaw,
        pitch: this.pitch,
        zoom: this.zoomAt(pose?.[0]??this.fluid.angle),
        count: this.fluid.count,
        parcelSpacing: this.fluid.parcelSpacing,
        profile: this.fluid.profile,
        shellAngle: pose?.[0]??this.fluid.angle,
        shellLiftY: pose?.[2]??this.fluid.liftY,
        shellX: pose?.[1]??this.fluid.x,
        shellZ: pose?.[3]??this.fluid.z,
        px: this.fluid.px,
        py: this.fluid.py,
        pz: this.fluid.pz,
        vx: this.fluid.vx,
        vy: this.fluid.vy,
        vz: this.fluid.vz,
        isRest,
      });

    }

    if(pose)return ready;
    if (this.runtimeBus) {
      const isRest = !this.moving || this.paused || this.machineHeld;
      const stepped = this.fluid.simStep !== this.lastFeedStep;
      if (!isRest) {
        if (stepped) {
          this.updateCameraBasis(
            Math.max(1, this.waterCanvas.width || this.backingW),
            Math.max(1, this.waterCanvas.height || this.backingH),
          );
          this.waterFeed?.update({
            px: this.fluid.px,
            py: this.fluid.py,
            pz: this.fluid.pz,
            n3a: this.fluid.n3a,
          });
          this.lastFeedStep = this.fluid.simStep;
          this.liquidlightSettled = false;
        }
        this.runtimeBus.liquidlight.stepFrame(stepped ? 1 : 0);
      } else if (!this.liquidlightSettled) {
        for (let k = 0; k < 4 && this.runtimeBus.liquidlight.stats().sleepRatio < 1; k++) {
          this.runtimeBus.liquidlight.stepFrame(0);
        }
        this.liquidlightSettled = true;
      }
    }
    const dock = this.dockReading();
    this.syncShellFallback(dock);
    this.onDock?.(dock);
    this.onSnapshot?.(this.getSnapshot());
    return ready && (this.optics.plate.available || this.optics.presentedStage === 2);
  }
}
