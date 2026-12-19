import {powerMap,isShipPowerKind,powerLens} from "./powerMap";
import {densityOrigin,densityOnset,densityOrbit} from "./caustic";
import {carryOrder,isChild,returnMap,coordinate,onset,shift,origin,chart,opticalOrigin} from "./returnMap";
import {
  PASS_H_PAGE_LEN,
  chartsEqual,
  doubleExpToBigIntQ,
  emptyChart,
  exactFromChart,
  exactToDecimalString,
  exactToDouble,
  regeneratePassHPage,
  streamPassHReferenceOrbit,
  type DyadicChartDescriptor,
  type PassHCheckpoint,
} from "./dyadicChart";
// Build the high-precision reference once per view, then submit the native optical pass.
// SIMD workers handle CPU fallback and the two Metropolis families.

import { rationalOrbit } from "./rational";
import { ParentDensity } from "./parentDensity";
import { compileProgram } from "./worldFiles";
import { NativePlate, type PlateMachine } from "./nativePlate";
import {
  BIG_WORDS,
  FRAC_BITS,
  computeBaseHalfHeight,
  computePixelScaleExp,
  doubleExpToQ736,
  familyIndexOf,
  isMetropolisFamily,
  paletteIndexOf,
  q736ToDouble,
  q736ToWords,
  type FractalFamilyId,
  type PaletteId,
} from "./landmarks";

export type BrotBackendKind = "wasm-simd" | "fallback" | "booting";

export interface PixelProbeResult {
  readonly re: string;
  readonly im: string;
  readonly iter: number;
  readonly escaped: boolean;
  readonly smooth: number;
}

export interface BrotFrameInput {
  readonly cssWidth: number;
  readonly cssHeight: number;
  readonly dpr: number;
  readonly family: FractalFamilyId;
  readonly palette: PaletteId;
  readonly landmarkId: string;
  readonly centerReQ: bigint;
  readonly centerImQ: bigint;
  readonly log10Zoom: number;
  readonly maxIter: number;
  readonly juliaRe: number;
  readonly juliaIm: number;
  readonly power: number;
  readonly novaFlag: boolean;
  readonly exposure: number;
  readonly phaseShift: number;
  readonly metroSeedBase: number;
  readonly isInteractive: boolean;
  readonly isAnimating?: boolean;
  readonly dyadicChart?: DyadicChartDescriptor;
}

export interface BrotWasmExports extends PlateMachine {
  readonly memory: WebAssembly.Memory;
  br_site_open():number;
  ss_v12_rgba_ptr():number;
  ss_brot_uniforms_ptr(): number;
  ss_brot_center_re_ptr(): number;
  ss_brot_center_im_ptr(): number;
  ss_brot_ref_orbit_ptr(): number;
  br_rational(count:number): number;
  ss_brot_bla_ptr(): number;
  ss_brot_probe_out_ptr(): number;
  ss_brot_rgba_ptr(byteLen: number): number;
  ss_brot_tonemap_slab_ptr(floatCount: number): number;
  ss_brot_density_ptr(floatCount: number): number;
  ss_brot_working_slab_bytes(): number;
  ss_plate_refine(refine: number): void;
  ss_v12_registers(): number;
  ss_brot_visit_ptr(bytes:number): number;
  br_visit_init(base:number,reg:number): void;
  br_visit_need(base:number): number;
  br_visit_commit(base:number,reg:number,capacity:number): number;
  br_visit_fraction(f:number):number;
  br_hold_begin(reg:number,u:number,v:number,x:number,y:number,left:number,width:number,follow:number):void;
  br_hold_dx():bigint;
  br_hold_dy():bigint;
  br_hold_anchor(base:number):number;
  br_hold_read(i:number):number;
  br_hold_focus_due(reg:number):number;
  br_hold_focus(reg:number,found:number):void;
  br_hold_x(x:number,left:number,width:number):number;
  br_hold_slide(reg:number,x:number,y:number,left:number,width:number,height:number,bottom:number,viewport:number,anchor:number,limit:number):number;
  br_hold_arrive(rounded:number):number;
  br_hold_display(reg:number,remainingMs:number):number;
  br_hold_commit(base:number,reg:number,capacity:number,log:number,log2Base:number,width:number,height:number,mant:number,exp:number):number;
  br_visit_steer(base:number,reg:number,capacity:number,t:number,speed:number,drive:number,x:number,y:number,log2Base:number,log:number,mant:number,exp:number,anchor:number): number;
  br_visit_flight(base:number,reg:number,capacity:number,t:number,speed:number,drive:number,observed:number,anchor:number): number;
  br_visit_pin(base:number,reg:number,capacity:number): number;
  br_visit_ticket(base:number,index:number): number;
  br_visit_open(base:number,reg:number,ticket:number,capacity:number): number;
  br_visit_cross(base:number,reg:number,direction:number): number;
  br_visit_walk(base:number,reg:number,direction:number,count:number): number;
  br_visit_phase(base:number,reg:number,count:number,capacity:number): number;
  br_visit_julia(base:number,reg:number,count:number,capacity:number,re:number,im:number,live:number): number;
  br_visit_view(base:number,reg:number,dir:number,part:number):number;
  br_visit_span(base:number,reg:number,count:number): number;
  ss_v12_transition(inverse: number): number;
  ss_v12_reference(family: number, maxIter: number): number;
  ss_brot_ingest_ref_page(family: number, pageIdx: number, pageLen: number, isFinal: number): number;
  ss_brot_load_dyn_page(pageIdx: number, pageLen: number): number;
  ss_brot_missed_page(): number;
  ss_brot_total_ref_len(): number;
  ss_brot_sync_paged_meta(totalLen: number, dynPage: number, tailPage: number, pageBlaCnt: number, blaMode: number): void;
  br_visit_chart_ptr(): number;
  br_visit_chart_next_ptr(): number;
  br_visit_chart_len(): number;
  br_visit_chart_load(srcPtr: number, len: number): number;
  br_visit_need_chart(base: number, nextLen: number): number;
  br_visit_commit_chart(base: number, reg: number, capacity: number, nextLen: number): number;
  ss_brot_prepare_scene(): void;
  ss_brot_render_rows(y0: number, y1: number, rgbaPtr: number): number;
  ss_brot_last_glitch_rebases(): number;
  br_aim(x:number,y:number): number;
  ss_brot_probe_pixel(px: number, py: number): number;
}

interface WorkerMessage {
  readonly type: string;
  readonly frameId?: number;
  readonly sessionId?: number;
  readonly batchId?: number;
  readonly workerId?: number;
  readonly y0?: number;
  readonly y1?: number;
  readonly width?: number;
  readonly stale?: boolean;
  readonly shared?: boolean;
  readonly ptr?:number;
  readonly byteLength?: number;
  readonly buffer?: ArrayBuffer;
  readonly rebases?: number;
  readonly band?: number;
  readonly laneSlot?: number;
  readonly orbits?: number;
  readonly accepted?: number;
  readonly proposals?: number;
  readonly densityBuffer?: ArrayBuffer;
  readonly density?: Float32Array;
}

const UNIFORM_SLOTS = 64;
const REF_MAX_LEN = 8192;
const BLA_MAX_NODES = 2048;
const BLA_NODE_BYTES = 56;
const PIPELINE_DEPTH = 2;

const DIRTY_NONE = 0;
const DIRTY_UNIFORMS = 1;
const DIRTY_REF_BLA = 2;

// Uniform slot indices (matched verbatim to native/softspace_brot.h)
const U_FAMILY = 0;
const U_PALETTE = 1;
const U_WIDTH = 2;
const U_HEIGHT = 3;
const U_CENTER_RE = 4;
const U_CENTER_IM = 5;
const U_LOG10_ZOOM = 6;
const U_HALF_H_BASE = 7;
const U_MAX_ITER = 8;
const U_USE_PERTURB = 9;
const U_JULIA_RE = 10;
const U_JULIA_IM = 11;
const U_POWER = 12;
const U_EXPOSURE = 13;
const U_PHASE_SHIFT = 14;
const U_PSCALE_MANT = 15;
const U_PSCALE_EXP = 16;
const U_REF_LEN = 17;
const U_BLA_NODES = 18;
const U_BLA_LEVELS = 19;
const U_DC_BOUND_MANT = 20;
const U_DC_BOUND_EXP = 21;
const U_NOVA_FLAG = 22;
const U_METRO_BAND = 23;
const U_METRO_MIN_ITER = 24;
const U_METRO_MAX_ITER = 25;
const U_METRO_NORM_R = 29;
const U_METRO_NORM_G = 30;
const U_METRO_NORM_B = 31;
const U_METRO_MONO = 32;
const U_SSAA_GRID = 34;

// 6 fixed logical accumulation slots (2 per band: slots 0/1 = Short, 2/3 = Mid, 4/5 = Long)
// x 24 chunks/slot = 4,608,000 total proposals ALWAYS — bit-identical across 3-worker and 6-worker pools!
const METRO_LOGICAL_SLOTS = 6;
const METRO_CHUNKS_PER_SLOT = 24;
const METRO_SLOT_SPECS = [
  { slot: 0, band: 0, minIter: 45, maxIter: 420, proposals: 52_000 },
  { slot: 1, band: 0, minIter: 45, maxIter: 420, proposals: 52_000 },
  { slot: 2, band: 1, minIter: 420, maxIter: 2200, proposals: 32_000 },
  { slot: 3, band: 1, minIter: 420, maxIter: 2200, proposals: 32_000 },
  { slot: 4, band: 2, minIter: 2200, maxIter: 14000, proposals: 12_000 },
  { slot: 5, band: 2, minIter: 2200, maxIter: 14000, proposals: 12_000 },
] as const;
const METRO_FIXED_TARGET =
  METRO_SLOT_SPECS.reduce((acc, s) => acc + s.proposals, 0) * METRO_CHUNKS_PER_SLOT; // 4,608,000 exact!

export function supportsSharedBrotSlab(): boolean {
  return (
    typeof SharedArrayBuffer !== "undefined" &&
    Boolean((globalThis as { crossOriginIsolated?: boolean }).crossOriginIsolated === true)
  );
}

function planBands(height: number, maxRows = 96): { rows: number; bands: Array<[number, number]> } {
  const h = Math.max(1, Math.floor(height));
  const rows = Math.min(maxRows, Math.max(16, Math.ceil(h / 12)));
  const bands: Array<[number, number]> = [];
  for (let y = 0; y < h; y += rows) bands.push([y, Math.min(h, y + rows)]);
  const mid = h * 0.5;
  bands.sort((a, b) => Math.abs((a[0] + a[1]) * 0.5 - mid) - Math.abs((b[0] + b[1]) * 0.5 - mid));
  return { rows, bands };
}

class TransferRing {
  private readonly pools: ArrayBuffer[][] = [];
  private readonly maxPerLane: number;

  constructor(maxPerLane = PIPELINE_DEPTH + 2) {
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

function hashF64(arr: Float64Array): number {
  const u32 = new Uint32Array(arr.buffer, arr.byteOffset, arr.length * 2);
  let h = 2166136261 >>> 0;
  for (let i = 0; i < u32.length; i++) {
    h ^= u32[i];
    h = Math.imul(h, 16777619) >>> 0;
  }
  return h >>> 0;
}

function estimateChannelNorm(ch: Float32Array): number {
  const len = ch.length;
  const stride = Math.max(1, Math.floor(len / 140_000));
  const samples: number[] = [];
  for (let i = 0; i < len; i += stride) {
    const v = ch[i];
    if (v > 1e-9) samples.push(v);
  }
  if (samples.length === 0) return 1.0;
  samples.sort((a, b) => a - b);
  // High-percentile normalization (99.6th pct of non-zero density) preserves
  // 1:1 core filaments without whiteout and keeps outer background under the obsidian floor
  const idx = Math.min(samples.length - 1, Math.floor(samples.length * 0.996));
  return Math.max(1e-7, samples[idx]);
}

export class SoftspaceBrotPool {
  private workers: Worker[] = [];
  private mainEx: BrotWasmExports | null = null;
  private readyCount = 0;
  private initialized = false;
  private failed = false;
  private disposed = false;

  // Fixed flat interior working Softspace slabs (allocated ONCE, 0 B growth across 1e0..1e150+)
  readonly uniforms = new Float64Array(UNIFORM_SLOTS);
  readonly centerReWords = new Uint32Array(BIG_WORDS);
  readonly centerImWords = new Uint32Array(BIG_WORDS);
  // The vessel owns both tables. Borrow its current memory only at the
  // point of observation. A memory.grow can invalidate an earlier view.
  get refOrbit(): Float64Array {
    const m = this.mainEx;
    return m ? new Float64Array(m.memory.buffer,m.ss_brot_ref_orbit_ptr(),REF_MAX_LEN*2) : new Float64Array(0);
  }
  get blaBytes(): Uint8Array {
    const m = this.mainEx;
    return m ? new Uint8Array(m.memory.buffer,m.ss_brot_bla_ptr(),BLA_MAX_NODES*BLA_NODE_BYTES) : new Uint8Array(0);
  }

  // Reference orbit & BLA state telemetry
  private refCacheKey: readonly [number,bigint,bigint,number,number,number,number] | null = null;
  private refEpoch = 0;
  private refEscaped = false;
  private refOrbitLenVal = 0;
  private blaNodesVal = 0;
  private blaLevelsVal = 0;
  private lastGlitchRebasesVal = 0;
  private activeGlitchRebases = 0;
  private readonly filamentSheets = new Float64Array(64);
  private pagedMeta = { totalLen: 0, dynPage: -1, tailPage: -1, pageBlaCnt: 0, blaMode: 0 };
  private passHState: {
    family: FractalFamilyId;
    power: number;
    qWork: number;
    crWork: bigint;
    ciWork: bigint;
    totalLen: number;
    checkpoints: Map<number, PassHCheckpoint>;
  } | null = null;

  // Offscreen double-buffered plate canvas
  private presentCanvas: HTMLCanvasElement | null = null;
  private presentCtx: CanvasRenderingContext2D | null = null;
  private presentW = 0;
  private presentH = 0;
  private presentedWVal = 0;
  private presentedHVal = 0;
  private hasCompletedFrame = false;
  private completedFrames = 0;
  // Workers write only to the existing offscreen surface. No frame
  // queue or additional pixels. A new writer revokes a pending handoff.
  private readyPlate: {scene:number;stage:0|1|2;settled:boolean;pose?:BrotFrameInput}|null=null;
  private consumePlate(ctx:NativePlate,w:number,h:number,input:BrotFrameInput): void {
    const ready=this.readyPlate;
    this.readyPlate=null;
    if(!this.presentCanvas || this.presentW!==w || this.presentH!==h)return;
    if(!ready){
      // Uncovering a settled field needs only a new native intersection.
      if(ctx.exposed && this.settledVal && !this.frameInFlight &&
         this.presentedSceneGen===this.sceneGen && ctx.copy(this.presentCanvas,this.completedFrames+1))
        this.completedFrames++;
      return;
    }
    const current=ready.scene===this.sceneGen;
    // An input can arrive between a completed pose and the next display.
    // Show that motion sample once. It cannot settle a later observation.
    const p=ready.pose;
    if(!current && (!(input.isInteractive || input.isAnimating) || !p ||
       p.family!==input.family || p.palette!==input.palette || p.landmarkId!==input.landmarkId ||
       p.exposure!==input.exposure || p.dpr!==input.dpr || p.cssWidth!==input.cssWidth ||
       p.cssHeight!==input.cssHeight))return;
    if(!ctx.copy(this.presentCanvas,this.completedFrames+1))return;
    this.completedFrames++;
    this.hasCompletedFrame=true;
    this.presentedWVal=w;
    this.presentedHVal=h;
    this.presentedSceneGen=ready.scene;
    this.presentedStageVal=ready.stage;
    this.settledVal=current && ready.settled;
    if(current)this.notifyWaiters();
  }
  private presentedStageVal: 0 | 1 | 2 = 0;
  private presentedSceneGen = -1;
  private settledVal = false;
  private workerPrepGen = 0;

  // Escape-time / tonemap strip dispatch state
  private frameSeq = 0;
  private activeFrameId = 0;
  private activeW = 0;
  private activeH = 0;
  private activeStage: 0 | 1 | 2 = 0;
  private activeSceneGen = -1;
  private movingOrbit:BrotFrameInput|null=null;
  private activeUsesShared = false;
  private activeMode: "escape" | "tonemap" = "escape";
  private frameInFlight = false;
  private bandQueue: Array<[number, number]> = [];
  private bandCursor = 0;
  private bandsDone = 0;
  private assembleImg: ImageData | null = null;
  private assemble32: Uint32Array | null = null;
  private sharedRgba: SharedArrayBuffer | null = null;
  private sharedRgbaView: Uint8ClampedArray | null = null;
  private readonly transferRing = new TransferRing();

  // Progressive dirtyMask / sceneGen tracking
  private lastContentKey: {generation:number; w:number; h:number; pose:BrotFrameInput} | null = null;
  private lastUniformHash = 0;
  private lastRefSentKey: readonly [number,bigint,bigint,number,number,number,number] | null = null;
  private lastRefSentEpoch = -1;
  private sceneGen = 0;
  private lastDispatchedW = 0;
  private lastDispatchedH = 0;
  private restStageDispatched: 0 | 1 | 2 = 0;

  // Metropolis-Hastings 3-band Nebulabrot/Buddhabrot session state (outside working slab)
  private metroSessionSeq = 0;
  private metroSessionId = 0;
  private metroKey = "";
  private metroVisualKey = "";
  private metroW = 0;
  private metroH = 0;
  private metroWavesDone = 0;
  private metroWavesTotal = METRO_CHUNKS_PER_SLOT;
  private metroWaveInFlight = false;
  private metroWaveReplies = 0;
  private metroNeedsTonemap = false;
  private metroPendingFinalTonemap = false;
  private metroSamplesVal = 0;
  private metroProposalsVal = 0;
  private metroAcceptedVal = 0;
  private metroTargetVal = 0;
  private metroLastInput: BrotFrameInput | null = null;
  // A grant is valid from the last batch reply until the next batch.
  private readonly densities: Array<Float32Array | undefined> = new Array(METRO_LOGICAL_SLOTS);
  private frozenEven: Float32Array | null = null;
  private waveMask = 0;
  private sharedPlanar: SharedArrayBuffer | null = null;
  private planarView: Float32Array | null = null;

  // Waiters for Stage 1 / Stage 2 plate readiness bound to the exact sceneGen active at wait time
  private waiters: Array<{ minGen: number; targetStage: 1 | 2; resolve: (ok: boolean) => void }> = [];

  constructor() {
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

  /** Host buffers and the separate native reference workspace. Excludes
   * browser, display, worker and driver allocations. */
  getSlabBreakdown(): Record<string, number> {
    return {
      brotUniforms: this.uniforms.byteLength,
      centerReLimbs: this.centerReWords.byteLength,
      centerImLimbs: this.centerImWords.byteLength,
      // Separate host allocations only. ss_brot_working_slab_bytes
      // already includes g_ref_orbit and g_bla_nodes.
      deepRefOrbit: 0,
      deepBlaTable: 0,
      nativeOrbitAndTables: this.mainEx?.ss_brot_working_slab_bytes() ?? 0,
    };
  }

  get workingSlabBytes(): number {
    return Object.values(this.getSlabBreakdown()).reduce((sum, bytes) => sum + bytes, 0);
  }

  get backend(): BrotBackendKind {
    if (this.isWasmReady) return "wasm-simd";
    if (this.failed) return "fallback";
    return "booting";
  }

  get isWasmReady(): boolean {
    return (
      this.initialized &&
      this.mainEx !== null &&
      !this.failed
    );
  }

  get workersReady(): number {
    return this.readyCount;
  }

  get sharedSlabActive(): boolean {
    return supportsSharedBrotSlab();
  }

  get presentedStage(): 0 | 1 | 2 {
    return this.presentedStageVal;
  }

  get plateWidth(): number {
    return this.presentedWVal;
  }

  get plateHeight(): number {
    return this.presentedHVal;
  }

  get framesRendered(): number {
    return this.completedFrames;
  }

  get isSettled(): boolean {
    return this.settledVal;
  }

  get refOrbitLen(): number {
    return this.refOrbitLenVal;
  }

  get blaNodes(): number {
    return this.blaNodesVal;
  }

  get glitchRebases(): number {
    return this.lastGlitchRebasesVal;
  }

  get metropolisSamples(): number {
    return this.metroSamplesVal;
  }

  get metropolisTarget(): number {
    return this.metroTargetVal;
  }

  get metropolisAcceptRate(): number {
    return this.metroProposalsVal > 0 ? this.metroAcceptedVal / this.metroProposalsVal : 0;
  }

  /** Synchronously invalidate settled status AND cancel any stale in-flight worker frame on scene change (F2). */
  invalidateScene(keepMetroDensity = false): void {
    this.sceneGen++;
    this.workerPrepGen++;
    // Preserve one native sample in progress during a continuous flight.
    // Its original pose and generation travel with it. A changed family,
    // size or release supersedes the sample before the next presentation.
    if(!this.frameInFlight || !this.movingOrbit || this.activeMode!=="escape"){
      this.activeFrameId = ++this.frameSeq;
      this.frameInFlight = false;
      this.movingOrbit=null;
    }
    this.settledVal = false;
    this.presentedStageVal = 0;
    // The old plate is still on screen until the next submission.
    // Its generation and stage, rather than its size, signal staleness.
    this.restStageDispatched = 0;
    this.lastContentKey = null;
    this.metroNeedsTonemap = false;
    this.metroPendingFinalTonemap = false;
    // one in-flight motion exposure may finish. renderOrBlit checks its
    // family, pose and gesture before admitting a single presentation.
    if(this.motionFold && !this.motionFold.complete && this.fold)return;
    if (!keepMetroDensity) {
      this.fold?.stop();
      this.fold=null;this.motionFold=null;
      this.densities.fill(undefined);
      this.frozenEven=null;
      this.metroSessionId = ++this.metroSessionSeq;
      this.metroKey = "";
      this.metroVisualKey = "";
      this.metroWavesDone = 0;
      this.metroWaveInFlight = false;
      this.metroWaveReplies = 0;
      this.metroSamplesVal = 0;
      this.metroProposalsVal = 0;
      this.metroAcceptedVal = 0;
    }
  }

  private isSceneReadyFor(minGen: number, targetStage: 1 | 2): boolean {
    if (!this.hasCompletedFrame) return false;
    if (this.presentedSceneGen < minGen || this.presentedSceneGen !== this.sceneGen) return false;
    if (this.presentedStageVal < targetStage) return false;
    if (targetStage >= 2 && !this.settledVal) return false;
    if (this.metroKey !== "" && targetStage >= 2) {
      if (this.metroWavesDone < this.metroWavesTotal || this.metroSamplesVal < this.metroTargetVal) {
        return false;
      }
    }
    return true;
  }

  waitForPlateReady(timeoutMs = 15000, targetStage: 1 | 2 = 2): Promise<boolean> {
    const wantGen = this.sceneGen;
    if (this.isSceneReadyFor(wantGen, targetStage)) {
      return Promise.resolve(true);
    }
    return new Promise<boolean>((resolve) => {
      let done = false;
      const finish = (ok: boolean): void => {
        if (done) return;
        done = true;
        resolve(ok);
      };
      this.waiters.push({ minGen: wantGen, targetStage, resolve: finish });
      window.setTimeout(() => {
        finish(this.isSceneReadyFor(wantGen, targetStage));
      }, timeoutMs);
    });
  }

  private notifyWaiters(): void {
    if (!this.hasCompletedFrame || this.waiters.length === 0) return;
    const keep: typeof this.waiters = [];
    for (const w of this.waiters) {
      if (this.isSceneReadyFor(w.minGen, w.targetStage)) w.resolve(true);
      else keep.push(w);
    }
    this.waiters = keep;
  }

  readonly optics = new NativePlate();
  onMachine?: (machine: BrotWasmExports, mod: WebAssembly.Module, bytes: ProgramSource) => void;
  private strip:ImageData|null=null;
  private work=0;
  private bank=0;
  private fold:ParentDensity|null=null;
  private motionFold:{scene:number;pose:BrotFrameInput;complete:boolean}|null=null;
  private retiring?:Promise<void>;

  drained(){return this.retiring ?? Promise.resolve()}

  private startLanes?: () => void;
  private async boot(): Promise<void> {
    // Back detaches the stage while bytes may still be arriving. Keep
    // the owner that began this visit across all asynchronous work.
    const stage=window.__aquariusStage;
    try {
      const base = typeof document !== "undefined" ? document.baseURI : window.location.href;
      const workerUrl = new URL(import.meta.env.VITE_BROT_LANE, base).href;
      const program=await (stage?.acquire() ?? compileProgram("space/softspace_brot.wasm"));
      const {mod,bytes}=program;
      if (this.disposed) return;

      const mainInst = "instance" in program ? program.instance : await WebAssembly.instantiate(mod, {});
      if(this.disposed)return;
      this.mainEx = mainInst.exports as unknown as BrotWasmExports;
      if((bytes as ProgramSource).attached){
        this.work=this.mainEx.br_site_open();
        this.bank=this.mainEx.ss_v12_rgba_ptr();
        if(!this.work||!this.bank)throw Error("Brot site layout");
      }
      this.onMachine?.(this.mainEx, mod, bytes);
      if (this.disposed) return;

      this.startLanes = () => {
        if(this.retiring)return;
        const cores =
          typeof navigator !== "undefined" && navigator.hardwareConcurrency
            ? navigator.hardwareConcurrency
            : 4;
        // Multiple of 3 so all 3 Nebulabrot escape bands receive balanced dedicated workers
        const numWorkers = cores >= 6 ? 6 : 3;
        this.transferRing.ensureLanes(numWorkers);

        for (let i = 0; i < numWorkers; i++) {
          const w = new Worker(window.__aquariusStage?.worker?.(workerUrl)??workerUrl);
          w.onmessage = (ev) => {
            if(ev.data.type!=="folded")this.handleWorkerMessage(ev.data as WorkerMessage);
          };
          w.onerror = () => {
            this.failed = true;
          };
          w.postMessage({ type: "init", workerId: i, module: mod, memory:this.work?this.mainEx!.memory:undefined, bank:this.bank });
          this.workers.push(w);
        }
      };
      this.initialized = true;
    } catch {
      this.failed = true;
    }
  }

  private ensureSharedRgba(byteLength: number): SharedArrayBuffer | null {
    if (!supportsSharedBrotSlab() || byteLength <= 0) return null;
    if (!this.sharedRgba || this.sharedRgba.byteLength < byteLength) {
      this.sharedRgba = new SharedArrayBuffer(byteLength);
      this.sharedRgbaView = new Uint8ClampedArray(this.sharedRgba);
    }
    return this.sharedRgba;
  }

  private ensureMetroBuffers(w: number, h: number): void {
    const size = 3 * w * h;
    // Never change a source in use by a tone strip, or the even result
    // while the same three machines are accumulating their odd slots.
    if (this.planarView && this.planarView.length >= size &&
        this.planarView !== this.frozenEven && !(this.frameInFlight && this.activeMode === "tonemap")) return;
    this.sharedPlanar = supportsSharedBrotSlab() ? new SharedArrayBuffer(4 * size) : null;
    this.planarView = this.sharedPlanar ? new Float32Array(this.sharedPlanar) : new Float32Array(size);
  }

  private publishesDensity(wave:number): boolean {
    return wave===1 || wave===this.metroWavesTotal || wave % Math.max(6,Math.floor(this.metroWavesTotal/4))===0;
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

  private x=0;
  private y=0;
  private width=0;
  private height=0;
  project(x:number,y:number,w:number,h:number):void {
    if(this.x===x && this.y===y && this.width===w && this.height===h)return;
    this.x=x;this.y=y;this.width=w;this.height=h;
    this.readyPlate=null;
    // The full camera can stay still while browser magnification pans.
    // A new output window needs the same trajectories and exposure.
    this.invalidateScene(true);
    if(this.fold && this.ensurePresentCanvas(w,h))this.fold.project(x,y,w,h);
  }
  private output?:{cssW:number;cssH:number;dpr:number;w:number;h:number};
  drawable(cssW:number,cssH:number,dpr:number,w:number,h:number):void {
    this.output={cssW,cssH,dpr,w,h};
  }
  computeTargetDims(
    cssW: number,
    cssH: number,
    dpr: number,
    _stage: 0 | 1 | 2,
  ): { rw: number; rh: number; nativeW: number; nativeH: number } {
    // Stages control convergence and antialiasing. Every stage owns the full device raster.
    // Use one actual lattice for the ray, probe, native plate and all
    // worker bands. Rounding css × dpr can disagree by a physical pixel.
    const out=this.output;
    const measured=out && out.cssW===cssW && out.cssH===cssH && out.dpr===dpr;
    const nativeW = measured ? out.w : Math.max(1, Math.round(cssW * dpr));
    const nativeH = measured ? out.h : Math.max(1, Math.round(cssH * dpr));
    return { rw: measured && this.width ? this.width : nativeW,
             rh: measured && this.height ? this.height : nativeH, nativeW, nativeH };
  }

  private shouldUsePerturbation(family: FractalFamilyId, log10Zoom: number): boolean {
    return ((family==="mandelbrot" || family==="julia" || family==="tricorn" || family==="burning_ship" || family==="multibrot" || family==="newton") && log10Zoom>1.75);
  }

  private packUniformsAndRef(rw: number, rh: number, input: BrotFrameInput): { refChanged: boolean } {
    const u = this.uniforms;
    u.fill(0);
    const famIdx = familyIndexOf(input.family);
    const palIdx = paletteIndexOf(input.palette);
    const usePert = this.shouldUsePerturbation(input.family, input.log10Zoom);
    const baseHalfH = computeBaseHalfHeight(input.family, input.cssWidth, input.cssHeight);
    const chartDesc = input.dyadicChart ?? emptyChart();
    const hasDyadic = chartDesc.depth > 0;
    const ps = computePixelScaleExp(input.family, input.cssWidth, input.cssHeight, rh, input.log10Zoom,
      (!hasDyadic && ((isMetropolisFamily(input.family)&&input.log10Zoom>densityOnset)||(isShipPowerKind(input.family)&&input.log10Zoom>onset)))?this.mainEx?.br_visit_fraction:undefined);
    const base = !hasDyadic && input.family==="mandelbrot" ? opticalOrigin(input.centerReQ,input.centerImQ,input.log10Zoom) : undefined;
    const tail = !hasDyadic ? powerLens(input.family,input.log10Zoom,input.centerReQ,input.centerImQ) : undefined;
    const nested = !!base;
    const re = base?.re ?? tail?.re ?? input.centerReQ;
    const im = base?.im ?? tail?.im ?? input.centerImQ;
    const exactCenter = hasDyadic ? exactFromChart(chartDesc, input.centerReQ, input.centerImQ) : null;

    u[U_FAMILY] = famIdx;
    u[U_PALETTE] = palIdx;
    u[U_WIDTH] = rw;
    u[U_HEIGHT] = rh;
    u[U_CENTER_RE] = exactCenter ? exactToDouble(exactCenter.re, exactCenter.qBits) : q736ToDouble(input.centerReQ);
    u[U_CENTER_IM] = exactCenter ? exactToDouble(exactCenter.im, exactCenter.qBits) : q736ToDouble(input.centerImQ);
    u[U_LOG10_ZOOM] = input.log10Zoom;
    u[U_HALF_H_BASE] = baseHalfH;
    u[U_MAX_ITER] = Math.max(32, Math.round(input.maxIter));
    u[U_USE_PERTURB] = usePert ? 1 : 0;
    u[U_JULIA_RE] = input.juliaRe;
    u[U_JULIA_IM] = input.juliaIm;
    u[U_POWER] = input.power;
    u[U_EXPOSURE] = input.exposure;
    u[U_PHASE_SHIFT] = input.phaseShift;
    u[U_PSCALE_MANT] = ps.mant;
    u[U_PSCALE_EXP] = ps.exp;
    u[U_NOVA_FLAG] = input.novaFlag ? 1 : 0;

    // Frame max |dc| half-diagonal bound for BLA construction
    const halfDiagPx = Math.hypot(rw * 0.5, rh * 0.5) * 1.05;
    const dcLog2 = Math.log2(halfDiagPx * ps.mant) + ps.exp;
    const dcExp = Math.floor(dcLog2);
    const dcMant = Math.pow(2, dcLog2 - dcExp);
    u[U_DC_BOUND_MANT] = dcMant;
    u[U_DC_BOUND_EXP] = dcExp;

    if(isMetropolisFamily(input.family)){
      // When the real axis is in view, its signed pixel displacement
      // sets the conjugate position and decides whether pairing is legal.
      // Keep the leading 53 significant bits even below 2^-53.
      if(!hasDyadic && Math.abs(u[U_CENTER_IM])<=.5*rw*ps.mant*2**ps.exp)
        u[U_CENTER_IM]=Number(input.centerImQ)*2**-FRAC_BITS;
      const words=new Uint32Array(u.buffer,u.byteOffset+39*8,2*BIG_WORDS);
      densityOrbit(u,input.centerReQ,input.centerImQ,chartDesc,this.filamentSheets);
      q736ToWords(input.centerReQ,words,0);
      q736ToWords(input.centerImQ,words,BIG_WORDS);
      if (u[22] === 2 && this.mainEx) {
        new Float64Array(this.mainEx.memory.buffer, this.mainEx.ss_brot_ref_orbit_ptr(), 64).set(this.filamentSheets);
      }
    }
    if(nested)returnMap(u,input.centerReQ,input.centerImQ);
    if(tail)carryOrder(u,powerMap(u,tail,input.centerReQ,input.centerImQ,shift(input.log10Zoom)));
    let refChanged = false;
    if (usePert && this.mainEx) {
      // One orbit serves every pixel in a centered flight. A wider
      // enclosing disk also bounds the BLA error on all smaller disks.
      // Round the radius *out* in binary octaves, never to the nearest
      // zoom. A change of centre always builds a new reference.
      // In the dynamical plane the pixel moves z0. The orbit depends on
      // both components of C at this exact instant, independent of scale.
      const julia=input.family==="julia";
      const bound=tail?-705:nested?-704:julia?0:8*Math.ceil(dcLog2/8);
      const jr=julia?input.juliaRe:(input.family==="multibrot"||input.family==="newton")?input.power:0, ji=julia?input.juliaIm:+input.novaFlag;
      const exactRef = hasDyadic ? exactFromChart(chartDesc, re, im) : { re, im, qBits: FRAC_BITS };
      const prior=this.refCacheKey;
      const key=prior && prior[0]===famIdx && prior[1]===exactRef.re &&
        prior[2]===exactRef.im && prior[3]===bound && prior[4]===jr && prior[5]===ji && prior[6]===exactRef.qBits ? prior :
        [famIdx,exactRef.re,exactRef.im,bound,jr,ji,exactRef.qBits] as const;
      const tangent=input.family==="burning_ship" || input.family==="multibrot" || input.family==="tricorn";
      const bridge=tail&&u[49]?tail.path?.orbit:nested && isChild(base) && u[63]>2 ? base.head.orbit : undefined;
      const nativeMax = REF_MAX_LEN * (tangent && this.optics.available ? 2 : 1);
      const usePassH = !tail && !nested && (hasDyadic || u[U_MAX_ITER] > nativeMax);
      const needed = tail ? (bridge ? bridge.length / 4 : 1)
        : nested ? (bridge ? bridge.length / 4 : 9)
        : (usePassH ? u[U_MAX_ITER] : Math.min(nativeMax, u[U_MAX_ITER]));
      // A rewind can restore a lower iteration limit inside the same
      // octave. A longer reference must not start that frame past its limit.
      if (key !== this.refCacheKey || needed < this.refOrbitLenVal ||
          (!this.refEscaped && needed > this.refOrbitLenVal)) {
        u[U_DC_BOUND_MANT]=1;
        u[U_DC_BOUND_EXP]=bound;
        const mem = this.mainEx.memory.buffer;
        new Float64Array(mem, this.mainEx.ss_brot_uniforms_ptr(), UNIFORM_SLOTS).set(u);
        const refLimit = needed;
        if (usePassH) {
          const ex = this.mainEx;
          const stageSlotOff = 6 * PASS_H_PAGE_LEN * 2;
          const streamRes = streamPassHReferenceOrbit(
            {
              family: input.family,
              exactRe: exactRef.re,
              exactIm: exactRef.im,
              qBits: exactRef.qBits,
              maxIter: refLimit,
              juliaRe: input.juliaRe,
              juliaIm: input.juliaIm,
              power: input.power,
              novaFlag: input.novaFlag,
            },
            (pageIdx, pageLen, isFinal, pageBuf) => {
              const dst = new Float64Array(ex.memory.buffer, ex.ss_brot_ref_orbit_ptr() + stageSlotOff * 8, pageLen * 2);
              dst.set(pageBuf.subarray(0, pageLen * 2));
              ex.ss_brot_ingest_ref_page(famIdx, pageIdx, pageLen, isFinal ? 1 : 0);
            },
          );
          this.passHState = {
            family: input.family,
            power: input.power,
            qWork: streamRes.qWork,
            crWork: streamRes.crWork,
            ciWork: streamRes.ciWork,
            totalLen: streamRes.totalLen,
            checkpoints: streamRes.checkpoints,
          };
          this.refOrbitLenVal = streamRes.totalLen;
          const isReal = input.family === "burning_ship" || input.family === "tricorn";
          const paged = streamRes.totalLen > REF_MAX_LEN;
          const maxPages = isReal ? 256 : 512;
          this.pagedMeta = {
            totalLen: streamRes.totalLen,
            dynPage: paged ? -1 : (streamRes.pageCount > 6 ? 6 : -1),
            tailPage: streamRes.pageCount > 7 ? streamRes.pageCount - 1 : -1,
            pageBlaCnt: paged ? Math.min(maxPages, Math.floor(streamRes.totalLen / PASS_H_PAGE_LEN)) : 0,
            blaMode: isReal ? 2 : 1,
          };
          this.refEscaped = streamRes.escaped;
        } else {
          this.passHState = null;
          const source=base && isChild(base) ? base.core : undefined;
          q736ToWords(source?.re??re, this.centerReWords, 0);
          q736ToWords(source?.im??im, this.centerImWords, 0);
          new Uint32Array(mem, this.mainEx.ss_brot_center_re_ptr(), BIG_WORDS).set(this.centerReWords);
          new Uint32Array(mem, this.mainEx.ss_brot_center_im_ptr(), BIG_WORDS).set(this.centerImWords);

          if(bridge)new Float64Array(mem,this.mainEx.ss_brot_ref_orbit_ptr(),bridge.length).set(bridge);
          this.refOrbitLenVal = input.family==="newton"
            ? this.mainEx.br_rational(rationalOrbit(new Float64Array(mem,this.mainEx.ss_brot_ref_orbit_ptr(),refLimit*2),re,im,input.power,input.novaFlag))
            : this.mainEx.ss_v12_reference(famIdx, refLimit) >>> 0;
          this.refEscaped=this.refOrbitLenVal<refLimit;
          const freshBla = new Float64Array(this.mainEx.memory.buffer, this.mainEx.ss_brot_uniforms_ptr(), UNIFORM_SLOTS)[U_BLA_NODES];
          const isReal = input.family === "burning_ship" || input.family === "tricorn";
          this.pagedMeta = {
            totalLen: this.refOrbitLenVal,
            dynPage: -1,
            tailPage: -1,
            pageBlaCnt: 0,
            blaMode: freshBla > 0.5 ? (isReal ? 2 : 1) : 0,
          };
        }
        const freshU = new Float64Array(this.mainEx.memory.buffer, this.mainEx.ss_brot_uniforms_ptr(), UNIFORM_SLOTS);
        this.blaNodesVal = Math.round(freshU[U_BLA_NODES]);
        this.blaLevelsVal = Math.round(freshU[U_BLA_LEVELS]);
        this.refEpoch++;
        this.refCacheKey = key;
        refChanged = true;
      }
      u[U_REF_LEN] = this.refOrbitLenVal;
      u[U_BLA_NODES] = this.blaNodesVal;
      u[U_BLA_LEVELS] = this.blaLevelsVal;
    } else if (!usePert) {
      this.refCacheKey=null;
      this.passHState=null;
      this.refOrbitLenVal = 0;
      this.blaNodesVal = 0;
      this.blaLevelsVal = 0;
      this.pagedMeta = { totalLen: 0, dynPage: -1, tailPage: -1, pageBlaCnt: 0, blaMode: 0 };
    }

    return { refChanged };
  }

  private servicePageMiss(): boolean {
    const ex = this.mainEx;
    const st = this.passHState;
    if (!ex || !st) return false;
    const pg = ex.ss_brot_missed_page();
    if (pg < 0) return false;
    const cp = st.checkpoints.get(pg);
    if (!cp) return false;
    const maxSteps = Math.min(PASS_H_PAGE_LEN, st.totalLen - pg * PASS_H_PAGE_LEN);
    if (maxSteps <= 0) return false;
    const slotOff = 6 * PASS_H_PAGE_LEN * 2;
    const dst = new Float64Array(ex.memory.buffer, ex.ss_brot_ref_orbit_ptr() + slotOff * 8, maxSteps * 2);
    const len = regeneratePassHPage(st.family, st.power, st.qWork, st.crWork, st.ciWork, cp.zr, cp.zi, maxSteps, dst);
    if (len <= 0) return false;
    ex.ss_brot_load_dyn_page(pg, len);
    this.pagedMeta.dynPage = pg;
    return true;
  }

  /** Exact synchronous per-pixel probe matching WASM perturbation+BLA+rebasing math to the exact device pixel. */
  aim(nx:number,ny:number,input:BrotFrameInput) {
    const ex=this.mainEx;
    // A density plate integrates visits. It has no escape boundary to
    // steer towards. Preserve the exact selected orbit window in that case.
    if(!ex || isMetropolisFamily(input.family))return null;
    const {nativeW:w,nativeH:h}=this.computeTargetDims(input.cssWidth,input.cssHeight,input.dpr,2);
    const aimInput = (input.dyadicChart && input.dyadicChart.depth > 0)
      ? { ...input, maxIter: Math.min(input.maxIter, 2048) }
      : input;
    this.packUniformsAndRef(w,h,aimInput);
    new Float64Array(ex.memory.buffer,ex.ss_brot_uniforms_ptr(),UNIFORM_SLOTS).set(this.uniforms);
    const sy=input.family==="burning_ship"?-1:1;
    if(!ex.br_aim((nx-.5)*w,(.5-ny)*h*sy))return null;
    const q=new Float64Array(ex.memory.buffer,ex.ss_brot_probe_out_ptr(),8);
    return {u:.5+q[5]/w,v:.5-sy*q[6]/h,distance:q[7]};
  }

  probePixel(nx: number, ny: number, input: BrotFrameInput): PixelProbeResult {
    const { nativeW: W, nativeH: H } = this.computeTargetDims(input.cssWidth, input.cssHeight, input.dpr, 2);
    const cx = Math.max(0, Math.min(1, Number.isFinite(nx) ? nx : 0.5));
    const cy = Math.max(0, Math.min(1, Number.isFinite(ny) ? ny : 0.5));
    const px = Math.min(W - 1, Math.max(0, Math.floor(cx * W)));
    const py = Math.min(H - 1, Math.max(0, Math.floor(cy * H)));

    const chartDesc = input.dyadicChart ?? emptyChart();
    const hasDyadic = chartDesc.depth > 0;
    const ps = computePixelScaleExp(input.family, input.cssWidth, input.cssHeight, H, input.log10Zoom,
      (!hasDyadic && ((isMetropolisFamily(input.family)&&input.log10Zoom>densityOnset)||(isShipPowerKind(input.family)&&input.log10Zoom>onset)))?this.mainEx?.br_visit_fraction:undefined);
    const dxPx = px + 0.5 - 0.5 * W;
    const dyPx = input.family === "burning_ship" ? py + 0.5 - 0.5 * H : 0.5 * H - (py + 0.5);

    const density=isMetropolisFamily(input.family);
    const fracDigits = Math.max(45, Math.ceil(Math.max(0, input.log10Zoom)) + 28);
    let re: string;
    let im: string;
    if (hasDyadic) {
      const exact = exactFromChart(chartDesc, input.centerReQ, input.centerImQ);
      const dcRe = doubleExpToBigIntQ((density ? -dyPx : dxPx) * ps.mant, ps.exp, exact.qBits);
      const dcIm = doubleExpToBigIntQ((density ? dxPx : dyPx) * ps.mant, ps.exp, exact.qBits);
      re = exactToDecimalString(exact.re + dcRe, exact.qBits, fracDigits);
      im = exactToDecimalString(exact.im + dcIm, exact.qBits, fracDigits);
    } else {
      const critical=density && input.log10Zoom>densityOnset ? densityOrigin(input.centerReQ,input.centerImQ):undefined;
      const tail=powerLens(input.family,input.log10Zoom,input.centerReQ,input.centerImQ);
      const nested=!!tail||!!critical || (input.family==="mandelbrot" && chart(input.centerReQ,input.centerImQ,input.log10Zoom));
      const exp=ps.exp+(nested?shift(input.log10Zoom):0);
      const dcReQ=doubleExpToQ736((density?-dyPx:dxPx)*ps.mant,exp);
      const dcImQ=doubleExpToQ736((density?dxPx:dyPx)*ps.mant,exp);
      const cReQ = input.centerReQ + dcReQ;
      const cImQ = input.centerImQ + dcImQ;
      const base=tail??critical??(nested?origin(input.centerReQ,input.centerImQ):undefined);
      re = coordinate(true,cReQ,input.log10Zoom,fracDigits,nested,base?.re);
      im = coordinate(false,cImQ,input.log10Zoom,fracDigits,nested,base?.im);
    }

    if (!this.mainEx) {
      return { re, im, iter: 0, escaped: false, smooth: 0 };
    }

    this.packUniformsAndRef(W, H, input);
    const mem = this.mainEx.memory.buffer;
    new Float64Array(mem, this.mainEx.ss_brot_uniforms_ptr(), UNIFORM_SLOTS).set(this.uniforms);
    this.mainEx.ss_brot_prepare_scene();
    for (let tries = 0; tries < 64; tries++) {
      this.mainEx.ss_brot_probe_pixel(px, py);
      if (!this.servicePageMiss()) break;
    }
    const out = new Float64Array(this.mainEx.memory.buffer, this.mainEx.ss_brot_probe_out_ptr(), 8);
    return {
      re,
      im,
      iter: Math.round(out[0]),
      escaped: out[1] > 0.5,
      smooth: out[2],
    };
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

  private handleWorkerMessage(msg: WorkerMessage): void {
    if (!msg) return;
    if (msg.type === "ready") {
      this.readyCount++;
      return;
    }
    if (msg.type === "error") {
      this.failed = true;
      return;
    }

    if (msg.type === "metro_reset_done") {
      return;
    }

    if (msg.type === "metro_batch_done") {
      if (!this.metroWaveInFlight || msg.sessionId !== this.metroSessionId ||
          msg.batchId !== this.metroWavesDone) return;
      const lane=msg.workerId ?? -1;
      if(lane<0 || lane>=this.workers.length || (this.waveMask & (1<<lane)))return;
      const slot=this.workers.length===METRO_LOGICAL_SLOTS ? lane :
        lane*2+Math.floor(this.metroWavesDone/METRO_CHUNKS_PER_SLOT);
      if(slot!==msg.laneSlot)return;
      if(this.publishesDensity(this.metroWavesDone+1)){
        const plane=msg.density ?? (msg.densityBuffer ? new Float32Array(msg.densityBuffer) : null);
        if(!plane || plane.length!==this.metroW*this.metroH){this.failed=true;return;}
        this.densities[slot]=plane;
      }
      this.waveMask |= 1<<lane;
      this.metroSamplesVal += msg.proposals ?? 0;
      this.metroProposalsVal += msg.proposals ?? 0;
      this.metroAcceptedVal += msg.accepted ?? 0;
      this.metroWaveReplies++;

      if (this.metroWaveReplies >= this.workers.length) {
        this.metroWaveInFlight = false;
        this.metroWavesDone++;
        const isFinalWave = this.metroWavesDone >= this.metroWavesTotal;
        if (this.publishesDensity(this.metroWavesDone)) {
          this.reduceMetroChannels();
          this.metroNeedsTonemap = true;
          this.metroPendingFinalTonemap = isFinalWave;
        }
        if (!isFinalWave && !this.disposed) {
          this.dispatchNextMetroWave();
        }
      }
      return;
    }

    const lane = typeof msg.workerId === "number" ? msg.workerId : -1;
    if (
      msg.frameId !== this.activeFrameId ||
      !this.frameInFlight ||
      (this.activeSceneGen !== this.sceneGen && !(this.movingOrbit && this.activeMode==="escape"))
    ) {
      if (msg.buffer && lane >= 0) this.transferRing.returnBuffer(lane, msg.buffer);
      return;
    }
    if (msg.type === "prepared") return;
    if(this.work && this.activeMode==="escape"){
      if(msg.type!=="strip" || msg.stale)return;
      const w=this.activeW,y=msg.y0??-1,h=(msg.y1??-1)-y;
      if(!msg.ptr || y<0 || h<1 || y+h>this.activeH || h*w>65536 ||
        !this.strip || h>this.strip.height || !this.presentCtx){
        this.failed=true;
        return;
      }
      this.strip.data.set(new Uint8Array(this.mainEx!.memory.buffer,msg.ptr,h*w*4));
      this.presentCtx.putImageData(this.strip,0,y,0,0,w,h);
      this.activeGlitchRebases+=msg.rebases??0;
      if(++this.bandsDone===this.bandQueue.length){
        this.frameInFlight=false;
        this.lastGlitchRebasesVal=this.activeGlitchRebases;
        this.readyPlate={scene:this.activeSceneGen,stage:this.activeStage,settled:this.activeStage===2,pose:this.movingOrbit??this.lastContentKey?.pose};
      }else this.handOutBand(lane);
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
    this.activeGlitchRebases += msg.rebases ?? 0;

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
      if (this.activeUsesShared && this.sharedRgbaView) {
        this.assembleImg.data.set(this.sharedRgbaView.subarray(0, this.activeW * this.activeH * 4));
      }
      if (this.activeMode === "escape") {
        this.lastGlitchRebasesVal = this.activeGlitchRebases;
      }
      if (this.ensurePresentCanvas(this.activeW, this.activeH) && this.presentCtx) {
        this.presentCtx.putImageData(this.assembleImg, 0, 0);
        const settled=this.activeStage===2 && (this.activeMode!=="tonemap" ||
          (this.metroWavesDone>=this.metroWavesTotal && this.metroSamplesVal>=this.metroTargetVal && this.metroTargetVal>0));
        this.readyPlate={scene:this.activeSceneGen,stage:this.activeStage,settled,pose:this.activeMode==="escape"?(this.movingOrbit??this.lastContentKey?.pose):undefined};
      }
      return;
    }

    if (lane >= 0 && lane < this.workers.length) {
      this.handOutBand(lane);
    }
  }

  // All writers have acknowledged this wave and are idle. Consume
  // each slot once, in numerical order, before sending the next seed.
  private reduceMetroChannels(): void {
    const plane = this.metroW*this.metroH;
    this.ensureMetroBuffers(this.metroW,this.metroH);
    const out=this.planarView!;
    for(let band=0;band<3;band++){
      const base=band*plane;
      const even=this.frozenEven?.subarray(base,base+plane) ?? this.densities[2*band]!;
      const odd=this.densities[2*band+1];
      if(odd){
        for(let i=0;i<plane;i++)out[base+i]=even[i]+odd[i];
      }else{
        for(let i=0;i<plane;i++)out[base+i]=even[i]+0;
      }
    }
    // The phase-one result already contains the exact even slots.
    // Retain this result when the three writers reuse their addresses.
    if(this.workers.length===3 && this.metroWavesDone===METRO_CHUNKS_PER_SLOT)this.frozenEven=out;
    if(this.metroWavesDone===this.metroWavesTotal)this.frozenEven=null;
    this.densities.fill(undefined);
  }

  private startMetroSession(nativeW: number, nativeH: number, input: BrotFrameInput, heads=0): void {
    const nWorkers = this.workers.length;
    if (nWorkers === 0) return;

    this.metroSessionId = ++this.metroSessionSeq;
    this.metroW = nativeW;
    this.metroH = nativeH;
    this.metroWavesDone = 0;
    // Pool-independent total budget: 6 logical slots x 24 chunks = 4,608,000 proposals ALWAYS!
    // 6 workers execute 1 phase of 24 waves (slots 0..5); 3 workers execute 2 phases of 24 waves (0/2/4 then 1/3/5).
    const phases = nWorkers >= METRO_LOGICAL_SLOTS ? 1 : 2;
    this.metroWavesTotal = METRO_CHUNKS_PER_SLOT * phases;
    this.metroWaveInFlight = false;
    this.metroWaveReplies = 0;
    this.metroNeedsTonemap = false;
    this.metroPendingFinalTonemap = false;
    this.metroSamplesVal = 0;
    this.metroProposalsVal = 0;
    this.metroAcceptedVal = 0;
    this.metroTargetVal = METRO_FIXED_TARGET;
    this.metroLastInput = input;
    this.settledVal = false;
    this.presentedStageVal = 0;

    this.densities.fill(undefined);
    this.frozenEven=null;
    this.packUniformsAndRef(nativeW, nativeH, input);
    if(this.work){
      this.fold?.stop();
      this.activeFrameId=++this.frameSeq;
      this.frameInFlight=false;
      this.lastUniformHash=-1;
      this.lastRefSentKey=null;
      this.lastRefSentEpoch=-1;
      this.workerPrepGen++;
      this.assembleImg=this.assemble32=null;
      this.strip=null;
      this.sharedRgba=this.sharedRgbaView=null;
      this.hasCompletedFrame=false;
      if(!this.ensurePresentCanvas(this.width||nativeW,this.height||nativeH)||!this.presentCtx)return;
      this.uniforms[U_METRO_MONO]=input.family==="buddhabrot"?1:0;
      const session=this.metroSessionId;
      const motion=this.motionFold=heads?{scene:this.sceneGen,pose:input,complete:false as boolean}:null;
      this.uniforms[38]=heads;
      this.fold=new ParentDensity(this.workers,this.mainEx!.memory,this.work,this.work+280000*4,
         session,nativeW,nativeH,input.metroSeedBase>>>0,METRO_SLOT_SPECS,this.uniforms.slice(),this.presentCtx,{
        progress:(wave,accepted,requests)=>{
          this.metroWavesDone=wave;
          this.metroAcceptedVal=accepted;
          this.metroProposalsVal=this.metroSamplesVal=requests;
        },
        writing:()=>{if(session===this.metroSessionId)this.readyPlate=null;},
        plate:(wave,norms)=>{
          if(session!==this.metroSessionId || !this.presentCanvas || this.disposed)return;
          this.uniforms.set(norms,U_METRO_NORM_R);
          const settled=wave===this.metroWavesTotal;
          if(motion)motion.complete=true;
          this.readyPlate=motion ? {scene:motion.scene,pose:motion.pose,stage:1,settled:false}
            : {scene:this.sceneGen,stage:settled?2:1,settled};
        },
        failure:e=>{this.failed=true;console.error("Brot observation failed",e)}
      },heads,this.uniforms[22]===2?this.filamentSheets.slice():undefined);
      this.fold.project(this.x,this.y,this.width||nativeW,this.height||nativeH);
      this.fold.start();
      return;
    }
    this.ensureMetroBuffers(nativeW, nativeH);

    for (let i = 0; i < nWorkers; i++) {
      const slot = nWorkers >= METRO_LOGICAL_SLOTS ? i : i * 2;
      const spec = METRO_SLOT_SPECS[slot];
      const uCopy = new Float64Array(this.uniforms);
      uCopy[U_METRO_BAND] = spec.band;
      uCopy[U_METRO_MIN_ITER] = spec.minIter;
      uCopy[U_METRO_MAX_ITER] = spec.maxIter;
      this.workers[i].postMessage({
        type: "metro_reset",
        sessionId: this.metroSessionId,
        width: nativeW,
        height: nativeH,
        band: spec.band,
        uniforms: uCopy,
        filamentSheets: this.uniforms[22] === 2 ? this.filamentSheets.slice() : undefined,
      });
    }

    this.dispatchNextMetroWave();
  }

  private dispatchNextMetroWave(): void {
    const input = this.metroLastInput;
    const nWorkers = this.workers.length;
    if (!input || nWorkers === 0 || this.metroWaveInFlight || this.metroWavesDone >= this.metroWavesTotal) return;

    this.metroWaveInFlight = true;
    this.waveMask=0;
    this.metroWaveReplies = 0;
    const phase = Math.floor(this.metroWavesDone / METRO_CHUNKS_PER_SLOT); // 0 on 6 workers; 0 then 1 on 3 workers
    const chunkIdx = this.metroWavesDone % METRO_CHUNKS_PER_SLOT;          // 0..23 exact logical chunk index
    const clearFirst = phase > 0 && chunkIdx === 0;
    const baseSeed = input.metroSeedBase >>> 0;

    for (let i = 0; i < nWorkers; i++) {
      const slot = nWorkers >= METRO_LOGICAL_SLOTS ? i : i * 2 + phase;
      const spec = METRO_SLOT_SPECS[slot];
      // Deterministic seed keyed strictly on (baseSeed, logicalSlot, chunkIdx) — 100% independent of worker count!
      const seedLo = (baseSeed ^ Math.imul(chunkIdx + 1, 0x9e3779b1) ^ Math.imul(slot + 1, 0x85ebca6b)) >>> 0;
      const seedHi = (Math.imul(spec.band + 7, 0xc2b2ae35) ^ Math.imul(chunkIdx + 13, 0x27d4eb2f) ^ Math.imul(slot + 3, 0x165667b1)) >>> 0;
      this.workers[i].postMessage({
        type: "metro_batch",
        sessionId: this.metroSessionId,
        batchId: this.metroWavesDone,
        band: spec.band,
        minIter: spec.minIter,
        maxIter: spec.maxIter,
        proposals: spec.proposals,
        seedLo,
        seedHi,
        laneSlot: slot,
        clearFirst,
        publishDensity: this.publishesDensity(this.metroWavesDone+1),
      });
    }
  }

  private dispatchMetroTonemap(input: BrotFrameInput, finalStage: boolean): void {
    const nWorkers = this.workers.length;
    const rw = this.metroW;
    const rh = this.metroH;
    if (nWorkers === 0 || rw <= 0 || rh <= 0 || !this.planarView) return;

    const plane = rw * rh;
    const normB = estimateChannelNorm(this.planarView.subarray(0, plane));
    const normG = estimateChannelNorm(this.planarView.subarray(plane, plane * 2));
    const normR = estimateChannelNorm(this.planarView.subarray(plane * 2, plane * 3));

    this.packUniformsAndRef(rw, rh, input);
    this.uniforms[U_METRO_NORM_B] = normB;
    this.uniforms[U_METRO_NORM_G] = normG;
    this.uniforms[U_METRO_NORM_R] = normR;
    this.uniforms[U_METRO_MONO] = input.family === "buddhabrot" ? 1 : 0;

    if (!this.assembleImg || this.assembleImg.width !== rw || this.assembleImg.height !== rh) {
      this.assembleImg = new ImageData(rw, rh);
      this.assemble32 = new Uint32Array(this.assembleImg.data.buffer);
    }

    const sharedRgba = this.ensureSharedRgba(rw * rh * 4);
    const plan = planBands(rh, 32);
    this.activeFrameId = ++this.frameSeq;
    this.activeW = rw;
    this.activeH = rh;
    this.activeStage = finalStage ? 2 : 1;
    this.activeSceneGen = this.sceneGen;
    this.activeUsesShared = sharedRgba !== null;
    this.activeMode = "tonemap";
    this.movingOrbit=null;
    this.bandQueue = plan.bands;
    this.bandCursor = 0;
    this.bandsDone = 0;
    this.frameInFlight = true;

    const useSab = supportsSharedBrotSlab() && this.sharedPlanar !== null;
    for (let i = 0; i < nWorkers; i++) {
      this.workers[i].postMessage({
        type: "tonemap_frame",
        frameId: this.activeFrameId,
        width: rw,
        height: rh,
        uniforms: this.uniforms,
        sharedRgba,
        sharedPlanar: useSab ? this.sharedPlanar : null,
        planarBuffer: useSab ? null : this.planarView.buffer,
      });
    }

    for (let depth = 0; depth < PIPELINE_DEPTH; depth++) {
      for (let i = 0; i < nWorkers; i++) this.handOutBand(i);
    }
  }

  /** Progressive render / blit loop called once per animation frame when 3D computer is hidden. */
  renderOrBlit(
    ctx: NativePlate,
    backingW: number,
    backingH: number,
    input: BrotFrameInput,
    view?:BrotDisplayView,
  ): boolean {
    ctx.aperture(view,this.x,this.y);
    ctx.checkDispatch();
    // No surface can consume a frame while WebGL is lost. Keep the
    // physical clock and any existing workers. Never open a second
    // renderer for the interval before context restoration.
    if (this.optics.interrupted) return false;
    if (!this.isWasmReady) return false;

    const { rw,rh,nativeW, nativeH } = this.computeTargetDims(input.cssWidth, input.cssHeight, input.dpr, 2);

    const useLanes = isMetropolisFamily(input.family) || !this.optics.available;
    if (useLanes && !this.workers.length) this.startLanes?.();
    if (useLanes && (!this.workers.length || this.readyCount !== this.workers.length)) return false;
    const shot=this.frameInFlight && this.movingOrbit;
    if(shot && (!useLanes || !input.isInteractive || shot.family!==input.family ||
       shot.landmarkId!==input.landmarkId || shot.palette!==input.palette ||
       shot.exposure!==input.exposure || shot.dpr!==input.dpr ||
       shot.cssWidth!==input.cssWidth || shot.cssHeight!==input.cssHeight)){
      this.movingOrbit=null;
      this.activeFrameId=++this.frameSeq;
      this.frameInFlight=false;
    }
    if(useLanes)this.consumePlate(ctx,rw,rh,input);
    if (isMetropolisFamily(input.family)) {
      const dc = input.dyadicChart ?? emptyChart();
      const geoKey = [
        input.family,
        dc.depth,
        dc.dyadicExp,
        input.centerReQ,
        input.centerImQ,
        input.log10Zoom,
        input.metroSeedBase,
        nativeW,
        nativeH,
      ].join("|");
      const visKey = `${geoKey}|${input.palette}|${input.exposure}`;

      const running=this.motionFold;
      if(running && !running.complete && input.isInteractive &&
         input.family===running.pose.family && input.landmarkId===running.pose.landmarkId &&
         input.palette===running.pose.palette && input.exposure===running.pose.exposure &&
         input.dpr===running.pose.dpr && nativeW===this.metroW && nativeH===this.metroH)
        return this.hasCompletedFrame;
      if (geoKey !== this.metroKey || running?.complete) {
        const heads=this.work && input.isInteractive && geoKey!==this.metroKey ? 6 : 0;
        this.metroKey = geoKey;
        this.metroVisualKey = visKey;
        this.startMetroSession(nativeW, nativeH, input,heads);
      } else if (visKey !== this.metroVisualKey) {
        this.metroVisualKey = visKey;
        this.metroLastInput = input;
        if(this.fold){
          this.packUniformsAndRef(nativeW,nativeH,input);
          this.uniforms[U_METRO_MONO]=input.family==="buddhabrot"?1:0;
          this.settledVal=false;
          this.fold.recolour(this.uniforms.slice());
        }else if (this.metroWavesDone > 0) {
          this.metroNeedsTonemap = true;
          this.metroPendingFinalTonemap = this.metroWavesDone >= this.metroWavesTotal;
          this.settledVal = false;
        }
      }

      if(this.fold)return this.hasCompletedFrame;
      if (this.metroNeedsTonemap && !this.frameInFlight) {
        this.metroNeedsTonemap = false;
        const isFinal = this.metroPendingFinalTonemap;
        this.dispatchMetroTonemap(input, isFinal);
      }

      return this.hasCompletedFrame;
    }

    // Cancel any background Metropolis session if switched back to an escape-time family
    if (this.metroKey !== "") {
      this.fold?.stop();
      this.fold=null;this.motionFold=null;
      this.metroKey = "";
      this.metroVisualKey = "";
      this.metroSessionId = ++this.metroSessionSeq;
      this.metroWaveInFlight = false;
      this.metroNeedsTonemap = false;
    }

    // A stationary grip cannot change the observed orbit or its light.
    const refine = input.family==="mandelbrot" && input.log10Zoom>=12;
    // Stable inputs share their exact typed values with the last observation.
    // The camera stays in Q32.736. No decimal key is needed at display rate.
    const prev=this.lastContentKey,p=prev?.pose;
    const contentKey=prev && p && prev.generation===ctx.generation &&
      prev.w===nativeW && prev.h===nativeH &&
      p.cssWidth===input.cssWidth && p.cssHeight===input.cssHeight &&
      p.family===input.family && p.palette===input.palette &&
      p.centerReQ===input.centerReQ && p.centerImQ===input.centerImQ &&
      chartsEqual(p.dyadicChart ?? emptyChart(), input.dyadicChart ?? emptyChart()) &&
      p.log10Zoom===input.log10Zoom && p.maxIter===input.maxIter &&
      p.juliaRe===input.juliaRe && p.juliaIm===input.juliaIm &&
      p.power===input.power && p.novaFlag===input.novaFlag &&
      p.exposure===input.exposure && p.phaseShift===input.phaseShift ?
      prev : {generation:ctx.generation,w:nativeW,h:nativeH,pose:input};

    if (this.mainEx && this.optics.available) {
      if (!ctx.exposed && this.lastContentKey===contentKey && this.presentedSceneGen===this.sceneGen && this.settledVal) return true;
      if (this.optics.compiling) return false;
      this.packUniformsAndRef(nativeW,nativeH,input);
      const m=this.mainEx;
      m.ss_plate_refine(Number(refine));
      new Float64Array(m.memory.buffer,m.ss_brot_uniforms_ptr(),UNIFORM_SLOTS).set(this.uniforms);
      if(this.optics.draw(m,backingW,backingH,this.refEpoch)){
        // The orbit has its own native image. The completed visit and
        // its seeds suffice to reconstruct the other families on return.
        if(this.workers.length)this.releaseLanes();
        this.lastContentKey=contentKey;
        this.activeFrameId=++this.frameSeq;
        this.frameInFlight=false;
        this.presentedWVal=rw;
        this.presentedHVal=rh;
        this.completedFrames++;
        this.presentedStageVal=2;
        this.hasCompletedFrame=true;
        this.presentedSceneGen=this.sceneGen;
        this.settledVal=true;
        this.notifyWaiters();
        return true;
      }
    }
    if (this.optics.interrupted) return false;
    if (!useLanes && this.readyPlate) this.consumePlate(ctx, rw, rh, input);
    if (!this.workers.length) this.startLanes?.();
    if (!this.workers.length || this.readyCount !== this.workers.length) return false;
    const poseChanged = contentKey !== this.lastContentKey;
    if (poseChanged) {
      this.lastContentKey = contentKey;
      this.restStageDispatched = 0;
      this.settledVal = false;
    }

    // Interactive pointer motion preempts any in-flight high-res rest plate immediately
    if (this.frameInFlight && input.isInteractive && this.activeStage > 0) {
      this.frameInFlight = false;
    }

    if (!this.frameInFlight) {
      if (input.isInteractive) {
        this.restStageDispatched = 0;
        this.dispatchEscapeFrame(input, 0);
      } else if (input.isAnimating) {
        // Julia uses the same device raster throughout motion
        // without resetting sceneGen; pausing immediately refines cleanly to native Stage 2.
        this.restStageDispatched = 1;
        this.dispatchEscapeFrame(input, 1);
      } else {
        const alreadyNativeAndFresh =
          this.hasCompletedFrame &&
          this.presentedStageVal === 2 &&
          this.presentW === rw &&
          this.presentH === rh &&
          this.presentedSceneGen === this.sceneGen &&
          this.settledVal &&
          !poseChanged;

        if (!alreadyNativeAndFresh) {
          const cssDims = this.computeTargetDims(input.cssWidth, input.cssHeight, input.dpr, 1);
          const nextStage: 1 | 2 =
            this.restStageDispatched === 0 && rw > cssDims.rw ? 1 : 2;
          this.restStageDispatched = nextStage;
          this.dispatchEscapeFrame(input, nextStage);
        }
      }
    }

    return this.hasCompletedFrame;
  }

  private dispatchEscapeFrame(input: BrotFrameInput, stage: 0 | 1 | 2): void {
    const nWorkers = this.workers.length;
    if (nWorkers === 0) return;

    const { rw,rh,nativeW,nativeH } = this.computeTargetDims(input.cssWidth, input.cssHeight, input.dpr, stage);
    const { refChanged } = this.packUniformsAndRef(nativeW, nativeH, input);
    this.uniforms[35]=this.x;
    this.uniforms[36]=this.y;
    this.uniforms[37]=rw;
    // Final-stage linear-light SSAA: 3x3 on Burning Ship, 2x2 on Tricorn & Multibrot (1x on interactive/Stage 0-1)
    if (stage === 2) {
      if (input.family === "burning_ship") this.uniforms[U_SSAA_GRID] = 3;
      else if (input.family === "tricorn" || input.family === "multibrot") this.uniforms[U_SSAA_GRID] = 2;
      else this.uniforms[U_SSAA_GRID] = 1;
    } else {
      this.uniforms[U_SSAA_GRID] = 1;
    }

    const uHash = hashF64(this.uniforms);
    let dirtyMask = DIRTY_NONE;
    if (uHash !== this.lastUniformHash) dirtyMask |= DIRTY_UNIFORMS;
    // A GPU observation or probe can replace the orbit while a worker
    // retains an earlier iteration limit at the same centre and bound.
    if (refChanged || this.refCacheKey !== this.lastRefSentKey ||
        this.refEpoch !== this.lastRefSentEpoch) dirtyMask |= DIRTY_REF_BLA;

    const contentChanged = dirtyMask !== DIRTY_NONE;
    if (
      stage === 2 &&
      !contentChanged &&
      rw === this.lastDispatchedW &&
      rh === this.lastDispatchedH &&
      this.hasCompletedFrame && this.presentedSceneGen===this.sceneGen &&
      this.presentW === rw &&
      this.presentH === rh
    ) {
      this.presentedStageVal = 2;
      this.presentedSceneGen = this.sceneGen;
      this.settledVal = true;
      this.notifyWaiters();
      return;
    }

    if (contentChanged) {
      this.workerPrepGen++;
      this.lastUniformHash = uHash;
      this.lastRefSentKey = this.refCacheKey;
      this.lastRefSentEpoch = this.refEpoch;
    }

    this.lastDispatchedW = rw;
    this.lastDispatchedH = rh;

    const plan=planBands(rh,this.work ? Math.min(32,Math.max(1,Math.floor(65536/rw))) : 32);
    if(this.work){
      if(!this.ensurePresentCanvas(rw,rh))return;
      if(!this.strip || this.strip.width!==rw || this.strip.height!==plan.rows)
        this.strip=new ImageData(rw,plan.rows);
    }else if (!this.assembleImg || this.assembleImg.width !== rw || this.assembleImg.height !== rh) {
      this.assembleImg = new ImageData(rw, rh);
      this.assemble32 = new Uint32Array(this.assembleImg.data.buffer);
    }

    const sharedRgba=this.work?null:this.ensureSharedRgba(rw * rh * 4);
    this.activeFrameId = ++this.frameSeq;
    this.activeW = rw;
    this.activeH = rh;
    this.activeStage = stage;
    this.activeSceneGen = this.sceneGen;
    this.activeUsesShared = !!this.work || sharedRgba !== null;
    this.activeMode = "escape";
    this.movingOrbit=stage===0 ? input : null;
    this.activeGlitchRebases = 0;
    this.bandQueue = plan.bands;
    this.bandCursor = 0;
    this.bandsDone = 0;
    this.frameInFlight = true;

    const sendUniforms = (dirtyMask & DIRTY_UNIFORMS) !== 0 ? this.uniforms : null;
    // Only worker dispatch needs an isolated copy. A subarray here would
    // let structured clone serialize the entire vessel backing store.
    const isPaged = this.pagedMeta.pageBlaCnt > 0 || this.refOrbitLenVal > REF_MAX_LEN;
    const sendRef =
      (dirtyMask & DIRTY_REF_BLA) !== 0 && this.refOrbitLenVal > 0
        ? this.refOrbit.slice(0, isPaged ? REF_MAX_LEN * 2 : Math.min(REF_MAX_LEN * 2, this.refOrbitLenVal * (this.uniforms[63]===-1&&this.uniforms[49]?4:2)))
        : null;
    const sendBla =
      (dirtyMask & DIRTY_REF_BLA) !== 0 && this.blaNodesVal > 0
        ? (isPaged || this.pagedMeta.blaMode === 2
          ? this.blaBytes.slice()
          : this.blaBytes.slice(0, Math.min(BLA_MAX_NODES, this.blaNodesVal) * BLA_NODE_BYTES))
        : null;
    const sendMeta = (dirtyMask & DIRTY_REF_BLA) !== 0 ? { ...this.pagedMeta } : null;

    for (let i = 0; i < nWorkers; i++) {
      const recycleBuffer = this.activeUsesShared ? undefined : this.transferRing.takeForLane(i);
      const payload = {
        type: "frame",
        frameId: this.activeFrameId,
        width: rw,
        height: rh,
        maxBandRows: plan.rows,
        sceneGen: this.workerPrepGen,
        dirtyMask,
        sharedRgba,
        uniforms: sendUniforms,
        refOrbit: sendRef,
        blaBytes: sendBla,
        pagedMeta: sendMeta,
        ...(recycleBuffer ? { recycleBuffer } : {}),
      };
      if (recycleBuffer) {
        this.workers[i].postMessage(payload, [recycleBuffer]);
      } else {
        this.workers[i].postMessage(payload);
      }
    }

    for (let depth = 0; depth < (this.work?1:PIPELINE_DEPTH); depth++) {
      for (let i = 0; i < nWorkers; i++) this.handOutBand(i);
    }
  }

  private releaseLanes(): void {
    this.fold?.stop();
    this.fold=null;this.motionFold=null;
    if(this.work && this.workers.length){
      // The next stage borrows these pages only after every outstanding
      // synchronous store has finished in each worker's message queue.
      this.retiring=Promise.all(this.workers.map(worker=>new Promise<void>((resolve,reject)=>{
        worker.onmessage=ev=>{
          if(ev.data.type!=="retired")return;
          worker.terminate();
          resolve();
        };
        worker.onerror=()=>reject(Error("Unconfirmed Brot retirement"));
        worker.postMessage({type:"retire"});
      }))).then(()=>{this.retiring=undefined});
    }else for (const worker of this.workers) {
      worker.onmessage=null;
      worker.onerror=null;
      worker.terminate();
    }
    this.metroSessionId=++this.metroSessionSeq;
    this.metroWaveInFlight=false;
    this.metroNeedsTonemap=false;
    this.metroLastInput=null;
    this.metroKey=this.metroVisualKey="";
    this.lastDispatchedW=this.lastDispatchedH=0;
    this.lastUniformHash=-1;
    this.lastRefSentKey=null;
    this.lastRefSentEpoch=-1;
    this.strip=null;
    this.assembleImg=this.assemble32=null;
    this.readyPlate=null;
    this.presentCanvas=this.presentCtx=null;
    this.presentW=this.presentH=0;
    this.workers = [];
    this.readyCount = 0;
    this.frameInFlight = false;
    this.transferRing.clear();
    this.sharedRgba = null;
    this.sharedRgbaView = null;
    this.densities.fill(undefined);
    this.frozenEven=null;
    this.sharedPlanar = null;
    this.planarView = null;
  }

  dispose(): void {
    this.optics.dispose();
    this.disposed = true;
    this.releaseLanes();
    for (const w of this.waiters) w.resolve(false);
    this.waiters = [];
  }
}
