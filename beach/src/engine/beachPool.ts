// A single simulation worker commits the 512 by 256 Q10.22 lattice.
// The native optical pass and the SIMD fallback read the same committed channels.

import { openCoast } from "./shoreLink.js";
import { readAsset, compileProgram } from "./worldFiles";
import { NativePlate, type PlateMachine } from "./nativePlate";
import {
  ADDRESSABLE_PARTICLES,
  MAX_FOOTPRINTS,
  MAX_RIPPLES,
  LATTICE_HZ,
  type BeachWorldState,
} from "./presets";

export type BeachBackendKind = "wasm-simd" | "fallback" | "booting";

const REC_BYTES = 512 * 256 * 8 * 4; // 4,194,304 B
// Last thirteen cache lines before the first band stack. The two complete
// generations must end below this record. There is only one producer.
const SYNC_AT=397*65536-576-4*MAX_FOOTPRINTS;
const READY=16;
const DEFAULT_SLAB_BYTES = 81_377_536;
const PIPELINE_DEPTH = 2;

export interface ProbedBeachParticle {
  readonly particleId: bigint;
  readonly kind: "quartz_sand_grain" | "ocean_water_parcel";
  readonly kindCode: 0 | 1;
  readonly flags: number;
  readonly px: number;
  readonly py: number;
  readonly pz: number;
  readonly nx: number;
  readonly ny: number;
  readonly nz: number;
  readonly vx: number;
  readonly vy: number;
  readonly vz: number;
  readonly albedoOrDepth: number;
}

export interface BeachPickResult {
  readonly hitKind: 0 | 1 | 2;
  readonly x: number;
  readonly y: number;
  readonly z: number;
}

export interface BeachSelfTestResult {
  readonly passed: boolean;
  readonly contactRev: boolean;
  readonly contactVolDelta: number;
  readonly contactRewind: boolean;
  readonly footprintVolErr: number;
  readonly particleArrayBytes: 0;
  readonly addressableParticles: bigint;
  readonly probesOk: number;
  readonly probesTotal: number;
  readonly probeChecksum: string;
  readonly geoOk: boolean;
  readonly bandParityOk: boolean;
  readonly pixelDigest: string;
  readonly latticeDigest: string;
  readonly workingSlabBytes: number;
}

export interface BeachRenderFrameInput {
  readonly cssWidth: number;
  readonly cssHeight: number;
  readonly dpr: number;
  readonly world: BeachWorldState;
  readonly seed: bigint;
  readonly isRest: boolean; // paused && lattice settled && view idle -> Stage 1 -> Stage 2
}

interface SimStateMessage {
  readonly machine?: Float64Array;
  readonly type: string;
  readonly reqId?: number;
  readonly latGen?: number;
  readonly recSlot?: number;
  readonly settled?: boolean;
  readonly stepsTaken?: number;
  readonly simStep?: number;
  readonly timeS?: number;
  readonly x0?: number;
  readonly z0?: number;
  readonly nInj?: number;
  readonly rewindMinStep?: number;
  readonly rewindDepthSteps?: number;
  readonly inReversibleCore?: boolean;
  readonly latticeDigest?: string;
  readonly workingSlabBytes?: number;
  readonly fpKeep?: Float32Array;
  readonly shared?: boolean;
  readonly recBuffer?: ArrayBuffer;
  readonly result?: Omit<BeachSelfTestResult, "addressableParticles" | "particleArrayBytes"> & {
    particleArrayBytes: number;
  };
  readonly error?: string;
}

interface RenderLaneMessage {
  readonly type: string;
  readonly frameId?: number;
  readonly workerId?: number;
  readonly y0?: number;
  readonly y1?: number;
  readonly width?: number;
  readonly stale?: boolean;
  readonly shared?: boolean;
  readonly byteLength?: number;
  readonly buffer?: ArrayBuffer;
  readonly error?: string;
}

interface QueryWasmExports extends PlateMachine {
  ss_beach_prepare_frame(w: number,h: number): void;
  readonly memory: WebAssembly.Memory;
  ss_beach_set_world_scalars(
    time_s: number,
    sun_elev: number,
    sun_azim: number,
    tide_m: number,
    wind_mps: number,
    cam_yaw: number,
    cam_pitch: number,
    cam_y: number,
    n_fp: number,
    n_rip: number,
    frame_id: number,
  ): void;
  ss_beach_set_footprint(idx: number, x: number, z: number, radius: number, depth: number): void;
  ss_beach_set_ripple(idx: number, x: number, z: number, t0: number, amp: number): void;
  ss_beach_set_seed(seed_lo: number, seed_hi: number): void;
  ss_beach_fp_keep_ptr(): number;
  ss_beach_rec_ptr(): number;
  ss_beach_lat_w_ptr(): number;
  ss_v12_rgba_ptr(): number;
  ss_beach_alternate(): number;
  ss_arrival_capacity(): number;
  ss_beach_accept_slot(slot:number,x:number,z:number): number;
  ss_beach_planes():void;
  ss_plate_changed():void;
  ss_beach_lat_sync_view(x0: number, z0: number): void;
  ss_beach_pick(u_ndc: number, v_ndc: number, W: number, H: number): number;
  ss_beach_pick_out_ptr(): number;
  ss_beach_probe_particle(id_lo: number, id_hi: number): number;
  ss_beach_probe_out_ptr(): number;
}

export function supportsSharedBeachSlab(): boolean {
  return (
    typeof SharedArrayBuffer !== "undefined" &&
    Boolean((globalThis as { crossOriginIsolated?: boolean }).crossOriginIsolated === true)
  );
}

/** Deterministic 64-bit hex digest directly over assembled RGBA bytes (zero canvas readback). */
function computePlateDigest(rgba: Uint8ClampedArray): string {
  const u32 = new Uint32Array(rgba.buffer, rgba.byteOffset, rgba.byteLength >>> 2);
  let h1 = 0x811c9dc5 >>> 0;
  let h2 = 0x9e3779b9 >>> 0;
  const len = u32.length;
  for (let i = 0; i < len; i++) {
    const v = u32[i];
    h1 = Math.imul((h1 ^ v) >>> 0, 16777619) >>> 0;
    const rot = ((v >>> 13) | (v << 19)) >>> 0;
    h2 = Math.imul((h2 ^ rot) >>> 0, 2246822519) >>> 0;
  }
  return h2.toString(16).padStart(8, "0") + h1.toString(16).padStart(8, "0");
}

function planBeachBands(height: number,top:number,visible:number): { rows: number; bands: Array<[number, number]> } {
  const h = Math.max(1, Math.floor(height));
  const rows = Math.max(8, Math.min(24, Math.ceil(h / 48)));
  const bands: Array<[number, number]> = [];
  // intersect the same full bands so odd rows keep their exact partners.
  for(let y=Math.floor(top/rows)*rows;y<top+visible;y+=rows){
    bands.push([Math.max(0,y-top),Math.min(visible,y+rows-top)]);
  }
  // Start near shoreline/horizon band and fan outward for balanced work-stealing across lanes.
  const mid = h * 0.52-top;
  bands.sort((a, b) => Math.abs((a[0] + a[1]) * 0.5 - mid) - Math.abs((b[0] + b[1]) * 0.5 - mid));
  return { rows, bands };
}

function cloneWorldForTransfer(w: BeachWorldState): BeachWorldState {
  return {
    timeS: w.timeS,
    sunElev: w.sunElev,
    sunAzim: w.sunAzim,
    tideM: w.tideM,
    windMps: w.windMps,
    camYaw: w.camYaw,
    camPitch: w.camPitch,
    camY: w.camY,
    frameId: w.frameId,
    footprints: w.footprints.map((f) => ({ ...f })),
    ripples: w.ripples.map((r) => ({ ...r })),
  };
}

function worldSignature(w: BeachWorldState, seed: bigint, fpKeep: Float32Array): string {
  const parts: string[] = [
    w.timeS.toString(),
    w.sunElev.toString(),
    w.sunAzim.toString(),
    w.tideM.toString(),
    w.windMps.toString(),
    w.camYaw.toString(),
    w.camPitch.toString(),
    w.camY.toString(),
    seed.toString(16),
    String(w.footprints.length),
    String(w.ripples.length),
  ];
  for (let i = 0; i < w.footprints.length; i++) {
    const f = w.footprints[i];
    parts.push(`${f.x.toString()},${f.z.toString()},${f.radius.toString()},${f.depth.toString()},${fpKeep[i].toString()}`);
  }
  for (let i = 0; i < w.ripples.length; i++) {
    const r = w.ripples[i];
    parts.push(`${r.x.toString()},${r.z.toString()},${r.t0.toString()},${r.amp.toString()}`);
  }
  return parts.join("|");
}

class StripTransferRing {
  private readonly pools: ArrayBuffer[][] = [];
  private readonly maxPerLane: number;

  constructor(maxPerLane = PIPELINE_DEPTH + 2) {
    this.maxPerLane = Math.max(1, maxPerLane);
  }

  resetLanes(n: number): void {
    this.pools.length = 0;
    for (let i = 0; i < n; i++) this.pools.push([]);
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

export class SoftspaceBeachPool {
  private wasmMod: WebAssembly.Module | null = null;
  private renderWorkerUrl = "";
  private simWorker: Worker | null = null;
  private simHelpers: Worker[] = [];
  private control:Int32Array|null=null;
  private issued?:Float64Array;
  private issuedKeep?:Float32Array;
  private simMasterReady = false;
  private simHelpersReady = 0;
  private simHelpersExpected = 0;
  private simReady = false;
  private workers: Worker[] = [];
  private readyCount = 0;
  private workerCountOverride: number | null = null;
  private laneReconfigWaiters: Array<(n: number) => void> = [];

  private initialized = false;
  private failed = false;
  private disposed = false;
  private retiring = false;

  // Lightweight read-only main-thread query instance (instant synchronous pick/probe)
  readonly optics = new NativePlate();
  onMachine?: (ex: QueryWasmExports, mod: WebAssembly.Module, bytes: ProgramSource) => void;
  onCommit?: (state: Float64Array) => void;
  private queryEx: QueryWasmExports | null = null;
  private queryLatGen = -1;

  // Ping-pong SharedArrayBuffer for 512x256x8 float lattice records (2 x 4 MiB)
  private sharedRec: SharedArrayBuffer | null = null;
  private recOffsets=[0,REC_BYTES];
  private latestRecCopy: Uint8Array | null = null;

  // Authoritative lattice state published by simWorker
  private latGen = 0;
  private latRecSlot = 0;
  private latSettled = false;
  private latSimStep = 630;
  private latX0 = -25.6;
  private latZ0 = -9.6;
  private latNInj = 0;
  private latRewindMinStep = 630;
  private latRewindDepthSteps = 0;
  private latInReversibleCore = false;
  private latDigest = "0000000000000000";
  private workingSlabBytesVal = DEFAULT_SLAB_BYTES;
  private readonly fpKeep = new Float32Array(MAX_FOOTPRINTS).fill(1);

  // One exact successor may occupy the *unpublished* reconstruction.
  // While it is being prepared, the reader and every contact still use
  // the previous date. A new intent can discard this result at any time.
  private nextWave?: {
    remaining:()=>number;
    accept:()=>void;
    ready?:SimStateMessage;
    timer?:number;
    cancelled?:boolean;
  };

  prepareNext(world:BeachWorldState,seed:bigint,remaining:()=>number,accept:()=>void):boolean {
    // The signed core must reverse under exactly the forcing used by
    // the corresponding forward update. Keep it demand-driven.
    if (this.latInReversibleCore || this.latSimStep<this.latRewindMinStep ||
        !this.sharedRec || this.simBusy || !this.simWorker || !this.simReady ||
        this.holding || this.retiring || this.disposed || !this.optics.available) return false;
    this.nextWave={remaining,accept};
    this.dispatchSimSync(this.simulationInput(world),seed,false,true,[]);
    return true;
  }

  cancelNext():void {
    if (!this.nextWave) return;
    this.nextWave.cancelled=true;
    this.publishDue();
  }

  // The display, the timer and a worker wake all use the same
  // acquire. An old wake cannot re-admit an already consumed record.
  private receive():boolean {
    const c=this.control,d=this.issued;
    if(!c || !d || !this.simInFlight || this.retiring || this.disposed ||
       Atomics.load(c,READY)!==1 || Atomics.exchange(c,READY,0)!==1)return false;
    const hex=(n:number)=>(n>>>0).toString(16).padStart(8,"0");
    // One outstanding request. The producer cannot reuse its output
    // before this date is accepted or a cancelled successor discarded.
    this.handleSimMessage({type:"state",shared:true,reqId:d[0],latGen:d[1],recSlot:d[2],
      settled:!!d[3],stepsTaken:d[4],simStep:d[5],timeS:d[5]/120,x0:d[6],z0:d[7],
      nInj:d[8],rewindMinStep:d[9],rewindDepthSteps:d[10],inReversibleCore:!!d[11],
      workingSlabBytes:d[12],latticeDigest:hex(d[13])+hex(d[14]),
      machine:d.subarray(15),fpKeep:this.issuedKeep});
    return true;
  }

  publishDue():void {
    if(this.receive())return;
    const next=this.nextWave;
    if (!next?.ready) return;
    if (next.cancelled || this.holding || this.disposed || this.retiring) {
      window.clearTimeout(next.timer);
      this.nextWave=undefined;
      this.simInFlight=false;
      this.flushPendingSim();
      if (!this.holding && !this.retiring && !this.disposed)
        queueMicrotask(()=>this.onLatticeUpdate?.());
      return;
    }
    const remaining=next.remaining();
    if (remaining>0) {
      if (next.timer===undefined) next.timer=window.setTimeout(()=>{
        next.timer=undefined;
        if(next===this.nextWave)this.publishDue();
      },Math.ceil(remaining));
      return;
    }
    window.clearTimeout(next.timer);
    this.nextWave=undefined;
    next.accept();
    this.handleSimMessage(next.ready);
  }

  // Sim worker request scheduling (coalesced, non-blocking)
  private simReqSeq = 0;
  private simInFlight = false;
  private pendingSimJob: {
    world: BeachWorldState;
    seed: bigint;
    reset: boolean;
    skipDigest: boolean;
    waiters: Array<() => void>;
  } | null = null;
  private activeSimWaiters: Array<() => void> = [];
  private readonly selftestWaiters = new Map<number, (res: BeachSelfTestResult) => void>();

  // Offscreen double-buffered presentation canvas (zero flicker / zero black flash on resize)
  private presentCanvas: HTMLCanvasElement | null = null;
  private presentCtx: CanvasRenderingContext2D | null = null;
  private presentW = 0;
  private presentH = 0;
  private hasCompletedFrame = false;
  private completedFrames = 0;
  private presentedStageVal: 0 | 1 | 2 = 0;
  private presentedSceneGen = -1;
  private presentedLatGen = -1;
  private plateDigestVal = "";

  // In-flight render frame assembly
  private frameSeq = 0;
  private activeFrameId = 0;
  private activeW = 0;
  private activeH = 0;
  private activeStage: 0 | 1 | 2 = 0;
  private activeSceneGen = -1;
  private activeLatGen = -1;
  private activeUsesShared = false;
  private frameInFlight = false;
  private bandQueue: Array<[number, number]> = [];
  private bandCursor = 0;
  private bandsDone = 0;
  private assembleImg: ImageData | null = null;
  private assemble32: Uint32Array | null = null;
  private sharedRgba: SharedArrayBuffer | null = null;
  private sharedRgbaView: Uint8ClampedArray | null = null;
  private readonly transferRing = new StripTransferRing();
  private activeDispatchLanes = 1;

  // Content fingerprint & progressive settle tracking
  private lastContentKey = "";
  private sceneGen = 0;
  private readyWaiters: Array<(ok: boolean) => void> = [];
  private stage2Waiters: Array<(ok: boolean) => void> = [];

  private readonly onLatticeUpdate?: () => void;
  private readonly onFrameCompleted?: () => void;

  constructor(onLatticeUpdate?: () => void, onFrameCompleted?: () => void) {
    this.onLatticeUpdate = onLatticeUpdate;
    this.onFrameCompleted = onFrameCompleted;
    if (
      typeof window !== "undefined" &&
      typeof Worker !== "undefined" &&
      typeof WebAssembly !== "undefined"
    ) {
      void this.boot();
    } else {
      this.failed = true;
    }
  }

  get backend(): BeachBackendKind {
    if (this.isWasmReady) return "wasm-simd";
    if (this.failed) return "fallback";
    return "booting";
  }

  get isWasmReady(): boolean {
    return (
      this.initialized &&
      this.simReady &&
      (this.optics.available || (this.workers.length > 0 && this.readyCount === this.workers.length)) &&
      !this.failed
    );
  }

  get workersReady(): number {
    return this.readyCount;
  }

  get laneCount(): number {
    return this.workers.length;
  }

  get sharedSlabActive(): boolean {
    return supportsSharedBeachSlab();
  }

  get workingSlabBytes(): number {
    return this.workingSlabBytesVal;
  }

  get latticeReady(): boolean {
    return this.latSettled;
  }

  get hasPreviewOrLattice(): boolean {
    return this.latGen > 0;
  }

  get simBusy(): boolean {
    return this.simInFlight || this.pendingSimJob !== null;
  }

  get simStep(): number {
    return this.latSimStep;
  }

  get latticeDigest(): string {
    return this.latDigest;
  }

  get latticeInjections(): number {
    return this.latNInj;
  }

  get rewindMinStep(): number {
    return this.latRewindMinStep;
  }

  get rewindDepthSec(): number {
    return Number((this.latRewindDepthSteps / LATTICE_HZ).toFixed(3));
  }

  get inReversibleCore(): boolean {
    return this.latInReversibleCore;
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

  get plateDigest(): string {
    return this.plateDigestVal;
  }

  private resolveTargetLaneCount(): number {
    if (this.workerCountOverride !== null) {
      return Math.max(1, Math.min(8, Math.floor(this.workerCountOverride)));
    }
    const raw =
      typeof navigator !== "undefined" && typeof navigator.hardwareConcurrency === "number"
        ? navigator.hardwareConcurrency
        : 4;
    return Math.max(1, Math.min(8, Math.floor(raw || 4)));
  }

  // Before the first sync the reader's future key banks have no owner.
  // Consume the stream there. Releasing this stage revokes all later writes,
  // including any chunk suspended on read() while another world is opening.
  private async openTide(response:Response|null,q:QueryWasmExports) {
    if(this.retiring || this.disposed || !response?.ok || !response.body)return null;
    const length=q.ss_arrival_capacity();
    const bank=this.sharedRec ? q.ss_beach_lat_w_ptr() : 0;
    if(this.sharedRec && (bank<65536 || bank+3*length>q.ss_beach_rec_ptr()))throw Error("Shore entry span");
    if(!bank){
      // Without a shared region, transfer ownership of only the wire
      // bytes. Both backends reconstruct the arrival in the same code.
      const local=await response.arrayBuffer();
      if(local.byteLength>length)return null;
      const digest=await crypto.subtle.digest("SHA-256",local);
      const hex=Array.from(new Uint8Array(digest),b=>b.toString(16).padStart(2,"0")).join("");
      return hex==="1ece15b673fca947c6c93f961b0068c80451f3d83e6d0a5f2e4d6a818dade943" ? local : null;
    }
    const dst=new Uint8Array(q.memory.buffer,bank,length);
    const reader=response.body.getReader();
    let count=0;
    try {
      for(;;){
        const {done,value}=await reader.read();
        if(this.retiring || this.disposed || (value && count+value.length>length)){
          void reader.cancel().catch(()=>{});
          return null;
        }
        if(done)break;
        dst.set(value,count);
        count+=value.length;
      }
    } finally {reader.releaseLock();}
    return count ? {bank,byteLength:count} : null;
  }

  private async boot(): Promise<void> {
    // Back detaches the stage while bytes may still be arriving. Keep
    // the owner that began this visit across all asynchronous work.
    const stage=window.__aquariusStage;
    try {
      const base = typeof document !== "undefined" ? document.baseURI : window.location.href;
      // The page and module both name the same SHA-256 digest. Do not
      // materialize a second lattice on the browser heap during inflation.
      const arrival = stage ? null : readAsset(import.meta.env.VITE_ARRIVAL, "space/arrival.tide",
        import.meta.env.VITE_ARRIVAL_SRI).catch(()=>null);
      const simWorkerUrl = new URL(import.meta.env.VITE_COAST_WORKER || "space/softspace-beach-sim-worker.js", base).href;
      this.renderWorkerUrl = new URL(import.meta.env.VITE_RENDER_WORKER || "space/softspace-beach-worker.js", base).href;

      const plain="space/softspace_beach.wasm";
      const {mod,bytes}=stage ? await stage.acquire() : await compileProgram(plain,supportsSharedBeachSlab())
        .catch(error=>{if(!supportsSharedBeachSlab())throw error;return compileProgram(plain);});
      if (this.disposed || this.retiring) return;
      this.wasmMod = mod;

      // The producer writes disjoint bands into the next generation of
      // the query machine. Only the two offsets and one memory handle are
      // handed out at construction. Publication carries a slot number.
      const qInst = await openCoast(mod,supportsSharedBeachSlab() && WebAssembly.Module.imports(mod).length ? (stage?.memory ?? new WebAssembly.Memory({initial:768,maximum:4096,shared:true})) : null, -1);
      if (this.disposed || this.retiring) return;
      this.queryEx = qInst.exports as unknown as QueryWasmExports;
      const q=this.queryEx;
      q.ss_beach_planes();
      if(supportsSharedBeachSlab() && q.memory.buffer instanceof SharedArrayBuffer){
        const next=q.ss_beach_alternate();
        if(!next)throw Error("Missing shore generation");
        if(next+REC_BYTES>SYNC_AT || q.ss_beach_rec_ptr()+REC_BYTES>SYNC_AT)throw Error("Reader overlaps shore record");
        this.recOffsets=[q.ss_beach_rec_ptr(),next];
        this.sharedRec=q.memory.buffer;
        this.control=new Int32Array(q.memory.buffer,SYNC_AT,32);
        this.control.fill(0);
        this.issued=new Float64Array(q.memory.buffer,SYNC_AT+128,56);
        this.issuedKeep=new Float32Array(q.memory.buffer,SYNC_AT+576,MAX_FOOTPRINTS);
      }
      this.onMachine?.(this.queryEx,mod,bytes);

      // Boot 2 parallel helper sim workers (3-band lockstep: [0..100), [100..176), [176..256))
      if (this.sharedRec && this.control) {
        this.simHelpersExpected = 2;
        this.simHelpersReady = 0;
        for (const bandId of [1, 2]) {
          const hw = new Worker(window.__aquariusStage?.worker?.(simWorkerUrl)??simWorkerUrl);
          hw.onmessage = (ev) => {
            const d = ev.data as SimStateMessage;
            if (d?.type === "helper_ready" || d?.type === "error") {
              this.simHelpersReady++;
              this.maybeMarkSimReady();
            }
          };
          hw.onerror = () => {
            this.simHelpersReady++;
            this.maybeMarkSimReady();
          };
          hw.postMessage({
            type: "init_helper",
            bandId,
            module: mod,
            sharedRec: this.sharedRec, recOffsets: this.recOffsets,
            syncAt:SYNC_AT, region:this.sharedRec?q.memory:undefined,
          });
          this.simHelpers.push(hw);
        }
      } else {
        this.simHelpersExpected = 0;
        this.simHelpersReady = 0;
      }

      // Boot dedicated authoritative lattice simulation master worker
      const key=stage ? await stage.tide() : await this.openTide(await arrival,q).catch(()=>null);
      if(this.disposed || this.retiring)return;
      const sw = new Worker(window.__aquariusStage?.worker?.(simWorkerUrl)??simWorkerUrl);
      sw.onmessage = ev => {
        if(ev.data===1)this.receive();
        else this.handleSimMessage(ev.data as SimStateMessage);
      };
      sw.onerror = () => {
        this.failed = true;
      };
      sw.postMessage({
        type: "init",
        arrival: key,
        banks: this.sharedRec ? [q.ss_beach_lat_w_ptr(),q.ss_beach_rec_ptr(),q.ss_v12_rgba_ptr()] : null,
        module: mod,
        sharedRec: this.sharedRec, recOffsets: this.recOffsets,
        syncAt:SYNC_AT, region:this.sharedRec?q.memory:undefined,
        helpersOnline: 0,
      }, key instanceof ArrayBuffer?[key]:[]);
      this.simWorker = sw;

      this.initialized = true;
    } catch {
      this.failed = true;
    }
  }

  private spawnRenderWorkers(count: number): void {
    if (!this.wasmMod || !this.renderWorkerUrl) return;
    for (const w of this.workers) w.terminate();
    this.workers = [];
    this.readyCount = 0;
    this.frameInFlight = false;
    this.transferRing.resetLanes(count);

    for (let i = 0; i < count; i++) {
      const w = new Worker(window.__aquariusStage?.worker?.(this.renderWorkerUrl)??this.renderWorkerUrl);
      w.onmessage = (ev) => this.handleRenderMessage(ev.data as RenderLaneMessage);
      w.onerror = () => {
        this.failed = true;
      };
      w.postMessage({
        type: "init",
        workerId: i,
        module: this.wasmMod,
        sharedRec: this.sharedRec, recOffsets: this.recOffsets,
      });
      this.workers.push(w);
    }
  }

  async setWorkerCountOverride(count: number | null): Promise<number> {
    this.workerCountOverride = count === null ? null : Math.max(1, Math.min(8, Math.floor(count)));
    const target = this.resolveTargetLaneCount();
    if (!this.wasmMod) {
      await this.waitForReady(15000);
    }
    if (this.disposed) return 0;

    // Force fresh deterministic render with the new lane count
    this.invalidatePlate();
    this.spawnRenderWorkers(target);

    if (this.readyCount === target) return target;
    return new Promise<number>((resolve) => {
      this.laneReconfigWaiters.push(resolve);
      window.setTimeout(() => resolve(this.readyCount), 10000);
    });
  }

  waitForReady(timeoutMs = 15000): Promise<boolean> {
    if (this.isWasmReady && this.hasCompletedFrame) {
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
      window.setTimeout(() => finish(this.isWasmReady && this.hasCompletedFrame), timeoutMs);
    });
  }

  waitForSettledStage2(timeoutMs = 30000): Promise<boolean> {
    if (
      this.latSettled &&
      !this.simBusy &&
      this.hasCompletedFrame &&
      this.presentedStageVal === 2 &&
      this.plateDigestVal !== "" &&
      !this.frameInFlight
    ) {
      return Promise.resolve(true);
    }
    return new Promise<boolean>((resolve) => {
      let done = false;
      const finish = (ok: boolean): void => {
        if (done) return;
        done = true;
        resolve(ok);
      };
      this.stage2Waiters.push(finish);
      window.setTimeout(
        () =>
          finish(
            this.latSettled &&
              this.hasCompletedFrame &&
              this.presentedStageVal === 2 &&
              this.plateDigestVal !== "",
          ),
        timeoutMs,
      );
    });
  }

  private notifyReadyWaiters(): void {
    if (!this.isWasmReady || !this.hasCompletedFrame || this.readyWaiters.length === 0) return;
    const list = this.readyWaiters;
    this.readyWaiters = [];
    for (const fn of list) fn(true);
  }

  private notifyStage2Waiters(): void {
    if (
      !this.latSettled ||
      this.simBusy ||
      !this.hasCompletedFrame ||
      this.presentedStageVal !== 2 ||
      this.plateDigestVal === "" ||
      this.stage2Waiters.length === 0
    ) {
      return;
    }
    const list = this.stage2Waiters;
    this.stage2Waiters = [];
    for (const fn of list) fn(true);
  }

  /** Queue an authoritative contact-lattice sync on the dedicated sim worker. */
  requestLatticeSync(
    world: BeachWorldState,
    seed: bigint,
    reset = false,
    skipDigest = false,
  ): Promise<void> {
    return new Promise<void>((resolve) => {
      if (this.disposed) {
        resolve();
        return;
      }
      this.cancelNext();
      if (this.holding || !this.simWorker || !this.simReady || this.simInFlight) {
        if (this.pendingSimJob) {
          this.pendingSimJob.world = this.simulationInput(world);
          this.pendingSimJob.seed = seed;
          this.pendingSimJob.reset = this.pendingSimJob.reset || reset;
          this.pendingSimJob.skipDigest = this.pendingSimJob.skipDigest && skipDigest;
          this.pendingSimJob.waiters.push(resolve);
        } else {
          this.pendingSimJob = {
            world: this.simulationInput(world),
            seed,
            reset,
            skipDigest,
            waiters: [resolve],
          };
        }
        return;
      }
      this.dispatchSimSync(this.simulationInput(world), seed, reset, skipDigest, [resolve]);
    });
  }

  // Look at the append-only inputs when actually sending a job. A pending
  // seek may coalesce several touches, including one in the visited past.
  private contacts?: BeachWorldState;
  private sentPrints=0;
  private sentSplashes=0;
  bindContacts(source: BeachWorldState): void { this.contacts=source; }

  private simulationInput(world: BeachWorldState):BeachWorldState {
    // Once bound, the simulation resolves its own contact windows. Only
    // newly appended inputs cross on dispatch, even when seeks coalesce.
    return this.contacts?{...world, footprints:[],ripples:[]}:cloneWorldForTransfer(world);
  }

  private dispatchSimSync(
    world: BeachWorldState,
    seed: bigint,
    reset: boolean,
    skipDigest: boolean,
    waiters: Array<() => void>,
  ): void {
    if (!this.simWorker) {
      for (const fn of waiters) fn();
      return;
    }
    this.simInFlight = true;
    this.activeSimWaiters = waiters;
    const seedLo = Number(seed & 0xffffffffn) >>> 0;
    const seedHi = Number((seed >> 32n) & 0xffffffffn) >>> 0;
    const contacts=this.contacts;
    if(reset)this.sentPrints=this.sentSplashes=0;
    const births=contacts && (contacts.footprints.length!==this.sentPrints ||
      contacts.ripples.length!==this.sentSplashes) ? {
        footprints:contacts.footprints.slice(this.sentPrints),
        ripples:contacts.ripples.slice(this.sentSplashes),
      } : undefined;
    this.simWorker.postMessage({
      // A cancelled producer did not hand off its slot. Always write
      // opposite the last *accepted* generation, never opposite the last job.
      type: "sync", recSlot:this.latRecSlot^1, fromStep:this.latSimStep, births, residentInputs:!!contacts,
      reqId: ++this.simReqSeq,
      world,
      seedLo,
      seedHi,
      reset,
      skipDigest,
    });
    if(contacts){
      this.sentPrints=contacts.footprints.length;
      this.sentSplashes=contacts.ripples.length;
    }
  }

  private holding = false;
  setMachineHeld(value: boolean): void {
    this.holding = value;
    if(value)this.cancelNext();
    this.simWorker?.postMessage({type:"hold",value});
    if (!value) this.flushPendingSim();
  }

  private flushPendingSim(): void {
    if (this.holding) return;
    if (this.simInFlight || !this.simReady || !this.pendingSimJob) return;
    const job = this.pendingSimJob;
    this.pendingSimJob = null;
    this.dispatchSimSync(job.world, job.seed, job.reset, job.skipDigest, job.waiters);
  }

  private maybeMarkSimReady(): void {
    if (this.simReady || !this.simMasterReady || this.simHelpersReady < this.simHelpersExpected) return;
    this.simReady = true;
    if (this.simHelpers.length >= 2 && this.control) {
      this.simWorker?.postMessage({ type: "helpers_online", count: 2 });
    }
    this.onLatticeUpdate?.();
    this.flushPendingSim();
  }

  runSelfTest(parity = false): Promise<BeachSelfTestResult> {
    return new Promise<BeachSelfTestResult>((resolve, reject) => {
      const dispatch = (): void => {
        if (!this.simWorker || !this.simReady) {
          reject(new Error("Simulation worker unavailable"));
          return;
        }
        const reqId = ++this.simReqSeq;
        this.selftestWaiters.set(reqId, resolve);
        this.simWorker.postMessage({ type: "selftest", reqId, parity });
      };
      if (this.simReady) {
        dispatch();
      } else {
        void this.waitForReady(15000).then(() => dispatch());
      }
    });
  }

  private handleSimMessage(msg: SimStateMessage): void {
    if (!msg) return;
    if (msg.type === "ready") {
      this.simMasterReady = true;
      if (typeof msg.workingSlabBytes === "number" && msg.workingSlabBytes > 0) {
        this.workingSlabBytesVal = msg.workingSlabBytes;
      }
      this.maybeMarkSimReady();
      return;
    }
    if (msg.type === "error") {
      this.failed = true;
      return;
    }
    if (msg.type === "selftest_result") {
      const reqId = msg.reqId ?? 0;
      const waiter = this.selftestWaiters.get(reqId);
      if (waiter) {
        this.selftestWaiters.delete(reqId);
        if (msg.result) {
          waiter({
            ...msg.result,
            particleArrayBytes: 0,
            addressableParticles: ADDRESSABLE_PARTICLES,
          });
        }
      }
      return;
    }
    if (msg.type==="state" && this.nextWave) {
      this.nextWave.ready=msg;
      this.publishDue();
      return;
    }
    if (msg.type === "preview" || msg.type === "state") {
      this.latGen = msg.latGen ?? this.latGen + 1;
      this.latRecSlot = msg.recSlot ?? 0;
      if(msg.shared && this.queryEx?.memory.buffer instanceof SharedArrayBuffer) this.sharedRec=this.queryEx.memory.buffer;
      if (!msg.shared && msg.recBuffer) {
        this.latestRecCopy = new Uint8Array(msg.recBuffer);
      }
      this.latX0 = msg.x0 ?? this.latX0;
      this.latZ0 = msg.z0 ?? this.latZ0;
      this.latNInj = msg.nInj ?? this.latNInj;
      this.latRewindMinStep = msg.rewindMinStep ?? this.latRewindMinStep;
      this.latRewindDepthSteps = msg.rewindDepthSteps ?? this.latRewindDepthSteps;
      this.latInReversibleCore = Boolean(msg.inReversibleCore);
      this.latDigest = msg.latticeDigest ?? this.latDigest;
      if (typeof msg.workingSlabBytes === "number" && msg.workingSlabBytes > 0) {
        this.workingSlabBytesVal = msg.workingSlabBytes;
      }
      if (msg.fpKeep && msg.fpKeep.length >= MAX_FOOTPRINTS) {
        this.fpKeep.set(msg.fpKeep.subarray(0, MAX_FOOTPRINTS));
      }
      if (msg.type === "state") {
        if (msg.machine) this.onCommit?.(msg.machine);
        this.latSettled = Boolean(msg.settled);
        this.latSimStep = msg.simStep ?? this.latSimStep;
        this.simInFlight = false;
        const doneWaiters = this.activeSimWaiters;
        this.activeSimWaiters = [];
        for (const fn of doneWaiters) fn();
        this.flushPendingSim();
      }
      // New authoritative lattice state supersedes any stale stage-1/2 plate
      if (this.presentedStageVal > 0 && this.presentedLatGen !== this.latGen) {
        this.plateDigestVal = "";
      }
      this.onLatticeUpdate?.();
    }
  }

  private syncQueryInstance(world: BeachWorldState, seed: bigint): QueryWasmExports | null {
    const q = this.queryEx;
    if (!q) return null;
    if (this.latGen > 0 && this.queryLatGen !== this.latGen) {
      q.ss_plate_changed();
      if (this.sharedRec) {
        if(!q.ss_beach_accept_slot(this.latRecSlot,this.latX0,this.latZ0))throw Error("Invalid shore generation");
        this.queryLatGen = this.latGen;
      } else if (this.latestRecCopy && this.latestRecCopy.byteLength === REC_BYTES) {
        new Uint8Array(q.memory.buffer,q.ss_beach_rec_ptr(),REC_BYTES).set(this.latestRecCopy);
        q.ss_beach_lat_sync_view(this.latX0, this.latZ0);
        this.queryLatGen = this.latGen;
      }
    }
    const fps = world.footprints;
    const rips = world.ripples;
    q.ss_beach_set_world_scalars(
      world.timeS,
      world.sunElev,
      world.sunAzim,
      world.tideM,
      world.windMps,
      world.camYaw,
      world.camPitch,
      world.camY,
      fps.length >>> 0,
      rips.length >>> 0,
      world.frameId >>> 0,
    );
    for (let i = 0; i < fps.length && i < MAX_FOOTPRINTS; i++) {
      const f = fps[i];
      q.ss_beach_set_footprint(i, f.x, f.z, f.radius, f.depth);
    }
    for (let i = 0; i < rips.length && i < MAX_RIPPLES; i++) {
      const r = rips[i];
      q.ss_beach_set_ripple(i, r.x, r.z, r.t0, r.amp);
    }
    q.ss_beach_set_seed(Number(seed & 0xffffffffn) >>> 0, Number((seed >> 32n) & 0xffffffffn) >>> 0);
    new Float32Array(q.memory.buffer, q.ss_beach_fp_keep_ptr(), MAX_FOOTPRINTS).set(this.fpKeep);
    return q;
  }

  get latticeGen(): number { return this.latGen; }
  get latticeX0(): number { return this.latX0; }
  get latticeZ0(): number { return this.latZ0; }

  publishedSkin(): Float32Array | null {
    if (this.latGen <= 0) return null;
    const words = 512 * 256 * 4;
    if (this.sharedRec) {
      return new Float32Array(this.sharedRec, this.recOffsets[this.latRecSlot], words);
    }
    const v = this.latestRecCopy;
    if (!v || v.byteLength !== REC_BYTES) return null;
    return new Float32Array(v.buffer, v.byteOffset, words);
  }

  /** Read one water column from the last published reconstruction.
   * Keep the same world coordinates while time runs under the finger.
   * The writer is filling the other slot. No full-frame readback. */
  depthAt(x: number, z: number): number | null {
    const i=Math.floor((x-this.latX0)*10), j=Math.floor((z-this.latZ0)*10);
    if(!Number.isFinite(i+j) || i<0 || j<0 || i>=512 || j>=256) return null;
    const index=(j*512+i)*4+1;
    if(this.sharedRec) return new Float32Array(this.sharedRec,this.recOffsets[this.latRecSlot]+4*index,1)[0];
    const v=this.latestRecCopy;
    if(!v || v.byteLength!==REC_BYTES) return null;
    return new Float32Array(v.buffer,v.byteOffset+4*index,1)[0];
  }

  sandRemaining(index: number): number { return this.fpKeep[index]??0; }

  pickSurface(
    nx: number,
    ny: number,
    width: number,
    height: number,
    world: BeachWorldState,
    seed: bigint,
  ): BeachPickResult {
    const hit=this.optics.pick(nx,ny);
    if(hit)return hit;
    const q = this.syncQueryInstance(world, seed);
    if (!q) return { hitKind: 0, x: 0, y: 0, z: 0 };
    const uNdc = nx * 2 - 1;
    const vNdc = 1 - ny * 2;
    const hk = q.ss_beach_pick(uNdc, vNdc, Math.max(1, width | 0), Math.max(1, height | 0));
    const dv = new DataView(q.memory.buffer, q.ss_beach_pick_out_ptr(), 16);
    const kind = hk === 1 ? 1 : hk === 2 ? 2 : 0;
    return {
      hitKind: kind,
      x: dv.getFloat32(4, true),
      y: dv.getFloat32(8, true),
      z: dv.getFloat32(12, true),
    };
  }

  probeParticle(
    id: bigint,
    world: BeachWorldState,
    seed: bigint,
  ): ProbedBeachParticle | null {
    if (id < 0n || id >= ADDRESSABLE_PARTICLES) return null;
    const q = this.syncQueryInstance(world, seed);
    if (!q) return null;
    const lo = Number(id & 0xffffffffn) >>> 0;
    const hi = Number((id >> 32n) & 0xffffffffn) >>> 0;
    const rc = q.ss_beach_probe_particle(lo, hi);
    if (rc !== 0) return null;
    const dv = new DataView(q.memory.buffer, q.ss_beach_probe_out_ptr(), 56);
    const pid = (BigInt(dv.getUint32(4, true)) << 32n) | BigInt(dv.getUint32(0, true));
    const kindCode = dv.getUint32(8, true) === 0 ? 0 : 1;
    return {
      particleId: pid,
      kind: kindCode === 0 ? "quartz_sand_grain" : "ocean_water_parcel",
      kindCode,
      flags: dv.getUint32(12, true),
      px: dv.getFloat32(16, true),
      py: dv.getFloat32(20, true),
      pz: dv.getFloat32(24, true),
      nx: dv.getFloat32(28, true),
      ny: dv.getFloat32(32, true),
      nz: dv.getFloat32(36, true),
      vx: dv.getFloat32(40, true),
      vy: dv.getFloat32(44, true),
      vz: dv.getFloat32(48, true),
      albedoOrDepth: dv.getFloat32(52, true),
    };
  }

  /** Invalidates any in-flight or settled plate (used on preset/camera/time/lane changes). */
  moveWindow():void {
    // a worker from a different window cannot supply a visible strip.
    if(this.frameInFlight && this.activeUsesShared){
      this.sharedRgba=null;this.sharedRgbaView=null;
    }
    this.hasCompletedFrame=false;
    this.invalidatePlate();
  }

  invalidatePlate(): void {
    this.frameSeq++;
    this.frameInFlight = false;
    this.presentedStageVal = 0;
    this.plateDigestVal = "";
    this.lastContentKey = "";
  }

  /**
   * Used during continuous pointer drag: immediately preempts slow Stage 1/2 plates while allowing
   * a fast in-flight Stage 0 interactive frame to finish so camera orbit never starves.
   */
  markInteractiveDirty(): void {
    if (this.frameInFlight && this.activeStage > 0) {
      this.frameSeq++;
      this.frameInFlight = false;
    }
    this.presentedStageVal = 0;
    this.plateDigestVal = "";
    this.lastContentKey = "";
  }

  private ensureSharedRgba(byteLength: number): SharedArrayBuffer | null {
    if (!supportsSharedBeachSlab() || byteLength <= 0) return null;
    if (!this.sharedRgba || this.sharedRgba.byteLength < byteLength) {
      this.sharedRgba = new SharedArrayBuffer(byteLength);
      this.sharedRgbaView = new Uint8ClampedArray(this.sharedRgba);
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
    if (this.presentCanvas.width !== w || this.presentCanvas.height !== h || this.presentW !== w || this.presentH !== h) {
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

  private handleRenderMessage(msg: RenderLaneMessage): void {
    if (!msg) return;
    if (msg.type === "ready") {
      this.readyCount++;
      if (this.readyCount === this.workers.length) {
        if (this.laneReconfigWaiters.length > 0) {
          const list = this.laneReconfigWaiters;
          this.laneReconfigWaiters = [];
          for (const fn of list) fn(this.readyCount);
        }
        window.setTimeout(() => {
          if (!this.disposed) this.onFrameCompleted?.();
        }, 0);
      }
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
        this.assemble32.fill(0xff000000, y0 * w, y1 * w);
      }
    }

    this.bandsDone++;
    if (this.bandsDone >= this.bandQueue.length) {
      this.frameInFlight = false;
      const totalBytes = this.activeW * this.activeH * 4;
      if (this.activeUsesShared && this.sharedRgbaView) {
        this.assembleImg.data.set(this.sharedRgbaView.subarray(0, totalBytes));
      }


      if (this.ensurePresentCanvas(this.activeW, this.activeH) && this.presentCtx) {
        this.presentCtx.putImageData(this.assembleImg, 0, 0);
        this.hasCompletedFrame = true;
        this.completedFrames++;
        this.presentedStageVal = this.activeStage;
        this.presentedSceneGen = this.activeSceneGen;
        this.presentedLatGen = this.activeLatGen;
        this.plateDigestVal =
          this.activeStage === 2 ? computePlateDigest(this.assembleImg.data) : "";
        this.notifyReadyWaiters();
        this.notifyStage2Waiters();
        window.setTimeout(() => {
          if (!this.disposed) this.onFrameCompleted?.();
        }, 0);
      }
      return;
    }

    if (lane >= 0 && lane < this.activeDispatchLanes) {
      this.handOutBand(lane);
    }
  }

  /** Blits the latest completed plate onto ctx immediately (prevents black flashes on resize/split toggle). */
  blitLatest(ctx: NativePlate, backingW: number, backingH: number): boolean {
    if (!this.hasCompletedFrame || !this.presentCanvas) return false;
    if (this.presentW !== backingW || this.presentH !== backingH) return false;
    return ctx.copy(this.presentCanvas,this.completedFrames);
  }

  // The presentation writer and its worker fallback share one native
  // raster. Every ray and every pick uses these same address bounds.
  renderOrBlit(
    ctx: NativePlate,
    backingW: number,
    backingH: number,
    input: BeachRenderFrameInput,
  ): boolean {
    // No surface can consume a frame while WebGL is lost. Keep the
    // physical clock and any existing workers. Never open a second
    // renderer for the interval before context restoration.
    if (this.optics.interrupted) return false;
    const rw=ctx.outputWidth,rh=ctx.outputHeight;
    if (!this.optics.available && this.initialized && !this.workers.length)
      this.spawnRenderWorkers(this.resolveTargetLaneCount());
    if (!this.isWasmReady || this.latGen === 0) {
      return this.blitLatest(ctx,rw,rh);
    }

    const nativeW=backingW,nativeH=backingH;
    if (this.optics.compiling) return false;
    const contentKey = `${ctx.generation}|${ctx.windowId}|${this.latGen}|${nativeW}x${nativeH}|${worldSignature(
      input.world,
      input.seed,
      this.fpKeep,
    )}`;

    const contentChanged = contentKey !== this.lastContentKey;
    if (contentChanged) {
      this.lastContentKey = contentKey;
      this.sceneGen++;
      this.plateDigestVal = "";
    }

    if(this.optics.available){
      if (!contentChanged && this.hasCompletedFrame && this.presentedLatGen===this.latGen &&
          (!input.isRest || this.presentedStageVal===2)) return true;
      const q=this.syncQueryInstance(input.world,input.seed);
      q?.ss_beach_prepare_frame(nativeW,nativeH);
      if(q && this.optics.draw(q,nativeW,nativeH)){
        this.activeFrameId=++this.frameSeq;
        this.frameInFlight=false;
        this.presentW=rw;
        this.presentH=rh;
        this.hasCompletedFrame=true;
        this.presentedStageVal=input.isRest?2:0;
        this.presentedSceneGen=this.sceneGen;
        this.presentedLatGen=this.latGen;
        this.completedFrames++;
        if(input.isRest) this.plateDigestVal=computePlateDigest(ctx.read());
        this.notifyReadyWaiters();
        this.notifyStage2Waiters();
        return true;
      }
    }

    if (this.optics.interrupted) return false;
    if (!this.workers.length) this.spawnRenderWorkers(this.resolveTargetLaneCount());
    if (!this.workers.length || this.readyCount !== this.workers.length) return false;
    // Active motion or content change preempts any in-flight high-res stage 1/2 render immediately
    if (this.frameInFlight && (!input.isRest || contentChanged) && this.activeStage > 0) {
      this.frameSeq++;
      this.frameInFlight = false;
    }

    if (!this.frameInFlight) {
      if (!input.isRest) {
        const alreadyRenderedThisMotion =
          this.hasCompletedFrame &&
          this.presentedSceneGen === this.sceneGen &&
          this.presentedLatGen === this.latGen;
        if (!alreadyRenderedThisMotion) {
          this.dispatchFrame(input,0,nativeW,nativeH,rw,rh);
        }
      } else {
        const alreadyNativeAndFresh =
          this.hasCompletedFrame &&
          this.presentedStageVal === 2 &&
          this.presentW === rw &&
          this.presentH === rh &&
          this.presentedSceneGen === this.sceneGen &&
          this.presentedLatGen === this.latGen &&
          this.plateDigestVal !== "" &&
          !contentChanged;

        if (!alreadyNativeAndFresh) {
          this.dispatchFrame(input,2,nativeW,nativeH,rw,rh);
        }
      }
    }

    return this.blitLatest(ctx,rw,rh);
  }

  private dispatchFrame(input: BeachRenderFrameInput, stage: 0 | 2, fullW:number, fullH:number, rw:number, rh:number): void {
    const nWorkers = this.workers.length;
    if (nWorkers === 0) return;

    if (!this.assembleImg || this.assembleImg.width !== rw || this.assembleImg.height !== rh) {
      this.assembleImg = new ImageData(rw, rh);
      this.assemble32 = new Uint32Array(this.assembleImg.data.buffer);
    }

    const sharedRgba = this.ensureSharedRgba(rw * rh * 4);
    const {originX,originY}=this.optics;
    const plan = planBeachBands(fullH,originY,rh);

    this.activeFrameId = ++this.frameSeq;
    this.activeW = rw;
    this.activeH = rh;
    this.activeStage = stage;
    this.activeSceneGen = this.sceneGen;
    this.activeLatGen = this.latGen;
    this.activeUsesShared = sharedRgba !== null;
    this.bandQueue = plan.bands;
    this.bandCursor = 0;
    this.bandsDone = 0;
    this.frameInFlight = true;

    const aaEnable = stage >= 1;
    // Use up to 3 render lanes during live Stage-0 motion so 3-band lattice workers hold
    // exact 120 Hz while live Stage-0 renders smoothly at >= 10 fps; Stage 1/2 use every lane.
    const useLanes =
      stage === 0 && this.simHelpers.length > 0
        ? Math.max(1, Math.min(nWorkers, 3))
        : nWorkers;
    this.activeDispatchLanes = useLanes;

    const worldCopy = cloneWorldForTransfer(input.world);
    const seedLo = Number(input.seed & 0xffffffffn) >>> 0;
    const seedHi = Number((input.seed >> 32n) & 0xffffffffn) >>> 0;
    const fpKeepCopy = new Float32Array(this.fpKeep);

    for (let i = 0; i < useLanes; i++) {
      const recycleBuffer = this.activeUsesShared ? undefined : this.transferRing.takeForLane(i);
      const payload = {
        type: "frame",
        frameId: this.activeFrameId,
        width: rw,
        height: rh,
        fullW,fullH,originX,originY,period:plan.rows,
        aaEnable,
        world: worldCopy,
        seedLo,
        seedHi,
        fpKeep: fpKeepCopy,
        latGen: this.latGen,
        recSlot: this.latRecSlot,
        recCopy: this.sharedRec ? null : this.latestRecCopy,
        x0: this.latX0,
        z0: this.latZ0,
        sharedRgba,
        sceneGen: this.sceneGen,
        ...(recycleBuffer ? { recycleBuffer } : {}),
      };
      if (recycleBuffer) {
        this.workers[i].postMessage(payload, [recycleBuffer]);
      } else {
        this.workers[i].postMessage(payload);
      }
    }

    for (let depth = 0; depth < PIPELINE_DEPTH; depth++) {
      for (let i = 0; i < useLanes; i++) this.handOutBand(i);
    }
  }

  // A new program may reuse these physical pages only after every writer
  // has left. First drain the producer, then release the sleeping bands.
  async releaseStage():Promise<void>{
    this.retiring=true;
    this.setMachineHeld(true);
    const drain=(w:Worker)=>new Promise<void>((resolve,reject)=>{
      const timer=setTimeout(()=>reject(Error("shore writer did not retire")),5000);
      w.onmessage=e=>{
        if(e.data?.type!=="retired")return;
        clearTimeout(timer);
        resolve();
      };
      w.postMessage({type:"retire"});
    });
    if(this.simWorker)await drain(this.simWorker);
    if(this.control){
      const ctrl=this.control;
      Atomics.store(ctrl,0,99);
      Atomics.add(ctrl,1,1);
      Atomics.notify(ctrl,1,2);
    }
    await Promise.all(this.simHelpers.map(drain));
  }

  dispose(): void {
    this.optics.dispose();
    this.disposed = true;
    this.cancelNext();
    if (this.control) {
      const ctrl=this.control;
      Atomics.store(ctrl, 0, 99);
      Atomics.add(ctrl, 1, 1);
      Atomics.notify(ctrl, 1, 2);
    }
    this.simWorker?.terminate();
    this.simWorker = null;
    for (const hw of this.simHelpers) hw.terminate();
    this.simHelpers = [];
    this.control=null;this.issued=this.issuedKeep=undefined;
    for (const w of this.workers) w.terminate();
    this.workers = [];
    this.readyCount = 0;
    this.frameInFlight = false;
    this.transferRing.clear();
    this.sharedRec = null;
    this.sharedRgba = null;
    this.sharedRgbaView = null;
    this.queryEx = null;
    for (const fn of this.readyWaiters) fn(false);
    this.readyWaiters = [];
    for (const fn of this.stage2Waiters) fn(false);
    this.stage2Waiters = [];
  }
}
