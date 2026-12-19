// Present native glass and water optics at the device pixel dimensions.
// Allocate SIMD strip workers on demand when hardware presentation is unavailable.

import { loadProgram } from "./loadProgram";
import { NativePlate, type PlateMachine } from "./nativePlate";
import { WATER_PARCEL_COUNT, type ContainerProfile } from "./fluidKernel";

export type OpticsBackendKind = "wasm-simd" | "fallback" | "booting";

const OPTICS_MAX_PARCELS = WATER_PARCEL_COUNT;
const OPTICS_PIPELINE_DEPTH = 2;
const UNIFORM_SLOTS = 64;

const DIRTY_NONE = 0;
const DIRTY_UNIFORMS = 1;
const DIRTY_ENTITIES = 2;
const DIRTY_ALL = 15;

export interface Mode1OpticsFrameInput {
  readonly cssWidth: number;
  readonly cssHeight: number;
  readonly dpr: number;
  readonly branch?: number;
  readonly simStep: number;
  readonly time: number;
  readonly yaw: number;
  readonly pitch: number;
  readonly zoom: number;
  readonly count: number;
  readonly parcelSpacing: number;
  readonly profile: ContainerProfile;
  readonly shellAngle: number;
  readonly shellX: number;
  readonly shellZ: number;
  readonly shellLiftY: number;
  readonly px: Float32Array;
  readonly py: Float32Array;
  readonly pz: Float32Array;
  readonly vx: Float32Array;
  readonly vy: Float32Array;
  readonly vz: Float32Array;
  readonly isRest: boolean; // settled OR paused -> refines to exact native Retina plate
}

interface SceneFingerprint {
  readonly uniformsHash: number;
  readonly entitiesHash: number;
  readonly entitiesLen: number;
}

interface LaneMessage {
  readonly type: string;
  readonly frameId?: number;
  readonly workerId?: number;
  readonly y0?: number;
  readonly y1?: number;
  readonly width?: number;
  readonly void?: boolean;
  readonly stale?: boolean;
  readonly shared?: boolean;
  readonly prepareMs?: number;
  readonly byteLength?: number;
  readonly buffer?: ArrayBuffer;
}

function hashU32Slice(u32: Uint32Array, len: number): number {
  let h = 2166136261 >>> 0;
  for (let i = 0; i < len; i++) {
    h ^= u32[i];
    h = Math.imul(h, 16777619) >>> 0;
  }
  return h >>> 0;
}

export function supportsSharedOpticsSlab(): boolean {
  return (
    typeof SharedArrayBuffer !== "undefined" &&
    Boolean((globalThis as { crossOriginIsolated?: boolean }).crossOriginIsolated === true)
  );
}

function planOpticsBands(height: number, laneCount = 6): { rows: number; bands: Array<[number, number]> } {
  const h = Math.max(1, Math.floor(height));
  const targetBands = Math.max(2, Math.min(16, laneCount * 2));
  const rows = Math.max(16, Math.ceil(h / targetBands));
  const bands: Array<[number, number]> = [];
  for (let y = 0; y < h; y += rows) bands.push([y, Math.min(h, y + rows)]);
  const mid = h * 0.52;
  bands.sort((a, b) => Math.abs((a[0] + a[1]) * 0.5 - mid) - Math.abs((b[0] + b[1]) * 0.5 - mid));
  return { rows, bands };
}

class OpticsTransferRing {
  private readonly pools: ArrayBuffer[][] = [];
  private readonly maxPerLane: number;

  constructor(maxPerLane = OPTICS_PIPELINE_DEPTH + 2) {
    this.maxPerLane = Math.max(1, maxPerLane);
  }

  ensureLanes(n: number): void {
    while (this.pools.length < n) this.pools.push([]);
  }

  returnBuffer(lane: number, buf: ArrayBuffer | undefined): void {
    if (!buf || buf.byteLength <= 0 || lane < 0 || lane >= this.pools.length) return;
    const q = this.pools[lane];
    if (q.length >= this.maxPerLane) {
      let minIdx = 0;
      for (let i = 1; i < q.length; i++) {
        if (q[i].byteLength < q[minIdx].byteLength) minIdx = i;
      }
      if (q[minIdx].byteLength >= buf.byteLength) return;
      q[minIdx] = buf;
      return;
    }
    q.push(buf);
  }

  takeForLane(lane: number): ArrayBuffer | undefined {
    if (lane < 0 || lane >= this.pools.length) return undefined;
    const q = this.pools[lane];
    return q.length > 0 ? q.pop() : undefined;
  }

  clear(): void {
    for (const q of this.pools) q.length = 0;
  }
}

export class SoftspaceOpticsPool {
  private workers: Worker[] = [];
  private readyCount = 0;
  private initialized = false;
  private failed = false;
  private disposed = false;

  // Offscreen double-buffered plate canvas (zero flicker)
  private presentCanvas: HTMLCanvasElement | null = null;
  private presentCtx: CanvasRenderingContext2D | null = null;
  private presentW = 0;
  private presentH = 0;
  private hasCompletedFrame = false;
  private completedFrames = 0;
  private presentedStageVal: 0 | 1 | 2 = 0;
  private presentedSceneGen = -1;

  // In-flight frame assembly state
  private frameSeq = 0;
  private activeFrameId = 0;
  private activeW = 0;
  private activeH = 0;
  private activeStage: 0 | 1 | 2 = 0;
  private activeSceneGen = -1;
  private activeUsesShared = false;
  private frameInFlight = false;
  private bandQueue: Array<[number, number]> = [];
  private bandCursor = 0;
  private bandsDone = 0;
  private assembleImg: ImageData | null = null;
  private assemble32: Uint32Array | null = null;
  private sharedRgba: SharedArrayBuffer | null = null;
  private sharedRgbaView: Uint8ClampedArray | null = null;
  private sharedRgba32: Uint32Array | null = null;
  private readonly transferRing = new OpticsTransferRing();

  // Progressive settle + Merlin dirtyMask / sceneGen tracking
  private lastContentKey = "";
  readonly plate = new NativePlate();
  machine: (PlateMachine & { ss_opt_uniforms_ptr(): number }) | null = null;
  private lastFingerprint: SceneFingerprint | null = null;
  private sceneGen = 0;
  private lastDispatchedW = 0;
  private lastDispatchedH = 0;

  // Reusable flat zero-allocation slabs
  readonly uniforms = new Float32Array(UNIFORM_SLOTS);
  private readonly entities = new Float32Array(OPTICS_MAX_PARCELS * 6);

  // Ready notification waiters
  private readyWaiters: Array<(ok: boolean) => void> = [];

  private startingFallback = false;

  get uniformBytes(): number {
    return this.uniforms.byteLength;
  }

  get backend(): OpticsBackendKind {
    if (this.isWasmReady) return "wasm-simd";
    if (this.failed) return "fallback";
    return "booting";
  }

  get isWasmReady(): boolean {
    if (this.machine && this.plate.available) return true;
    return this.initialized && this.readyCount > 0 && this.readyCount === this.workers.length && !this.failed;
  }

  get workersReady(): number {
    return this.readyCount;
  }

  get sharedSlabActive(): boolean {
    return supportsSharedOpticsSlab();
  }

  get presentedStage(): 0 | 1 | 2 {
    return this.presentedStageVal;
  }

  get plateWidth(): number {
    return this.presentW;
  }

  get plateHeight(): number {
    return this.presentH;
  }

  get framesRendered(): number {
    return this.completedFrames;
  }

  waitForFrame(timeoutMs = 10000): Promise<boolean> {
    if (this.hasCompletedFrame && this.presentedStageVal === 2) {
      return Promise.resolve(true);
    }
    return new Promise<boolean>((resolve) => {
      let done = false;
      const finish = (ok: boolean): void => {
        if (done) return;
        done = true;
        resolve(ok);
      };
      this.readyWaiters.push(finish);
      window.setTimeout(() => finish(this.hasCompletedFrame), timeoutMs);
    });
  }

  private notifyWaiters(): void {
    if (!this.hasCompletedFrame || this.presentedStageVal < 2 || this.readyWaiters.length === 0) return;
    const list = this.readyWaiters;
    this.readyWaiters = [];
    for (const fn of list) fn(true);
  }

  private async boot(): Promise<void> {
    try {
      const base = typeof document !== "undefined" ? document.baseURI : window.location.href;
      const wasmUrl = new URL(import.meta.env.VITE_OPTICS_URL, base).href;
      const workerUrl = new URL("space/softspace-optics-worker.js", base).href;
      const resp = await loadProgram(wasmUrl, new URL("space/softspace_optics.wasm", base).href,
        import.meta.env.VITE_OPTICS_SRI);
      const bytes = await resp.arrayBuffer();
      const mod = await WebAssembly.compile(bytes);
      if (this.disposed) return;

      const cores = typeof navigator !== "undefined" && navigator.hardwareConcurrency ? navigator.hardwareConcurrency : 4;
      const numWorkers = Math.max(2, Math.min(6, cores >= 8 ? 6 : cores >= 4 ? 4 : 2));
      this.transferRing.ensureLanes(numWorkers);

      for (let i = 0; i < numWorkers; i++) {
        const w = new Worker(window.__aquariusStage?.worker?.(workerUrl)??workerUrl);
        w.onmessage = (ev) => this.handleWorkerMessage(ev.data as LaneMessage);
        w.onerror = () => {
          this.failed = true;
        };
        w.postMessage({ type: "init", workerId: i, module: mod });
        this.workers.push(w);
      }
      this.initialized = true;
    } catch {
      this.failed = true;
    }
  }

  private ensureSharedSlab(byteLength: number): SharedArrayBuffer | null {
    if (!supportsSharedOpticsSlab() || byteLength <= 0) return null;
    if (!this.sharedRgba || this.sharedRgba.byteLength < byteLength) {
      this.sharedRgba = new SharedArrayBuffer(byteLength);
      this.sharedRgbaView = new Uint8ClampedArray(this.sharedRgba);
      this.sharedRgba32 = new Uint32Array(this.sharedRgba);
    }
    return this.sharedRgba;
  }

  private ensurePresentCanvas(w: number, h: number): boolean {
    if (typeof document === "undefined") return false;
    if (!this.presentCanvas) {
      this.presentCanvas = document.createElement("canvas");
      this.presentCtx = this.presentCanvas.getContext("2d", { alpha: false });
    }
    if (!this.presentCanvas || !this.presentCtx) return false;
    if (this.presentW !== w || this.presentH !== h) {
      this.presentCanvas.width = w;
      this.presentCanvas.height = h;
      this.presentW = w;
      this.presentH = h;
    }
    return true;
  }

  private handOutBand(lane: number): void {
    if (this.bandCursor >= this.bandQueue.length) return;
    const [y0, y1] = this.bandQueue[this.bandCursor++];
    const recycleBuffer = this.activeUsesShared ? undefined : this.transferRing.takeForLane(lane);
    if (recycleBuffer) {
      this.workers[lane].postMessage(
        { type: "band", frameId: this.activeFrameId, y0, y1, recycleBuffer },
        [recycleBuffer],
      );
    } else {
      this.workers[lane].postMessage({ type: "band", frameId: this.activeFrameId, y0, y1 });
    }
  }

  private handleWorkerMessage(msg: LaneMessage): void {
    if (!msg) return;
    if (msg.type === "ready") {
      this.readyCount++;
      return;
    }
    if (msg.type === "error") {
      this.failed = true;
      return;
    }
    const lane = typeof msg.workerId === "number" ? msg.workerId : -1;
    if (msg.frameId !== this.activeFrameId || !this.frameInFlight) {
      if (msg.buffer && lane >= 0) this.transferRing.returnBuffer(lane, msg.buffer);
      return;
    }
    if (msg.type === "prepared") return;
    if (msg.type !== "strip" || msg.stale || !this.assembleImg || !this.assemble32) {
      if (msg.buffer && lane >= 0) this.transferRing.returnBuffer(lane, msg.buffer);
      return;
    }

    const y0 = msg.y0 ?? 0;
    const y1 = msg.y1 ?? y0;
    const w = this.activeW;
    const expectedBytes = (y1 - y0) * w * 4;
    if (!msg.shared) {
      const stripBytes = msg.byteLength ?? (msg.buffer ? msg.buffer.byteLength : 0);
      if (msg.buffer && stripBytes === expectedBytes && msg.buffer.byteLength >= expectedBytes) {
        this.assembleImg.data.set(new Uint8ClampedArray(msg.buffer, 0, expectedBytes), y0 * w * 4);
        if (lane >= 0) this.transferRing.returnBuffer(lane, msg.buffer);
      } else {
        if (msg.buffer && lane >= 0) this.transferRing.returnBuffer(lane, msg.buffer);
        if (this.activeUsesShared && this.sharedRgba32 && y1 * w <= this.sharedRgba32.length) {
          this.sharedRgba32.fill(0xff000000, y0 * w, y1 * w);
        } else {
          this.assemble32.fill(0xff000000, y0 * w, y1 * w);
        }
      }
    }
    this.bandsDone++;

    if (this.bandsDone >= this.bandQueue.length) {
      this.frameInFlight = false;
      if (this.activeUsesShared && this.sharedRgbaView) {
        this.assembleImg.data.set(this.sharedRgbaView.subarray(0, this.activeW * this.activeH * 4));
      }
      if (this.ensurePresentCanvas(this.activeW, this.activeH) && this.presentCtx) {
        this.presentCtx.putImageData(this.assembleImg, 0, 0);
        this.hasCompletedFrame = true;
        this.completedFrames++;
        this.presentedStageVal = this.activeStage;
        this.presentedSceneGen = this.activeSceneGen;
        this.notifyWaiters();
      }
      return;
    }
    if (lane >= 0 && lane < this.workers.length) {
      this.handOutBand(lane);
    }
  }

  private packUniforms(rw: number, rh: number, input: Mode1OpticsFrameInput): void {
    const u = this.uniforms;
    u.fill(0);
    const prof = input.profile;

    u[0] = 1; // Mode 1: 3D analytic glass vessel + full-contact water + photon caustics
    u[1] = rw;
    u[2] = rh;
    u[3] = input.time;
    u[4] = input.yaw;
    u[5] = input.pitch;
    u[6] = input.zoom;
    u[7] = Math.min(OPTICS_MAX_PARCELS, input.count);
    u[8] = 1; // DynamicsLaw: fluid
    u[9] = 1.333; // Water IOR
    u[10] = 0.0; // Dielectric
    u[11] = 0.0; // Pure dielectric water emits zero light (eliminates gray-blue clay lift on free water)
    u[12] = 0.17; // Beer-Lambert RGB absorption (crystal-clear water, luminous cyan depth)
    u[13] = 0.049;
    u[14] = 0.024;
    u[15] = 0.92; // Smooth glossy liquid surface coherence
    u[16] = 1.32 * input.parcelSpacing;
    u[17] = 0.0;
    u[18] = prof.visible ? 1 : 0;
    u[19] = prof.kindCode;
    u[20] = prof.rBase;
    u[21] = prof.rRim;
    u[22] = prof.height;
    u[23] = prof.base;
    u[24] = prof.wall;
    u[25] = input.shellAngle;
    u[26] = input.shellLiftY;
    u[48] = input.shellX;
    u[49] = input.shellZ;
    // Cool optical water palette
    u[27] = 0.74; u[28] = 0.92; u[29] = 1.00;
    u[30] = 0.92; u[31] = 0.98; u[32] = 1.00;
    u[33] = 0.36; u[34] = 0.68; u[35] = 0.94;
    // Neutral optical crystal parameters
    u[36] = 12;
    u[37] = 6;
    u[38] = 1;
    u[39] = 0.45;
    u[40] = 0;
    u[41] = 1.52;
    u[42] = 0;
    u[44] = -1; // resolve the vessel medium in the optics kernel
    u[45] = 0.022; // Crisp mirror-smooth water/glass micro-roughness
    u[46] = 0.0;
    u[47] = 1.18; // Crisp equal-flux floor caustic focus
  }

  private packEntities(input: Mode1OpticsFrameInput): Float32Array {
    const count = Math.min(OPTICS_MAX_PARCELS, input.count);
    const eSlice = this.entities.subarray(0, count * 6);
    for (let i = 0; i < count; i++) {
      const o = i * 6;
      eSlice[o] = input.px[i];
      eSlice[o + 1] = input.py[i];
      eSlice[o + 2] = input.pz[i];
      eSlice[o + 3] = input.vx[i];
      eSlice[o + 4] = input.vy[i];
      eSlice[o + 5] = input.vz[i];
    }
    return eSlice;
  }

  // The presentation writer and its worker fallback share one native
  // raster. Every ray and every pick uses these same address bounds.
  renderOrBlit(
    ctx: NativePlate,
    backingW: number,
    backingH: number,
    input: Mode1OpticsFrameInput,
  ): boolean {
    if (!this.plate.available && !this.startingFallback) {
      this.startingFallback=true;
      void this.boot();
    }
    if (!this.isWasmReady) return false;

    const nativeW=backingW,nativeH=backingH;
    const fieldKey = [
      ctx.generation,
      input.profile.form, input.profile.visible, input.profile.kindCode,
      input.profile.rBase, input.profile.rRim, input.profile.height,
      input.profile.base, input.profile.wall,
      input.branch,
      input.simStep,
      input.count,
      input.parcelSpacing,
      input.shellX, input.shellZ,
      input.shellAngle,
      input.shellLiftY,
      input.time,
      nativeW,
      nativeH,
    ].join("|");

    const contentKey = fieldKey+"|"+ctx.windowId+"|"+input.yaw+"|"+input.pitch+"|"+input.zoom;
    if(this.machine && this.plate.available) {
      if(contentKey===this.lastContentKey && this.hasCompletedFrame) return true;
      this.packUniforms(nativeW,nativeH,input);
      const m=this.machine;
      new Float32Array(m.memory.buffer,m.ss_opt_uniforms_ptr(),64).set(this.uniforms);
      const admitted=Number.isSafeInteger(input.branch) && Number.isSafeInteger(input.simStep);
      if(this.plate.draw(m,nativeW,nativeH,admitted?fieldKey:"",this.uniforms)){
        this.activeFrameId=++this.frameSeq;
        this.frameInFlight=false;
        this.lastContentKey=contentKey;
        this.presentW=nativeW;
        this.presentH=nativeH;
        this.hasCompletedFrame=true;
        this.presentedStageVal=2;
        this.presentedSceneGen=++this.sceneGen;
        this.completedFrames++;
        this.notifyWaiters();
        return true;
      }
      // An asynchronous link is still in flight. Keep processing input
      // and simulation ticks until the program can accept the next state.
      if(this.plate.available)return false;
    }
    if (!this.startingFallback) {
      this.startingFallback = true;
      void this.boot();
      return false;
    }
    if (!this.initialized || this.readyCount !== this.workers.length) return false;
    const poseChanged = contentKey !== this.lastContentKey;
    if (poseChanged) {
      this.lastContentKey = contentKey;
    }

    // Active interactive motion preempts any in-flight high-res rest plate immediately
    if (this.frameInFlight && !input.isRest && this.activeStage > 0) {
      this.frameInFlight = false;
    }

    if (!this.frameInFlight) {
      if (!input.isRest) {
        this.dispatchFrame(input,0,nativeW,nativeH);
      } else {
        // Rest mode (settled OR paused): guarantee Stage 2 full native Retina completion
        const alreadyNativeAndFresh =
          this.hasCompletedFrame &&
          this.presentedStageVal === 2 &&
          this.presentW === nativeW &&
          this.presentH === nativeH &&
          this.presentedSceneGen === this.sceneGen &&
          !poseChanged;

        if (!alreadyNativeAndFresh) {
          this.dispatchFrame(input,2,nativeW,nativeH);
        }
      }
    }

    if (this.hasCompletedFrame && this.presentCanvas) {
      if (this.presentW !== backingW || this.presentH !== backingH) return false;
      return ctx.copy(this.presentCanvas,this.completedFrames);
    }
    return false;
  }

  private dispatchFrame(input: Mode1OpticsFrameInput, stage: 0 | 2, rw:number, rh:number): void {
    const nWorkers = this.workers.length;
    if (nWorkers === 0) return;

    this.packUniforms(rw, rh, input);
    const activeEntities = this.packEntities(input);

    const uHash = hashU32Slice(
      new Uint32Array(this.uniforms.buffer, this.uniforms.byteOffset, this.uniforms.length),
      this.uniforms.length,
    );
    const eHash = hashU32Slice(
      new Uint32Array(activeEntities.buffer, activeEntities.byteOffset, activeEntities.length),
      activeEntities.length,
    );

    const prev = this.lastFingerprint;
    let dirtyMask = DIRTY_NONE;
    if (!prev) {
      dirtyMask = DIRTY_ALL;
    } else {
      if (prev.uniformsHash !== uHash) dirtyMask |= DIRTY_UNIFORMS;
      if (prev.entitiesHash !== eHash || prev.entitiesLen !== activeEntities.length) {
        dirtyMask |= DIRTY_ENTITIES;
      }
    }

    const contentChanged = dirtyMask !== DIRTY_NONE;
    if (
      stage === 2 &&
      !contentChanged &&
      rw === this.lastDispatchedW &&
      rh === this.lastDispatchedH &&
      this.hasCompletedFrame &&
      this.presentW === rw &&
      this.presentH === rh
    ) {
      this.presentedStageVal = 2;
      this.presentedSceneGen = this.sceneGen;
      this.notifyWaiters();
      return;
    }

    if (contentChanged) {
      this.sceneGen++;
      this.lastFingerprint = {
        uniformsHash: uHash,
        entitiesHash: eHash,
        entitiesLen: activeEntities.length,
      };
    }

    this.lastDispatchedW = rw;
    this.lastDispatchedH = rh;

    if (!this.assembleImg || this.assembleImg.width !== rw || this.assembleImg.height !== rh) {
      this.assembleImg = new ImageData(rw, rh);
      this.assemble32 = new Uint32Array(this.assembleImg.data.buffer);
    }

    const sharedRgba = this.ensureSharedSlab(rw * rh * 4);
    const plan = planOpticsBands(rh, nWorkers);
    this.activeFrameId = ++this.frameSeq;
    this.activeW = rw;
    this.activeH = rh;
    this.activeStage = stage;
    this.activeSceneGen = this.sceneGen;
    this.activeUsesShared = sharedRgba !== null;
    this.bandQueue = plan.bands;
    this.bandCursor = 0;
    this.bandsDone = 0;
    this.frameInFlight = true;

    const sendUniforms = (dirtyMask & DIRTY_UNIFORMS) !== 0 ? this.uniforms : null;
    const sendEntities = (dirtyMask & DIRTY_ENTITIES) !== 0 ? activeEntities : null;

    for (let i = 0; i < nWorkers; i++) {
      const recycleBuffer = this.activeUsesShared ? undefined : this.transferRing.takeForLane(i);
      const payload = {
        type: "frame",
        frameId: this.activeFrameId,
        width: rw,
        height: rh,
        maxBandRows: plan.rows,
        sceneGen: this.sceneGen,
        dirtyMask,
        sharedRgba,
        uniforms: sendUniforms,
        entities: sendEntities,
        lattice: null,
        harmonics: null,
        ...(recycleBuffer ? { recycleBuffer } : {}),
      };
      if (recycleBuffer) {
        this.workers[i].postMessage(payload, [recycleBuffer]);
      } else {
        this.workers[i].postMessage(payload);
      }
    }

    for (let depth = 0; depth < OPTICS_PIPELINE_DEPTH; depth++) {
      for (let i = 0; i < nWorkers; i++) this.handOutBand(i);
    }
  }

  dispose(): void {
    this.plate.dispose();
    this.disposed = true;
    for (const w of this.workers) w.terminate();
    this.workers = [];
    this.readyCount = 0;
    this.frameInFlight = false;
    this.transferRing.clear();
    this.sharedRgba = null;
    this.sharedRgbaView = null;
    this.sharedRgba32 = null;
    this.lastFingerprint = null;
    for (const fn of this.readyWaiters) fn(false);
    this.readyWaiters = [];
  }
}
