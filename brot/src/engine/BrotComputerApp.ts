import {powerKind,isShipPowerKind,powerOrigin,powerAcquire,powerSkip,powerLens,powerLoad,powerDescend,powerWiden} from "./powerMap";
import {
  acquireAquariusRuntimeBus,
  type AquariusRuntimeBus,
  type BrotLiquidLightWorld,
  type SoftshellWorldBinding,
} from "../../../shared/runtime-bus.mjs";
import {densityOrigin,densityShift,densityOnset,holdDensity} from "./caustic";
import {acquire} from "./branch";
import {loadAddress,widen,descend,readCoordinate,returnEntry,opticalOrigin,atRoot,chart,coordinate,origin,onset,rechart,shift} from "./returnMap";
import {
  CHART_BASE_FRAC,
  CHART_STEP_BITS,
  decimalStringToExact,
  deserializeChartDescriptor,
  emptyChart,
  exactFromChart,
  exactToDecimalString,
  exactToDyadicPoint,
  normalizeDyadicPoint,
  rechartDyadicPoint,
  serializeChartDescriptor,
  targetChartDepth,
  type DyadicChartDescriptor,
} from "./dyadicChart";
// Eight-family explorer with Q32.736 gesture anchors and 68-word XOR history.
// The D12 reference orbit feeds the optical pass and the cutaway reads its state.

import {
  SoftspaceBrotPool,
  type BrotBackendKind,
  type BrotWasmExports,
  type BrotFrameInput,
  type PixelProbeResult,
} from "./brotPool";
import {
  AquariusComputerCore,
  type ComputerBackendKind,
  type ComputerCameraPreset,
} from "./computerCore";
import {
  BIG_WORDS,
  FRAC_BITS,
  CURATED_LANDMARKS,
  FAMILY_ORDER,
  PALETTE_ORDER,
  computeBaseHalfHeight,
  computePixelScaleExp,
  decimalStringToQ736,
  doubleExpToQ736,
  familyIndexOf,
  formatZoomLabel,
  isMetropolisFamily,
  paletteIndexOf,
  q736ToWords,
  wordsToQ736,
  type FractalFamilyId,
  type LandmarkSpec,
  type PaletteId,
} from "./landmarks";

export type {
  BrotBackendKind,
  ComputerBackendKind,
  ComputerCameraPreset,
  FractalFamilyId,
  LandmarkSpec,
  PaletteId,
  PixelProbeResult,
};

export type TimeDirection = 1 | -1;

export interface BrotComputerSnapshot {
  readonly family: FractalFamilyId;
  readonly familyIndex: number; // 0..7
  readonly landmarkId: string;
  readonly landmarkIndex: number;
  readonly landmarkCount: number;
  readonly landmarkLabel: string;
  readonly palette: PaletteId;
  readonly paletteIndex: number; // 0..3

  readonly centerRe: string;
  readonly centerIm: string;
  readonly log10Zoom: number;
  readonly diving: boolean;
  readonly zoomLabel: string; // e.g. "1.00e+00", "2.40e+18", "3.16e+35"
  readonly maxIter: number;
  readonly precisionMode: "double" | "perturbation_bla" | "perturbation" | "metropolis";
  readonly refOrbitLen: number;
  readonly blaNodes: number;
  readonly glitchRebases: number;
  readonly juliaRe: number;
  readonly juliaIm: number;
  readonly metropolisSamples: number;
  readonly metropolisTarget: number;
  readonly metropolisAcceptRate: number;
  readonly exposure: number;

  /** Honest literal byte sum of live interior working Softspace slabs (0 B growth across zoom). */
  readonly workingSlabBytes: number;
  /** XOR payload only, excludes the JS Map and allocation headers. */
  readonly retainedHistoryBytes: number;
  readonly retainedChanges: number;
  readonly workingSlabKb: number;
  readonly slabBreakdown: Readonly<Record<string, number>>;
  readonly fps: number;
  /** Mean main-thread work per delivered frame over the same window (ms). */
  readonly workMs: number;

  readonly simStep: number;
  readonly timeDirection: TimeDirection;
  readonly paused: boolean;
  readonly rewindDepth: number;
  readonly rewindCapacity: number;

  readonly computerVisible: boolean;
  readonly computerBackend: ComputerBackendKind;
  readonly computerTicks: number;
  readonly droppedTicks: number;
  readonly simUnits: number;
  readonly vesselQ: Float64Array;
  readonly vesselFlux: Float64Array;
  readonly vesselMeterNorm: Float32Array;
  readonly stateMutationSeq: number;

  readonly brotBackend: BrotBackendKind;
  readonly brotStage: 0 | 1 | 2;
  readonly plateWidth: number;
  readonly plateHeight: number;
  readonly framesRendered: number;
  readonly workersReady: number;
  readonly sharedSlabActive: boolean;
  readonly isSettled: boolean;
}

/** Display fields only. Reading the toolbar never observes the parent vessel. */
export type BrotDockSnapshot = Pick<BrotComputerSnapshot,
  "family" | "landmarkId" | "landmarkLabel" | "palette" | "log10Zoom" |
  "diving" | "zoomLabel" | "maxIter" | "precisionMode" | "metropolisSamples" |
  "simStep" | "timeDirection" | "paused" | "computerVisible" | "plateWidth" |
  "plateHeight" | "fps" | "workMs">;

export interface BrotComputerMount {
  readonly brotCanvas: HTMLCanvasElement;
  readonly computerCanvas: HTMLCanvasElement;
  readonly hitsDiveHint?: (x: number, y: number) => boolean;
  readonly onSnapshot?: (snapshot: BrotComputerSnapshot) => void;
  readonly onDock?: (snapshot: BrotDockSnapshot) => void;
}

export interface BrotComputerController {
  start(): void;
  setMachineHeld(held: boolean): void;
  setApertureHeld(held: boolean): void;
  stop(): void;
  dispose(): void;
  setComputerVisible(visible: boolean): Promise<void>;
  toggleComputerVisible(): Promise<boolean>;
  setComputerCameraPreset(preset: ComputerCameraPreset): void;
  setFamily(family: FractalFamilyId): FractalFamilyId;
  stepFamily(): FractalFamilyId;
  getLandmarks(family?: FractalFamilyId): readonly LandmarkSpec[];
  setLandmark(indexOrId: number | string): LandmarkSpec;
  stepLandmark(): LandmarkSpec;
  setPalette(palette: PaletteId): PaletteId;
  stepPalette(): PaletteId;
  setView(params: {
    centerRe?: string;
    centerIm?: string;
    log10Zoom?: number;
    maxIter?: number;
    juliaRe?: number;
    juliaIm?: number;
    exposure?: number;
  }): void;
  zoomAt(nx: number, ny: number, factor: number): void;
  panBy(dnx: number, dny: number): void;
  resetView(): void;
  toggleRewind(): TimeDirection;
  setTimeDirection(dir: TimeDirection): TimeDirection;
  rewindSteps(steps?: number): boolean;
  togglePause(): boolean;
  setPaused(paused: boolean): boolean;
  stepExact(n: number): void;
  stateDigest(): string;
  pinFuture(): number;
  savedFuture(index?: number): number;
  openFuture(ticket: number): boolean;
  probePixel(nx: number, ny: number): PixelProbeResult;
  resize(): void;
  getSnapshot(): BrotComputerSnapshot;
  waitForPlateReady(timeoutMs?: number, targetStage?: 1 | 2): Promise<boolean>;
  syncShellUi(state: {
    readout: string;
    guide: string;
    dock: string;
    computerVisible: boolean;
  }): void;
}

// =========================================================================
// Exact 68-Word (272 B) N2 Involutory Bitwise XOR Rewind State Vector
// [0..24]  centerRe (25 u32: sign + 24 Q32.736 limbs)
// [25..49] centerIm (25 u32: sign + 24 Q32.736 limbs)
// [50..51] log10Zoom (f64)
// [52]     maxIter (u32)
// [53]     familyIndex (u32)
// [54]     paletteIndex (u32)
// [55]     landmarkIndex (u32)
// [56..57] juliaRe (f64)
// [58..59] juliaIm (f64)
// [60..61] exposure (f64)
// [62]     power + (novaFlag << 8)
// [63]     metroSeedBase (u32)
// [64..65] phaseShift (f64)
// [66]     juliaThetaSteps (u32)
// [67]     simStep (i32)
// =========================================================================

type ResidentVisit = {
  ex:BrotWasmExports; base:number; reg:number; capacity:number; meta:Uint32Array;
};
const STATE_WORDS = 68;

const MIN_LOG10_ZOOM = -0.6;
// Keep 32 guard bits below the distance between adjacent device pixels.
const PIXEL_GUARD_BITS = 32;

const F64_PACK_BUF = new ArrayBuffer(8);
const F64_PACK_VIEW = new Float64Array(F64_PACK_BUF);
const U32_PACK_VIEW = new Uint32Array(F64_PACK_BUF);

function writeF64(dst: Uint32Array, idx: number, v: number): void {
  F64_PACK_VIEW[0] = v;
  dst[idx] = U32_PACK_VIEW[0] >>> 0;
  dst[idx + 1] = U32_PACK_VIEW[1] >>> 0;
}

function readF64(src: Uint32Array, idx: number): number {
  U32_PACK_VIEW[0] = src[idx] >>> 0;
  U32_PACK_VIEW[1] = src[idx + 1] >>> 0;
  return F64_PACK_VIEW[0];
}

function seedForLandmark(family: FractalFamilyId, landmarkId: string): number {
  let h = 2166136261 >>> 0;
  const s = `${family}:${landmarkId}`;
  for (let i = 0; i < s.length; i++) {
    h ^= s.charCodeAt(i);
    h = Math.imul(h, 16777619) >>> 0;
  }
  return h >>> 0;
}

const RESUME_ID = import.meta.env.VITE_PROGRAM_SRI;
// The only writer is this entry's own machine. Never follow a stored
// address before checking the allocation graph, including sealed prefixes.
function admitVisit(v:Uint32Array, r:Uint32Array, chartWords?:Uint32Array):boolean {
  if(!(v instanceof Uint32Array) || v.length<12 || v.length!==v[0] ||
     !(r instanceof Uint32Array) || r.length!==68 )return false;
  let parsedChart: DyadicChartDescriptor | null = null;
  if (chartWords !== undefined) {
    parsedChart = deserializeChartDescriptor(chartWords);
    if (!parsedChart) return false;
  }
  const hasDyadic = !!parsedChart && parsedChart.depth > 0;
  const wide=(lo:number,hi:number)=>(hi|0)*4294967296+lo;
  const exact=Number.isSafeInteger;
  const start=wide(v[5],v[9]),tip=wide(v[4],v[10]),at=wide(r[67],v[11]);
  if(!exact(start)||!exact(tip)||!exact(at)||tip<start||at>tip||!exact(tip-start))return false;
  const view=new DataView(r.buffer,r.byteOffset,r.byteLength);
  const zoom=view.getFloat64(200,true);
  if(!(zoom>=-1 && zoom<2**50)||r[53]>=FAMILY_ORDER.length||r[54]>=PALETTE_ORDER.length)return false;
  for(const pos of [56,58,60,64])if(!Number.isFinite(view.getFloat64(4*pos,true)))return false;
  const pins=new Set<number>(),ends=new Map<number,number>(),fixes=new Map<number,number>();
  for(let i=v[7];i;i=v[i]){
    if(i<12||i+4>v.length||v[i]>=i)return false;
    pins.add(i);
  }
  if(pins.size!==v[8])return false;
  let edges=0,tickets=0;
  for(let i=12;i<v.length;){
    if(pins.has(i)){
      const ptr=v[i+1]&2147483647,high=v[i+1]>>>31;
      if(i+4+2*high>v.length || (ptr&&!ends.has(ptr)))return false;
      const b=high?wide(v[i+2],v[i+4]):v[i+2]|0;
      const a=high?wide(v[i+3],v[i+5]):v[i+3]|0;
      if(!exact(a)||!exact(b)||b<a||!exact(b-a)||(ptr&&ends.get(ptr)! >b))return false;
      tickets++;i+=4+2*high;continue;
    }
    if(i+6>v.length || (v[i]&&!ends.has(v[i])))return false;
    const mask=v[i+5],type=mask>>>29,end=wide(v[i+2],(mask<<6)>>9);
    if(!exact(end))return false;
    let size=0,first=end-1;
    if(type===0){
      size=6;
      for(const bits of [v[i+3],v[i+4],mask&7])for(let x=bits;x;x&=x-1)size++;
      if(size===6)return false;
    }else if(type===1||type===4||type===5){
      size=type===1?19:type===4?11:21;
      first=wide(v[i+3],v[i+4]);
      if(type===5){
        const issue=wide(v[i+19],v[i+20]);
        if(!exact(issue)||issue<0||!exact(issue+(end-first)))return false;
      }
    }else if(type===2||type===3){
      first=end-((v[i+2]-v[i+3])>>>0);
      size=type===2?21:79;
      if(type===3){
        if(i+79>v.length)return false;
        const delta=v[i+77]|0,n=v[i+78];
        if(delta===79){ fixes.set(i+79,n);size+=n; }
        else if(!fixes.has(i+delta)||n>fixes.get(i+delta)! )return false;
      }
    }else if(type===6){
      if(i+8>v.length)return false;
      const pairs=v[i+7];
      if(pairs>512)return false;
      size=8+2*pairs;
      for(const bits of [v[i+3],v[i+4],mask&7])for(let x=bits;x;x&=x-1)size++;
    }else return false;
    const bridge=!type && !v[i] && end===-Number.MAX_SAFE_INTEGER;
    if((!exact(first)&&!bridge)||first>=end||!exact(end-first)||i+size>v.length||
       (v[i]&&ends.get(v[i])! >first))return false;
    ends.set(i,end);edges++;i+=size;
  }
  if(edges!==v[6]||tickets!==v[8]||(v[1]&&!ends.has(v[1]))||(v[3]&&!ends.has(v[3])))return false;
  const here=Math.max(start,at);
  if(v[1]&&ends.get(v[1])! >here)return false;
  let head=v[1];
  for(let i=v[2];i;i=v[i+1]){
    if(!ends.has(i)||v[i]!==head||i<=head||ends.get(i)! <=here||ends.get(i)! >tip)return false;
    head=i;
  }
  if(head!==v[3]||(head&&ends.get(head)! >tip))return false;
  if(!hasDyadic && r[53]===0){
    const x=wordsToQ736(r,0),y=wordsToQ736(r,BIG_WORDS);
    return loadAddress(x,y,()=>v,ends);
  }
  if(!hasDyadic && isShipPowerKind(FAMILY_ORDER[r[53]]) && zoom>208){
    const x=wordsToQ736(r,0),y=wordsToQ736(r,BIG_WORDS);
    return powerLoad(x,y,()=>v,ends);
  }
  return true;
}

export class BrotComputerApp implements BrotComputerController {
  private readonly brotCanvas: HTMLCanvasElement;
  private readonly brotCtx: import("./nativePlate").NativePlate;
  private readonly computerCanvas: HTMLCanvasElement;
  private readonly hitsDiveHint?: BrotComputerMount["hitsDiveHint"];
  private readonly onSnapshot?: (snapshot: BrotComputerSnapshot) => void;
  private readonly onDock?: (snapshot: BrotDockSnapshot) => void;

  private readonly pool = new SoftspaceBrotPool();
  private readonly computer: AquariusComputerCore;

  // Viewport geometry
  private cssW = 1440;
  private cssH = 900;
  private dpr = 1;
  private backingW = 1440;
  private backingH = 900;

  // Canonical logical fractal state (fully captured in the 68-word N2 XOR state vector)
  private family: FractalFamilyId = "mandelbrot";
  private palette: PaletteId = "aquarius_amber";
  private landmarkIndex = 0;
  private centerReQ = 0n;
  private centerImQ = 0n;
  private dyadicChart: DyadicChartDescriptor = emptyChart();
  private log10Zoom = 0.0;
  private maxIter = 512;
  private juliaRe = -0.74543;
  private juliaIm = 0.11301;
  private power = 3;
  private novaFlag = false;
  private exposure = 1.0;
  private phaseShift = 0.0;
  private metroSeedBase = 0x51a70123;
  private juliaThetaSteps = 0;
  private simStep = 0;
  private timeDirection: TimeDirection = 1;
  private paused = false;

  // Store only actual changes. Idle ticks are implicit in the signed cursor.
  private juliaView?: Float64Array;
  private curState: Uint32Array = new Uint32Array(68);
  private tmpState: Uint32Array = new Uint32Array(68);
  private visit: ResidentVisit | null = null;
  // WebKit may snapshot the leaving entry before it delivers pagehide.
  // Publish once at the end of a completed input task. Continuous drag
  // and autonomous ticks stay entirely in the current native visit.
  // During history traversal WebKit can expose the destination entry to
  // the leaving document before pagehide. Only the document that stamped
  // this entry on bind may change it.
  private readonly entryOrigin=performance.timeOrigin;
  private claimEntry(){
    if(!RESUME_ID || !Number.isFinite(this.entryOrigin))return;
    try{
      const state=history.state;
      if(state?.aqBrotEntry===this.entryOrigin)return;
      if(state!==null && Object.getPrototypeOf(state)!==Object.prototype)return;
      history.replaceState({...state,aqBrotEntry:this.entryOrigin},'');
    }catch(e){console.warn("Brot visit entry unavailable",e);}
  }
  private savePending=false;
  private checkpointInput(){
    if(this.savePending || this.pointerDown || this.activePointers.size || !RESUME_ID)return;
    this.savePending=true;
    queueMicrotask(()=>{
      this.savePending=false;
      if(!this.pointerDown&&!this.activePointers.size)this.saveEntry();
    });
  }
  private readonly saveEntry = () => {
    const v=this.visit;
    if(!RESUME_ID || !v || this.disposed || this.machineHeld || !this.computer.ticks)return;
    try {
      const state=history.state;
      if(state!==null && Object.getPrototypeOf(state)!==Object.prototype)return;
      if(state?.aqBrotEntry!==this.entryOrigin)return;
      if(v.meta.buffer!==v.ex.memory.buffer)this.rebindVisit();
      const clock=this.computer.leaveClock();
      if(!clock)return;
      const visit=new Uint32Array(v.ex.memory.buffer,v.base,v.meta[0]);
      // Copy each live range into its own exact-length buffer, including active child-chart stack.
      const chartWords = this.dyadicChart.depth > 0 ? serializeChartDescriptor(this.dyadicChart) : undefined;
      const data={program:RESUME_ID,visit:visit.slice(),pose:this.curState.slice(),
        ...(chartWords ? {chart:chartWords} : {}),
        clock,paused:this.paused,direction:this.timeDirection};
      history.replaceState({...state,aqBrot1:data},'');
    }catch(e){console.warn("Brot visit entry unavailable",e);}
  };
  private resumeEntry(){
    const v=this.visit;
    if(!v)return;
    const data=history.state?.aqBrot1;
    if(!data||!RESUME_ID||data.program!==RESUME_ID||
       typeof data.paused!=='boolean'||(data.direction!==1&&data.direction!==-1)||
       !admitVisit(data.visit,data.pose,data.chart))return;
    const words=data.visit;
    if(words.length>v.capacity){
      const size=Math.ceil(words.byteLength/65536)*65536;
      if(v.ex.ss_brot_visit_ptr(size)!==v.base)return;
      v.capacity=size/4;this.rebindVisit();
    }
    if(!this.computer.resumeClock(data.clock,data.paused))return;
    new Uint32Array(v.ex.memory.buffer,v.base,words.length).set(words);
    const chartToLoad = (data.chart instanceof Uint32Array && data.chart.length >= 4)
      ? data.chart
      : serializeChartDescriptor(emptyChart());
    const chartPtr = v.ex.br_visit_chart_ptr();
    new Uint32Array(v.ex.memory.buffer, chartPtr, chartToLoad.length).set(chartToLoad);
    v.ex.br_visit_chart_load(chartPtr, chartToLoad.length);
    this.curState.set(data.pose);
    this.unpackCurrentState(this.curState);
    this.historyStart=(words[9]|0)*4294967296+words[5];
    const tip=(words[10]|0)*4294967296+words[4];
    this.inNegBijection=this.simStep<this.historyStart;
    this.ringLen=this.ringHead=Math.max(0,this.simStep-this.historyStart);
    this.ringRedo=tip-Math.max(this.historyStart,this.simStep);
    this.paused=data.paused;
    this.timeDirection=data.direction;
    this.advanceDue();
  }
  private readonly saveHiddenEntry=()=>{if(document.hidden)this.saveEntry();};
  private bindVisit(ex:BrotWasmExports) {
    const base=ex.ss_brot_visit_ptr(4096);
    if (!base) throw Error("Brot visit reservation failed");
    const reg=ex.ss_v12_registers();
    const v=this.visit={ex,base,reg,capacity:1024,meta:new Uint32Array(ex.memory.buffer,base,12)};
    this.rebindVisit();
    this.packCurrentState(this.curState);
    ex.br_visit_init(v.base,v.reg);
    this.claimEntry();
    this.resumeEntry();
  }
  private readonly signedVisit=()=>{
    const v=this.visit;
    if(v)return new Uint32Array(v.ex.memory.buffer,v.base,v.meta[0]);
  }
  private rebindVisit() {
    const v=this.visit!,mem=v.ex.memory.buffer;
    this.curState=new Uint32Array(mem,v.reg,68);
    this.tmpState=new Uint32Array(mem,v.reg+272,68);
    v.meta=new Uint32Array(mem,v.base,12);
  }
  private reserveVisit(){
    const v=this.visit!;
    const need=v.ex.br_visit_need(v.base);
    if(need>v.capacity){
      const bytes=Math.ceil(need*4/65536)*65536;
      if(v.ex.ss_brot_visit_ptr(bytes)!==v.base) throw Error("Brot visit reservation failed");
      v.capacity=bytes/4;
    }
    if(v.meta.buffer!==v.ex.memory.buffer)this.rebindVisit();
    return v;
  }
  private get retainedHistoryBytes(){return this.visit ? (this.visit.meta[0]-12)*4 : 0;}
  pinFuture(){
    if(!this.visit || this.machineHeld || this.inNegBijection)return 0;
    const v=this.reserveVisit();
    const ticket=v.ex.br_visit_pin(v.base,v.reg,v.capacity);
    if(ticket)this.checkpointInput();
    return ticket;
  }
  savedFuture(index=0){
    const v=this.visit;
    return v ? v.ex.br_visit_ticket(v.base,index) : 0;
  }
  openFuture(ticket:number){
    if(!Number.isInteger(ticket) || ticket<=0 || ticket>0xffffffff || !this.visit || this.machineHeld || this.pointerDown || this.activePointers.size)return false;
    const v=this.reserveVisit();
    if(!v.ex.br_visit_open(v.base,v.reg,ticket,v.capacity))return false;
    this.checkpointInput();
    this.unpackCurrentState(this.curState);
    this.historyStart=(v.meta[9]|0)*4294967296+v.meta[5];
    this.ringHead=this.ringLen=this.simStep-this.historyStart;
    this.ringRedo=0;
    this.inNegBijection=false;
    this.interactionActiveUntilMs=0;
    this.pool.invalidateScene();
    this.computer.noteInput();
    this.emitSnapshot();
    return true;
  }
  // A browser's Math.sin/Math.cos are implementation-defined. Use the
  // original operations for each requested coordinate. Preserve both
  // existing laws and exact binary64 endpoints in the resident visit.
  private juliaPair(steps:number,live:boolean,q0=0,q3=0): [number, number] {
    if (live) {
      const theta=steps*.006;
      return [-.74543+.048*Math.cos(theta)+(q0||0)*.015,
               .11301+.048*Math.sin(theta*1.27)+(q3||0)*.015];
    }
    const theta=steps*.015;
    return [-.74543+.055*Math.cos(theta),.11301+.055*Math.sin(theta*1.31)];
  }
  private advanceJulia(count:number,live:boolean): void {
    const v=this.reserveVisit();
    // Reduce before adding so 53-bit jumps retain all low theta bits.
    const next=(this.juliaThetaSteps+(count>>>0))>>>0;
    const q=live?this.computer.vesselQ:undefined;
    const [re,im]=this.juliaPair(next,live,q?.[0],q?.[3]);
    if(!v.ex.br_visit_julia(v.base,v.reg,count,v.capacity,re,im,live?1:0))
      throw Error("Brot Julia interval outside active branch");
    this.juliaThetaSteps=next;
    this.juliaRe=re;this.juliaIm=im;
    this.phaseShift=readF64(this.curState,64);
    this.simStep+=count;this.ringHead+=count;this.ringLen+=count;
  }
  // The native walk and this projection are a single synchronous operation.
  // A live interior carries the original q pair in the two complex slots.
  // Finish before unpacking, exposing a callback, pinning or editing.
  private finishWalk(status:number): void {
    if(status<2)return;
    const r=this.curState;
    const [re,im]=this.juliaPair(r[66],status===3,readF64(r,56),readF64(r,58));
    writeF64(r,56,re);writeF64(r,58,im);
  }
  private advanceQuiet(n:number){
    const v=this.visit!;
    if(!v.ex.br_visit_span(v.base,v.reg,n))throw Error("Brot visit span mismatch");
    this.simStep+=n;this.ringHead+=n;this.ringLen+=n;
  }
  private ringHead = 0;
  private ringLen = 0;
  private ringRedo = 0;
  private inNegBijection = false;
  // The earliest retained edit can move. The origin of analytic
  // time cannot, since adding an offset to a rounded phase loses bits.
  private historyStart = 0;
  private readonly arrival: Readonly<{
    step: number; theta: number; phase: number; re: number; im: number;
  }>;

  // Pointer & gesture state on #brot-viewport only
  private pointerDown = false;
  private pointerShift = false;
  private pointerLastX = 0;
  private pointerLastY = 0;
  private lastClickMs = -Infinity;
  private lastClickX = 0;
  private lastClickY = 0;
  private activePointers = new Map<number, { x: number; y: number }>();
  private interactionActiveUntilMs = 0;
  private pinch: { re: bigint; im: bigint; log: number; chart?: DyadicChartDescriptor; distance: number } | null = null;
  private tap: { x: number; y: number; t: number; hint: boolean } | null = null;
  private dive: { anchor: {re: bigint; im: bigint; log: number; chart?: DyadicChartDescriptor};
    x: number; y: number; originPx: number; targetX: number; previousLog: number;
    speed: number; elapsed: number; resident?: boolean; follow:boolean; nextFocus:number;
    lastDyadicAim?: number } | null = null;
  private shipReturn(){return isShipPowerKind(this.family);}
  private nested():boolean {
    if(this.dyadicChart.depth>0)return false;
    if(this.shipReturn())return this.log10Zoom>onset&&!!this.basis(this.centerReQ,this.centerImQ,this.log10Zoom);
    if(isMetropolisFamily(this.family))return this.log10Zoom>densityOnset && !!densityOrigin(this.centerReQ,this.centerImQ);
    return this.family==="mandelbrot" && chart(this.centerReQ,this.centerImQ,this.log10Zoom);
  }
  private basis(re:bigint,im:bigint,z:number) {
    if(this.dyadicChart.depth>0)return undefined;
    if(isMetropolisFamily(this.family))return densityOrigin(re,im);
    return this.family==="mandelbrot"?origin(re,im,z>onset):this.shipReturn()?powerOrigin(powerKind(this.family),re,im,z>onset):undefined;
  }
  private lift(){
    return isMetropolisFamily(this.family)?densityShift:shift;
  }
  private reportedBudget():number {
    if(this.dyadicChart.depth>0)return this.maxIter;
    if(this.shipReturn()){
      const {centerReQ:r,centerImQ:i,log10Zoom:z}=this;
      const p=powerLens(this.family,z,r,i);
      if(p){
        const {mant,exp}=computePixelScaleExp(this.family,this.cssW,this.cssH,this.backingH,z,z>onset?this.visit?.ex.br_visit_fraction:undefined);
        const {k}=powerSkip(p,r,i,shift(z),mant,exp,this.backingW,this.backingH);
        return Math.max(this.maxIter,p.prefix+k+2048);
      }
    }
    if(this.family!=="mandelbrot" || !opticalOrigin(this.centerReQ,this.centerImQ,this.log10Zoom))return this.maxIter;
    const z=this.log10Zoom;
    const {mant,exp}=computePixelScaleExp(this.family,this.cssW,this.cssH,this.backingH,z);
    const {skip,remaining}=returnEntry(mant,exp,z,this.backingW,this.backingH,this.centerReQ,this.centerImQ);
    return Math.max(this.maxIter,skip+remaining);
  }
  /** Legacy algebraic return-chart horizon for Mandelbrot stem descent (returns.mjs). */
  private mandelbrotReturnLimit(anchor?:{re:bigint,im:bigint,log:number}): number {
    const a=anchor?.re??this.centerReQ,b=anchor?.im??this.centerImQ;
    const z=anchor?.log??this.log10Zoom,base=origin(a,b,z>onset);
    if(atRoot(a,b))return Number.POSITIVE_INFINITY;
    if(base){
      const bits=Math.log2(Math.max(Math.abs(Number(a-base.re)),Math.abs(Number(b-base.im))));
      return Math.max(onset,z,(640+114+shift(z)-bits)/Math.LOG2E/Math.LN10);
    }
    const p=computePixelScaleExp(this.family,this.cssW,this.cssH,this.backingH,0);
    return (Math.log2(p.mant)+p.exp+FRAC_BITS-PIXEL_GUARD_BITS)*Math.LOG10E*Math.LN2;
  }
  /** Zero artificial depth cap across all 8 fractal families via unified dyadic child-chart re-centering. */
  private precisionLimit(_anchor?:{re:bigint,im:bigint,log:number}): number {
    return Number.POSITIVE_INFINITY;
  }

  // 60 Hz fixed-timestep loop & FPS metrology
  // Keep the same display owner through hold, reentry and disposal.
  private readonly stage=globalThis.window?.__aquariusStage;
  private readonly display=this.stage?.display;
  private runtimeBus: AquariusRuntimeBus | null = null;
  private brotWorld: BrotLiquidLightWorld | null = null;
  private shellWorld: SoftshellWorldBinding | null = null;
  private lastFedFrame = -1;
  private opticalSettled = true;
  private pendingShellState: {
    readout: string;
    guide: string;
    dock: string;
    computerVisible: boolean;
  } | null = null;
  private rafId = 0;
  private lastOpportunity=-1;
  private requestDisplay():void {
    this.rafId=this.display ? this.display.request(this.brotCanvas,this.frameLoop)
                            : requestAnimationFrame(this.frameLoop);
  }
  private running = false;
  private disposed = false;
  private lastFrameMs = 0;
  private lastRendered = 0;
  private samplingMotion = false;
  private machineHeld = false;
  private apertureHeld = false;
  private droppedTicksVal = 0;
  private measuredFps = 0;
  private measuredWorkMs = 0;
  private workSum = 0;
  private workFrames = 0;
  private resizeObserver: ResizeObserver | null = null;

  constructor(mount: BrotComputerMount) {
    this.brotCanvas = mount.brotCanvas;
    this.computerCanvas = mount.computerCanvas;
    this.hitsDiveHint = mount.hitsDiveHint;
    this.onSnapshot = mount.onSnapshot;
    this.onDock = mount.onDock;

    this.brotCtx = this.pool.optics.attach(this.brotCanvas);
    this.computer = new AquariusComputerCore(this.computerCanvas);
    this.pool.onMachine = (ex,mod,bytes) => {
      this.computer.bindMachine(ex,mod,bytes);
      this.bindVisit(ex);
    };

    // The two S7 landmarks share a single M(7,2) centre. Begin at the
    // wider one so holding the spiral can reach the other continuously.
    this.applyLandmarkFields(CURATED_LANDMARKS.mandelbrot[3], 3);
    this.arrival = {
      step: this.simStep, theta: this.juliaThetaSteps, phase: this.phaseShift,
      re: this.juliaRe, im: this.juliaIm,
    };
    this.packCurrentState(this.curState);
    this.ringHead = 0;
    this.ringLen = 0;

    this.resize();
    this.bindViewportEvents();
    window.addEventListener("pagehide",this.saveEntry);
    document.addEventListener("visibilitychange",this.saveHiddenEntry);
    if (typeof ResizeObserver !== "undefined") {
      this.resizeObserver = new ResizeObserver(() => this.resize());
      this.resizeObserver.observe(this.brotCanvas);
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
    this.brotWorld = bus.liquidlight.createBrotWorld();
    void this.brotWorld;
    this.shellWorld = bus.shell.bindWorld({
      program: "brot",
      onRewind: () => {
        if (!this.disposed) this.rewindSteps(1);
      },
    });
    if (this.pendingShellState) {
      this.syncShellUi(this.pendingShellState);
    }
  }

  syncShellUi(state: {
    readout: string;
    guide: string;
    dock: string;
    computerVisible: boolean;
  }): void {
    this.pendingShellState = state;
    if (!this.shellWorld) return;
    const stateKey = `${state.readout}\n${state.guide}\n${state.dock}|${state.computerVisible}`;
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

  setApertureHeld(held: boolean): void {
    this.apertureHeld = held;
  }

  setMachineHeld(held: boolean): void {
    if (this.machineHeld === held) return;
    this.machineHeld = held;
    if(!held)this.claimEntry();
    this.computer.hold(held);
    if (held) {
      this.dive=null;
      this.tap=null;
      this.pinch=null;
      this.activePointers.clear();
      this.pointerDown=false;
    }
  }

  private worldTimer = 0;
  private readonly runMachine = (): void => {
    if (!this.running || this.disposed) return;
    this.advanceDue();
    // The clock owns its next deadline even if the aperture is hidden.
    const delay=this.machineHeld ? 32 : Math.ceil(this.computer.untilNextTick());
    this.worldTimer=window.setTimeout(this.runMachine, Math.max(0, delay));
  };

  // The public exact counter, absolute time and rewind distance must
  // all stay representable. Keep the independent parent clock issuing
  // its ticks at either endpoint, including while the user reverses.
  private canAppend(): boolean {
    return this.simStep<Number.MAX_SAFE_INTEGER && this.ringLen<Number.MAX_SAFE_INTEGER;
  }

  // A missing display is not a missing interval. While there is no finger
  // on the glass the history has at most three parts before the next cut.
  private resolveOutstanding():boolean {
    const max=Number.MAX_SAFE_INTEGER;
    const extending=!this.paused && this.timeDirection===1 && this.canAppend();
    const room=extending?Math.min(max-this.simStep,max-this.ringLen):max;
    let n=this.computer.advanceDueSpan(room);
    if(!n)return false;
    if(this.paused)return true;
    if(this.timeDirection<0){
      const back=Math.min(n,max+this.simStep);
      if(back)this.rewindSteps(back);
      return true;
    }
    if(!extending)return true;
    let changed=false;
    if(this.inNegBijection && this.simStep<this.historyStart){
      const steps=Math.min(n,this.historyStart-this.simStep);
      this.simStep+=steps-1;
      this.applyNegBijectionStep(1);
      n-=steps;
      changed=true;
    }
    if(n && this.ringRedo){
      const steps=Math.min(n,this.ringRedo);
      changed=this.crossSpan(1,steps)||changed;
      n-=steps;
    }
    if(n){
      if(this.family==="julia")this.advanceJulia(n,true);
      else this.advanceQuiet(n);
    }
    if(changed)this.pool.invalidateScene();
    return true;
  }

  private advanceDue(): void {
    const pending = this.machineHeld ? 0 : this.computer.due();
    if(pending===4 && this.visit && !this.pointerDown && !this.activePointers.size &&
       !this.tap && !this.dive && !this.pinch && this.resolveOutstanding())return;
    for (let i=0; i<pending; i++) {
      if (!this.computer.advance()) break;
      // WebKit can switch ownership before the first pagehide. Establish
      // the empty branch once the parent has an epoch, even without touch.
      if(this.computer.ticks===1)this.checkpointInput();
      if(!this.canAppend()){
        if(!this.paused && this.timeDirection<0)this.rewindSteps(1);
        continue;
      }
      // A deliberate hold flies into the precise point under a single finger.
      // The second pointer inherits that same view and takes over immediately.
      if (this.tap && !this.pointerShift && this.activePointers.size===1 &&
          performance.now()-this.tap.t>380) {
        const rect=this.fullRect();
        const [finger]=this.activePointers.values();
        const ex=this.visit!.ex,reg=this.visit!.reg;
        if (!this.dive) {
          const x=(this.tap.x-rect.left)/rect.width, y=(this.tap.y-rect.top)/rect.height;
          const {anchor,u,v,follow}=this.flightTarget(x,y,rect,this.tap.hint);
          ex.br_hold_begin(reg,u,v,this.tap.x,this.tap.y,rect.left,rect.width,+follow);
          // existing input and diagnostic interfaces read the live child.
          this.dive={anchor,x:u,y:v,follow,
            get targetX(){return ex.br_hold_read(0)},get previousLog(){return ex.br_hold_read(1)},
            get speed(){return ex.br_hold_read(2)},get elapsed(){return ex.br_hold_read(3)},
            get nextFocus(){return ex.br_hold_read(4)},get originPx(){return ex.br_hold_read(5)}};
        }
        const d=this.dive;
        if(d.follow && ex.br_hold_focus_due(reg)){
          const deepDyadic = this.dyadicChart.depth > 0;
          if(deepDyadic && d.lastDyadicAim !== undefined && this.log10Zoom < d.lastDyadicAim + 25){
            ex.br_hold_focus(reg,1);
          } else {
            const a=this.pool.aim(d.targetX,d.y,this.buildFrameInput(true));
            if(deepDyadic) d.lastDyadicAim = this.log10Zoom;
            if(a){
              const point=this.pointAt(a.u,a.v);
              const target = deepDyadic ? undefined
                : this.family==="mandelbrot" ? (point.log>onset
                  ? descend(point.re,point.im,point.log,false,this.signedVisit)
                  : acquire(point.re,point.im,point.log))
                : this.shipReturn()&&point.log>onset
                  ? powerDescend(point.re,point.im,point.log,this.signedVisit)
                  : this.shipReturn() ? powerAcquire(powerKind(this.family),point.re,point.im,point.log) : undefined;
              d.anchor=target??point;d.resident=false;
              if(target)d.follow=false;
            }
            ex.br_hold_focus(reg,(a||deepDyadic)?1:0);
            if(a && d.follow && !deepDyadic && this.family==="mandelbrot" &&
               (d.anchor.log>onset?d.nextFocus>this.mandelbrotReturnLimit(d.anchor):
                Math.floor(d.anchor.log*Math.LOG2E*Math.LN10)>=736-128-15&&this.mandelbrotReturnLimit(d.anchor)===onset)){
              const next=descend(d.anchor.re,d.anchor.im,d.anchor.log,true,this.signedVisit);
              if(next){d.anchor=next;d.follow=false;}
            }
          }
        }
        const delta=ex.br_hold_slide(reg,finger.x,finger.y,rect.left,rect.width,
          rect.height,rect.bottom,window.visualViewport?.height??innerHeight,
          d.anchor.log,this.precisionLimit(d.anchor));
        // preserve this engine's final rounding for the original scale.
        const log=ex.br_hold_arrive(delta===0?0:Math.log10(10**delta));
        this.interactionActiveUntilMs=performance.now()+80;
        this.timeDirection=1;
        this.placePoint(d.anchor,d.targetX,d.y,1,log);
        continue;
      }
      if (this.paused) continue;
      if (this.timeDirection < 0) {
        this.rewindSteps(1);
      } else if (this.inNegBijection && this.simStep < this.historyStart) {
        if (this.applyNegBijectionStep(1)) this.pool.invalidateScene();
      } else if (this.ringRedo > 0) {
        if (this.replayRedoStep()) this.pool.invalidateScene();
      } else if (this.family === "julia" && !this.pointerDown) {
        this.advanceJulia(1,true);
      } else {
        this.advanceQuiet(1);
      }
    }
  }

  start(): void {
    if (this.running || this.disposed) return;
    this.running = true;
    this.lastOpportunity=-1;
    this.lastFrameMs = performance.now();
    this.runMachine();

    this.requestDisplay();
  }

  stop(): void {
    this.running = false;
    clearTimeout(this.worldTimer);
    if (this.rafId) {
      if(this.display)this.display.cancel(this.rafId);
      else cancelAnimationFrame(this.rafId);
      this.rafId = 0;
    }
  }

  drained(): Promise<void> { return this.pool.drained(); }

  dispose(): void {
    if (this.disposed) return;
    this.stop();
    this.disposed = true;
    this.unbindViewportEvents();
    window.removeEventListener("pagehide",this.saveEntry);
    document.removeEventListener("visibilitychange",this.saveHiddenEntry);
    this.resizeObserver?.disconnect();
    this.resizeObserver = null;
    window.removeEventListener("resize", this.handleWindowResize);
    window.visualViewport?.removeEventListener("resize", this.handleWindowResize);
    this.pool.dispose();
    this.computer.dispose();
    this.shellWorld?.dispose();
    this.shellWorld = null;
    this.runtimeBus = null;
  }

  resize(): void {
    this.sizeFor(this.display?.read(this.brotCanvas));
  }

  private fullRect():DOMRect {
    return this.display?.rect?.(this.brotCanvas) ?? this.brotCanvas.getBoundingClientRect();
  }

  // Projection can move without changing the camera size or the world.
  // Copy the current bounds. The parent reuses its observation objects.
  private place(view?:BrotDisplayView):void {
    if(view && (view.visibleWidth<1 || view.visibleHeight<1))return;
    const p=view && this.display?.project?.(this.brotCanvas,view);
    const w=p?.width??this.backingW,h=p?.height??this.backingH;
    if(this.brotCanvas.width!==w)this.brotCanvas.width=w;
    if(this.brotCanvas.height!==h)this.brotCanvas.height=h;
    this.pool.project(p?.x??0,p?.y??0,w,h);
  }

  private sizeFor(view?:BrotDisplayView):void {
    if(view && (view.width<1 || view.height<1))return;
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

    if(view)this.pool.drawable(cssW,cssH,dpr,backingW,backingH);
    if (changed) {
      this.pool.invalidateScene();
      this.computer.resize();
      this.runtimeBus?.liquidlight.ensureLattice(backingW, backingH);
    }
    this.place(view);
  }

  // =========================================================================
  // Exact 68-Word N2 Involutory Bitwise XOR Ring Operations
  // =========================================================================

  private packCurrentState(dst: Uint32Array): void {
    q736ToWords(this.centerReQ, dst, 0);
    q736ToWords(this.centerImQ, dst, BIG_WORDS);
    writeF64(dst, 50, this.log10Zoom);
    dst[52] = this.maxIter >>> 0;
    dst[53] = familyIndexOf(this.family) >>> 0;
    dst[54] = paletteIndexOf(this.palette) >>> 0;
    dst[55] = this.landmarkIndex >>> 0;
    writeF64(dst, 56, this.juliaRe);
    writeF64(dst, 58, this.juliaIm);
    writeF64(dst, 60, this.exposure);
    dst[62] = ((this.power & 0xff) | (this.novaFlag ? 0x100 : 0)) >>> 0;
    dst[63] = this.metroSeedBase >>> 0;
    writeF64(dst, 64, this.phaseShift);
    dst[66] = this.juliaThetaSteps >>> 0;
    dst[67] = this.simStep | 0;
  }

  private unpackCurrentState(src: Uint32Array): void {
    const v = this.visit;
    if (v) {
      const clen = v.ex.br_visit_chart_len();
      if (clen >= 4) {
        const cwords = new Uint32Array(v.ex.memory.buffer, v.ex.br_visit_chart_ptr(), clen);
        this.dyadicChart = deserializeChartDescriptor(cwords) ?? emptyChart();
      } else {
        this.dyadicChart = emptyChart();
      }
    }
    this.centerReQ = wordsToQ736(src, 0);
    this.centerImQ = wordsToQ736(src, BIG_WORDS);
    this.log10Zoom = readF64(src, 50);
    this.maxIter = src[52] >>> 0;
    this.family = FAMILY_ORDER[src[53] % FAMILY_ORDER.length] ?? "mandelbrot";
    if(this.dyadicChart.depth===0 && this.shipReturn()&&!powerLoad(this.centerReQ,this.centerImQ,this.signedVisit))
      throw RangeError("missing ship return");
    if(this.dyadicChart.depth===0 && this.family==="mandelbrot"&&!loadAddress(this.centerReQ,this.centerImQ,this.signedVisit))
      throw RangeError("missing signed parent glide");
    this.palette = PALETTE_ORDER[src[54] % PALETTE_ORDER.length] ?? "obsidian_silver";
    const lmList = CURATED_LANDMARKS[this.family];
    this.landmarkIndex = (src[55] >>> 0) % lmList.length;
    this.juliaRe = readF64(src, 56);
    this.juliaIm = readF64(src, 58);
    this.exposure = readF64(src, 60);
    const flags = src[62] >>> 0;
    this.power = flags & 0xff;
    this.novaFlag = (flags & 0x100) !== 0;
    this.metroSeedBase = src[63] >>> 0;
    this.phaseShift = readF64(src, 64);
    this.juliaThetaSteps = src[66] >>> 0;
    this.simStep = this.visit?(this.visit.meta[11]|0)*4294967296+src[67]:(src[67]|0);
  }

  private reserveVisitChart(nextLen: number): ResidentVisit {
    const v = this.visit!;
    const need = v.ex.br_visit_need_chart(v.base, nextLen);
    if (need > v.capacity) {
      const bytes = Math.ceil(need * 4 / 65536) * 65536;
      if (v.ex.ss_brot_visit_ptr(bytes) !== v.base) throw Error("Brot visit reservation failed");
      v.capacity = bytes / 4;
    }
    if (v.meta.buffer !== v.ex.memory.buffer) this.rebindVisit();
    return v;
  }

  /** Commit current mutated logical fields as one exact N2 XOR ring entry (with optional BR_CHART edge) and increment simStep. */
  private commitStateOp(invalidate=true,keepMetroDensity=false){
    const curChartLen = this.visit!.ex.br_visit_chart_len();
    const nextChartWords = serializeChartDescriptor(this.dyadicChart);
    const nextChartLen = nextChartWords.length;
    let chartChanged = curChartLen !== nextChartLen;
    if (!chartChanged) {
      const live = new Uint32Array(this.visit!.ex.memory.buffer, this.visit!.ex.br_visit_chart_ptr(), curChartLen);
      for (let i = 0; i < nextChartLen; i++) {
        if (live[i] !== nextChartWords[i]) { chartChanged = true; break; }
      }
    }
    const v = chartChanged ? this.reserveVisitChart(nextChartLen) : this.reserveVisit();
    this.simStep++;
    this.packCurrentState(this.tmpState);
    if(this.dive)this.dive.resident=false;
    if (chartChanged) {
      new Uint32Array(v.ex.memory.buffer, v.ex.br_visit_chart_next_ptr(), nextChartLen).set(nextChartWords);
      if(v.ex.br_visit_commit_chart(v.base,v.reg,v.capacity,nextChartLen)<0)throw Error("Brot chart visit admission failed");
    } else {
      if(v.ex.br_visit_commit(v.base,v.reg,v.capacity)<0)throw Error("Brot visit admission failed");
    }
    this.historyStart=(v.meta[9]|0)*4294967296+v.meta[5];
    this.ringHead++;this.ringLen++;
    this.ringRedo=0;this.inNegBijection=false;
    if(invalidate)this.pool.invalidateScene(keepMetroDensity);
    this.checkpointInput();
  }

  private applyLandmarkFields(spec: LandmarkSpec, idx: number): void {
    this.family = spec.family;
    this.landmarkIndex = idx;
    this.dyadicChart = emptyChart();
    this.centerReQ = decimalStringToQ736(spec.centerRe);
    this.centerImQ = decimalStringToQ736(spec.centerIm);
    this.log10Zoom = spec.log10Zoom;
    this.maxIter = spec.maxIter;
    if (typeof spec.juliaRe === "number") this.juliaRe = spec.juliaRe;
    if (typeof spec.juliaIm === "number") this.juliaIm = spec.juliaIm;
    this.power = spec.power ?? 3;
    this.novaFlag = spec.id === "newton_nova";
    this.exposure = spec.exposure ?? 1.0;
    this.metroSeedBase = seedForLandmark(spec.family, spec.id);
    this.phaseShift = 0.0;
    this.juliaThetaSteps = 0;
  }

  // =========================================================================
  // Public BrotComputerController API
  // =========================================================================

  async setComputerVisible(visible: boolean): Promise<void> {
    const stage = this.brotCanvas.parentElement;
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

  setComputerCameraPreset(preset: ComputerCameraPreset): void {
    this.computer.setCameraPreset(preset);
  }

  setFamily(family: FractalFamilyId): FractalFamilyId {
    if (this.machineHeld || !this.computer.isCoreReady || !this.canAppend()) return this.family;
    const list = CURATED_LANDMARKS[family] ?? CURATED_LANDMARKS.mandelbrot;
    this.timeDirection = 1;
    this.applyLandmarkFields(list[0], 0);
    this.commitStateOp(true);
    this.computer.noteInput();
    this.emitSnapshot();
    return this.family;
  }

  stepFamily(): FractalFamilyId {
    const cur = familyIndexOf(this.family);
    const next = FAMILY_ORDER[(cur + 1) % FAMILY_ORDER.length];
    return this.setFamily(next);
  }

  getLandmarks(family?: FractalFamilyId): readonly LandmarkSpec[] {
    return CURATED_LANDMARKS[family ?? this.family];
  }

  setLandmark(indexOrId: number | string): LandmarkSpec {
    if (this.machineHeld || !this.computer.isCoreReady || !this.canAppend()) return CURATED_LANDMARKS[this.family][this.landmarkIndex];
    let targetFam = this.family;
    let list = CURATED_LANDMARKS[targetFam];
    let idx = 0;

    if (typeof indexOrId === "number") {
      idx = ((Math.trunc(indexOrId) % list.length) + list.length) % list.length;
    } else {
      const localIdx = list.findIndex((l) => l.id === indexOrId);
      if (localIdx >= 0) {
        idx = localIdx;
      } else {
        // Also support jumping directly by global landmark id across families
        for (const fam of FAMILY_ORDER) {
          const fl = CURATED_LANDMARKS[fam];
          const fi = fl.findIndex((l) => l.id === indexOrId);
          if (fi >= 0) {
            targetFam = fam;
            list = fl;
            idx = fi;
            break;
          }
        }
      }
    }

    const spec = list[idx];
    this.timeDirection = 1;
    this.applyLandmarkFields(spec, idx);
    this.commitStateOp(true);
    this.computer.noteInput();
    this.emitSnapshot();
    return spec;
  }

  stepLandmark(): LandmarkSpec {
    const list = CURATED_LANDMARKS[this.family];
    const nextIdx = (this.landmarkIndex + 1) % list.length;
    return this.setLandmark(nextIdx);
  }

  setPalette(palette: PaletteId): PaletteId {
    if (this.machineHeld || !this.computer.isCoreReady || !this.canAppend()) return this.palette;
    this.palette = palette;
    this.commitStateOp(true, true);
    this.computer.noteInput();
    this.emitSnapshot();
    return this.palette;
  }

  stepPalette(): PaletteId {
    const cur = paletteIndexOf(this.palette);
    const next = PALETTE_ORDER[(cur + 1) % PALETTE_ORDER.length];
    return this.setPalette(next);
  }

  setView(params: {
    centerRe?: string;
    centerIm?: string;
    log10Zoom?: number;
    maxIter?: number;
    juliaRe?: number;
    juliaIm?: number;
    exposure?: number;
  }): void {
    if (this.machineHeld || !this.computer.isCoreReady || !this.canAppend()) return;
    if(params.centerRe!==undefined||params.centerIm!==undefined||Number.isFinite(params.log10Zoom)){
      const z=Number.isFinite(params.log10Zoom)?Math.max(MIN_LOG10_ZOOM,params.log10Zoom!):this.log10Zoom;
      const label=(x?:string)=>x?.startsWith("m.")?"m":x?.startsWith("s7.")?"s7":"";
      const symbolic=label(params.centerRe);
      if(symbolic!==label(params.centerIm))throw RangeError("an orbit address needs both axes");
      const wantDepth = !symbolic ? targetChartDepth(z) : 0;
      const hasExplicitCoords = params.centerRe!==undefined || params.centerIm!==undefined;
      let usedDyadic = false;
      if (!symbolic && (this.dyadicChart.depth > 0 || wantDepth > 0)) {
        // Check if this coordinate belongs to a legacy algebraic return chart first (only when depth === 0)
        let stayAlgebraic = false;
        if (this.dyadicChart.depth === 0) {
          const candRe = params.centerRe === undefined ? this.centerReQ : decimalStringToQ736(params.centerRe);
          const candIm = params.centerIm === undefined ? this.centerImQ : decimalStringToQ736(params.centerIm);
          const candPrior = this.nested() && !hasExplicitCoords ? this.log10Zoom : 0;
          if (this.basis(candRe, candIm, candPrior)) stayAlgebraic = true;
        }
        if (!stayAlgebraic) {
          usedDyadic = true;
          if (hasExplicitCoords) {
            const qBits = CHART_BASE_FRAC + wantDepth * CHART_STEP_BITS;
            const curExact = exactFromChart(this.dyadicChart, this.centerReQ, this.centerImQ);
            const curShift = BigInt(qBits - curExact.qBits);
            const exRe = params.centerRe !== undefined
              ? decimalStringToExact(params.centerRe, qBits)
              : (curShift >= 0n ? curExact.re << curShift : curExact.re >> (-curShift));
            const exIm = params.centerIm !== undefined
              ? decimalStringToExact(params.centerIm, qBits)
              : (curShift >= 0n ? curExact.im << curShift : curExact.im >> (-curShift));
            const pt = exactToDyadicPoint(exRe, exIm, qBits, wantDepth);
            this.dyadicChart = pt.chart;
            this.centerReQ = pt.localReQ;
            this.centerImQ = pt.localImQ;
          } else {
            const pt = rechartDyadicPoint(this.dyadicChart, this.centerReQ, this.centerImQ, wantDepth);
            this.dyadicChart = pt.chart;
            this.centerReQ = pt.localReQ;
            this.centerImQ = pt.localImQ;
          }
          this.log10Zoom = z;
        }
      }
      if (!usedDyadic) {
        let re=params.centerRe===undefined?this.centerReQ:readCoordinate(true,params.centerRe,z);
        let im=params.centerIm===undefined?this.centerImQ:readCoordinate(false,params.centerIm,z);
        const moving=this.nested() && !symbolic;
        if(moving && (params.centerRe!==undefined)!==(params.centerIm!==undefined))
          throw RangeError("a change of chart needs both axes");
        const prior=moving&&params.centerRe===undefined?this.log10Zoom:0;
        if(this.shipReturn()&&!powerLoad(re,im,this.signedVisit))throw RangeError("missing ship return");
        if(this.family==="mandelbrot"&&!loadAddress(re,im,this.signedVisit))
          throw RangeError("missing signed parent glide");
        const local=this.basis(re,im,symbolic?z:prior);
        if(symbolic&&isMetropolisFamily(this.family)&&z<=densityOnset)throw RangeError("outside the density chart");
        if(symbolic&&(!local||coordinate(true,re,z,0,true,local.re)!==params.centerRe||
           coordinate(false,im,z,0,true,local.im)!==params.centerIm))throw RangeError("outside the orbit chart");
        const next=z;
        if(local&&!symbolic){
          const point={re,im,log:prior};
          const back=this.family==="mandelbrot"?widen(point,next,this.signedVisit):this.shipReturn()?powerWiden(point,next,this.signedVisit):point;
          if(back!==point){re=back.re;im=back.im;}
          else {
            re=rechart(re,local.re,prior,next,this.lift());
            im=rechart(im,local.im,prior,next,this.lift());
          }
        }
        if(this.family==="mandelbrot"&&local&&next>onset){
          const {mant,exp}=computePixelScaleExp(this.family,this.cssW,this.cssH,this.backingH,next);
          returnEntry(mant,exp,next,this.backingW,this.backingH,re,im);
        }
        this.dyadicChart = emptyChart();
        this.centerReQ=re;
        this.centerImQ=im;
        this.log10Zoom=next;
      }
    }
    if (typeof params.maxIter === "number" && Number.isFinite(params.maxIter)) {
      this.maxIter = Math.max(32, Math.round(params.maxIter));
    }
    if (typeof params.juliaRe === "number" && Number.isFinite(params.juliaRe)) {
      this.juliaRe = params.juliaRe;
    }
    if (typeof params.juliaIm === "number" && Number.isFinite(params.juliaIm)) {
      this.juliaIm = params.juliaIm;
    }
    if (typeof params.exposure === "number" && Number.isFinite(params.exposure)) {
      this.exposure = Math.max(0.25, Math.min(3.0, params.exposure));
    }
    this.commitStateOp(true);
    this.computer.noteInput();
    this.emitSnapshot();
  }

  // Express both endpoints on the same Q32.736 lattice. Never subtract two
  // deep absolute coordinates as JavaScript numbers. A moving pinch midpoint
  // is a translation too, even when the distance between fingers is constant.
  private offsetAt(x: number, y: number, log: number, nested=this.nested(), dyadicExpOverride?: number): [bigint, bigint] {
    const dyExp = dyadicExpOverride ?? this.dyadicChart.dyadicExp;
    const useFrac = dyExp === 0 && (this.family==="mandelbrot" || (isMetropolisFamily(this.family)&&log>densityOnset) || (this.shipReturn()&&log>onset));
    const { mant, exp } = computePixelScaleExp(this.family, this.cssW, this.cssH, this.backingH, log, useFrac ? this.visit?.ex.br_visit_fraction : undefined);
    const shiftExp = exp + (nested ? this.lift()(log) : dyExp);
    const u = doubleExpToQ736((x - 0.5) * this.backingW * mant, shiftExp);
    const v = doubleExpToQ736((y - 0.5) * this.backingH * mant, shiftExp);
    if (isMetropolisFamily(this.family)) return [v, u];
    return [u, this.family === "burning_ship" ? v : -v];
  }

  // A sideways steer moves the eye away from the canvas centre. Project
  // the exact root again after each release, pan, resize or rewind. Subtract
  // in Q32.736 first. Only the ratios used for hit testing are floating point.
  private flightTarget(x:number, y:number, rect:DOMRect, hint=false) {
    if(this.dyadicChart.depth===0 && this.family==="mandelbrot"){
      const log=this.log10Zoom;
      const [halfW,halfH]=this.offsetAt(1,1,log);
      const hit=(re:bigint,im:bigint,label=false)=>{
        const u=.5+.5*Number(re-this.centerReQ)/Number(halfW);
        const v=.5+.5*Number(im-this.centerImQ)/Number(halfH);
        if(u>=0&&u<=1&&v>=0&&v<=1&&(label||
            Math.hypot((x-u)*rect.width,(y-v)*rect.height)<=9)){
          return {anchor:{re,im,log},u,v,follow:false};
        }
      };
      const local=origin(this.centerReQ,this.centerImQ,log>onset||
        Math.floor(log*Math.LOG2E*Math.LN10)>=736-128-15);
      const eye=local && hit(local.re,local.im);
      if(eye)return eye;
      const v=this.visit;
      if(v && !local && log<=onset){
        const saved=v.ex.br_hold_anchor(v.base);
        if(saved){
          const q=new Uint32Array(v.ex.memory.buffer,saved,2*BIG_WORDS);
          const re=wordsToQ736(q,0),im=wordsToQ736(q,BIG_WORDS);
          const prior=hit(re,im);
          if(prior && origin(re,im,true) && atRoot(re,im))return prior;
        }
      }
      if(log<=onset)for(const index of [3,2,4]){
        const spec=CURATED_LANDMARKS.mandelbrot[index];
        const held=hit(decimalStringToQ736(spec.centerRe),decimalStringToQ736(spec.centerIm),hint&&index===3);
        if(held)return held;
      }
    }
    if(this.dyadicChart.depth===0 && this.shipReturn()&&this.log10Zoom>5){
      const {centerReQ:re,centerImQ:im,log10Zoom:log}=this;
      let p=powerOrigin(powerKind(this.family),re,im,log>onset);
      const v=this.visit;
      if(!p&&log<=onset&&v){
        const anchor=v.ex.br_hold_anchor(v.base);
        if(anchor){
          const a=new Uint32Array(v.ex.memory.buffer,anchor,2*BIG_WORDS);
          p=powerOrigin(powerKind(this.family),wordsToQ736(a,0),wordsToQ736(a,BIG_WORDS),true);
        }
      }
      if(p){
        const [a,b]=this.offsetAt(1,1,log);
        const u=.5+.5*Number(p.re-re)/Number(a),v=.5+.5*Number(p.im-im)/Number(b);
        if(u>=0&&u<=1&&v>=0&&v<=1&&Math.hypot((u-x)*rect.width,(v-y)*rect.height)<=9)
          return {anchor:{re:p.re,im:p.im,log},u,v,follow:false};
      }
    }
    if(this.dyadicChart.depth===0 && isMetropolisFamily(this.family)){
      const [halfRe,halfIm]=this.offsetAt(1,1,this.log10Zoom);
      const p=this.pointAt(x,y);
      const z=holdDensity(p.re,p.im,2*Math.abs(Number(halfRe))*2**-FRAC_BITS/rect.height);
      if(z){
        const u=.5+.5*Number(z.im-this.centerImQ)/Number(halfIm);
        const v=.5+.5*Number(z.re-this.centerReQ)/Number(halfRe);
        if(u>0&&u<1&&v>0&&v<1)return {anchor:{...z,log:this.log10Zoom},u,v,follow:false};
      }
    }
    const a=this.pool.aim(x,y,this.buildFrameInput(true));
    const u=a?.u??x,v=a?.v??y;
    const point=this.pointAt(u,v);
    const branch = this.dyadicChart.depth===0 && a && this.family==="mandelbrot" && (point.log>onset
      ? descend(point.re,point.im,point.log,false,this.signedVisit)
      : point.log+1.25>onset&&this.mandelbrotReturnLimit(point)===onset&&descend(point.re,point.im,point.log,true,this.signedVisit));
    const ship = this.dyadicChart.depth===0 && a && this.shipReturn()&&point.log>onset && powerDescend(point.re,point.im,point.log,this.signedVisit);
    return {anchor:ship||branch||point,u,v,follow:!ship&&!branch&&!isMetropolisFamily(this.family)};
  }

  private pointAt(x: number, y: number) {
    const [dx, dy] = this.offsetAt(x, y, this.log10Zoom);
    if (this.dyadicChart.depth > 0) {
      const pt = normalizeDyadicPoint(this.dyadicChart, this.centerReQ + dx, this.centerImQ + dy);
      return { re: pt.localReQ, im: pt.localImQ, log: this.log10Zoom, chart: pt.chart };
    }
    return { re: this.centerReQ + dx, im: this.centerImQ + dy, log: this.log10Zoom, chart: this.dyadicChart };
  }

  zoomAt(nx: number, ny: number, factor: number): void {
    if (!Number.isFinite(factor) || factor <= 0 || factor === 1) return;
    const cx = Math.max(0, Math.min(1, Number.isFinite(nx) ? nx : 0.5));
    const cy = Math.max(0, Math.min(1, Number.isFinite(ny) ? ny : 0.5));
    this.placePoint(this.pointAt(cx, cy), cx, cy, factor);
  }

  private placePoint(anchor: { re: bigint; im: bigint; log: number; chart?: DyadicChartDescriptor }, x: number, y: number, scale: number, destination?:number) {
    if (this.machineHeld || !this.computer.isCoreReady || !this.canAppend()) return;
    const nextZoom=destination??Math.max(MIN_LOG10_ZOOM,Math.min(this.precisionLimit(anchor),anchor.log+Math.log10(scale)));
    const d=this.dive;
    const anchorChart = anchor.chart ?? (this.dyadicChart.depth > 0 ? this.dyadicChart : emptyChart());
    if (anchorChart.depth === 0 && this.dyadicChart.depth === 0) {
      if(this.family==="mandelbrot")anchor=widen(anchor,nextZoom,this.signedVisit);
      else if(this.shipReturn())anchor=powerWiden(anchor,nextZoom,this.signedVisit);
    }
    const relative = (anchorChart.depth === 0 && this.dyadicChart.depth === 0) ? this.basis(anchor.re,anchor.im,anchor.log) : undefined;
    const wantDepth = relative ? 0 : targetChartDepth(nextZoom);

    if (wantDepth > 0 || this.dyadicChart.depth > 0 || anchorChart.depth > 0) {
      const recharted = rechartDyadicPoint(anchorChart, anchor.re, anchor.im, wantDepth);
      const [dx, dy] = this.offsetAt(x, y, nextZoom, false, recharted.chart.dyadicExp);
      const placed = normalizeDyadicPoint(recharted.chart, recharted.localReQ - dx, recharted.localImQ - dy);
      if (placed.localReQ === this.centerReQ && placed.localImQ === this.centerImQ &&
          placed.chart.depth === this.dyadicChart.depth && nextZoom === this.log10Zoom) return;
      this.interactionActiveUntilMs = performance.now() + 120;
      this.dyadicChart = placed.chart;
      this.centerReQ = placed.localReQ;
      this.centerImQ = placed.localImQ;
      this.log10Zoom = nextZoom;
      if (d && d.anchor === anchor && recharted.chart.depth > anchorChart.depth) {
        d.anchor = { re: recharted.localReQ, im: recharted.localImQ, log: anchor.log, chart: recharted.chart };
        d.resident = false;
      }
      if (this.family === "newton") {
        this.maxIter = Math.max(this.maxIter, 128 + 64 * Math.ceil(Math.max(0, nextZoom - 1.75) / 4));
      } else if (!isMetropolisFamily(this.family)) {
        const adaptiveIter = Math.max(512, 256 * Math.ceil((512 + Math.max(0, nextZoom) * 80) / 256));
        if (adaptiveIter > this.maxIter) this.maxIter = adaptiveIter;
      }
      this.commitStateOp(true);
      this.computer.noteInput();
      this.emitSnapshot();
      return;
    }

    const root=this.family==="mandelbrot"?atRoot(anchor.re,anchor.im):relative?.re===anchor.re&&relative.im===anchor.im;
    if(destination!==undefined && d &&
       !this.inNegBijection && !this.ringRedo && nextZoom!==this.log10Zoom){
      const centered=x===.5 && y===.5;
      const limit=this.family==="mandelbrot"||this.shipReturn()?onset:isMetropolisFamily(this.family)?densityOnset:Infinity;
      const within=root||Math.max(this.log10Zoom,nextZoom)<=limit;
      if(centered ? (within||!relative)&&this.centerReQ===anchor.re&&this.centerImQ===anchor.im : within){
        const v=this.reserveVisit();
        if(!centered && (!d.resident || d.anchor!==anchor)){
          q736ToWords(anchor.re,this.tmpState,0);
          q736ToWords(anchor.im,this.tmpState,BIG_WORDS);
          d.resident=d.anchor===anchor;
        }
        const base=centered?0:Math.log2(2*computeBaseHalfHeight(this.family,this.cssW,this.cssH)/Math.max(1,this.backingH));
        // Keep the scale selected by each plate. A browser rounding
        // difference is carried by the existing signed scale witness.
        const scale=this.family==="mandelbrot" || centered ? undefined :
          computePixelScaleExp(this.family,this.cssW,this.cssH,this.backingH,nextZoom,(isMetropolisFamily(this.family)&&nextZoom>densityOnset)||(this.shipReturn()&&nextZoom>onset)?v.ex.br_visit_fraction:undefined);
        if(scale&&relative)scale.exp+=this.lift()(nextZoom);
        if(v.ex.br_hold_commit(v.base,v.reg,v.capacity,nextZoom,base,this.backingW,this.backingH,
                              scale?.mant??0,scale?.exp??0)){
          if(!centered){
            // decode the native signed offsets in the aperture's bigint format.
            const dx=v.ex.br_hold_dx(),dy=v.ex.br_hold_dy();
            this.centerReQ=anchor.re+((dx>>10n)<<(dx&1023n));
            this.centerImQ=anchor.im+((dy>>10n)<<(dy&1023n));
          }
          this.interactionActiveUntilMs=performance.now()+120;
          this.log10Zoom=nextZoom;
          this.maxIter=this.curState[52];
          this.simStep++;this.ringHead++;this.ringLen++;
          this.pool.invalidateScene();
          this.computer.noteInput();
          this.emitSnapshot();
          return;
        }
      }
    }
    const [dx,dy]=this.offsetAt(x,y,nextZoom,!!relative);
    const re=(relative?rechart(anchor.re,relative.re,anchor.log,nextZoom,this.lift()):anchor.re)-dx;
    const im=(relative?rechart(anchor.im,relative.im,anchor.log,nextZoom,this.lift()):anchor.im)-dy;
    if (re === this.centerReQ && im === this.centerImQ && nextZoom === this.log10Zoom) return;
    this.interactionActiveUntilMs = performance.now()+120;
    this.centerReQ = re;
    this.centerImQ = im;
    this.log10Zoom = nextZoom;
    if(this.family==="newton"){
      this.maxIter=Math.max(this.maxIter,128+64*Math.ceil(Math.max(0,nextZoom-1.75)/4));
    }else if (!isMetropolisFamily(this.family)) {
      // Smoothly scale iteration ceiling with zoom depth without any 100k ceiling
      const adaptiveIter = Math.max(512,
        256*Math.ceil((512+Math.max(0,nextZoom)*80)/256));
      if (adaptiveIter > this.maxIter) this.maxIter = adaptiveIter;
    }
    this.commitStateOp(true);
    this.computer.noteInput();
    this.emitSnapshot();
  }

  panBy(dnx: number, dny: number): void {
    if (this.machineHeld || !this.computer.isCoreReady || !this.canAppend()) return;
    if (!Number.isFinite(dnx) || !Number.isFinite(dny)) return;
    const useFrac = this.dyadicChart.depth === 0 && ((isMetropolisFamily(this.family)&&this.log10Zoom>densityOnset)||(this.shipReturn()&&this.log10Zoom>onset));
    const ps = computePixelScaleExp(this.family, this.cssW, this.cssH, this.backingH, this.log10Zoom,
      useFrac ? this.visit?.ex.br_visit_fraction : undefined);
    if(this.nested())ps.exp+=this.lift()(this.log10Zoom);
    else ps.exp += this.dyadicChart.dyadicExp;
    if (isMetropolisFamily(this.family)) {
      this.centerReQ -= doubleExpToQ736(dny * this.backingH * ps.mant, ps.exp);
      this.centerImQ -= doubleExpToQ736(dnx * this.backingW * ps.mant, ps.exp);
    } else {
      this.centerReQ -= doubleExpToQ736(dnx * this.backingW * ps.mant, ps.exp);
      const imSign = this.family === "burning_ship" ? -1 : 1;
      this.centerImQ += doubleExpToQ736(imSign * dny * this.backingH * ps.mant, ps.exp);
    }
    if (this.dyadicChart.depth > 0) {
      const norm = normalizeDyadicPoint(this.dyadicChart, this.centerReQ, this.centerImQ);
      this.dyadicChart = norm.chart;
      this.centerReQ = norm.localReQ;
      this.centerImQ = norm.localImQ;
    }
    this.commitStateOp(true);
    this.computer.noteInput();
    this.emitSnapshot();
  }

  resetView(): void {
    if (this.machineHeld || !this.computer.isCoreReady || !this.canAppend()) return;
    const list = CURATED_LANDMARKS[this.family];
    this.timeDirection = 1;
    this.applyLandmarkFields(list[0], 0);
    this.commitStateOp(true);
    this.computer.noteInput();
    this.emitSnapshot();
  }

  toggleRewind(): TimeDirection {
    return this.setTimeDirection(this.timeDirection === 1 ? -1 : 1);
  }

  setTimeDirection(dir: TimeDirection): TimeDirection {
    this.timeDirection = dir;
    this.checkpointInput();
    if (dir === -1) {
      this.paused = false;
    }
    this.computer.noteInput();
    this.emitSnapshot();
    return this.timeDirection;
  }

  private applyNegBijectionStep(dir: 1 | -1): boolean {
    this.simStep += dir;
    this.inNegBijection = this.simStep < this.historyStart;
    const rel = this.simStep - this.arrival.step;
    if (rel === 0) {
      this.juliaThetaSteps = this.arrival.theta;
      this.phaseShift = this.arrival.phase;
      this.juliaRe = this.arrival.re;
      this.juliaIm = this.arrival.im;
    } else {
      this.juliaThetaSteps = (this.arrival.theta + rel) | 0;
      const twoPi = Math.PI * 2;
      this.phaseShift = (((this.arrival.phase + rel * 0.025) % twoPi) + twoPi) % twoPi;
      if (this.family === "julia") {
        const theta = this.juliaThetaSteps * 0.015;
        this.juliaRe = -0.74543 + 0.055 * Math.cos(theta);
        this.juliaIm = 0.11301 + 0.055 * Math.sin(theta * 1.31);
      }
    }
    this.packCurrentState(this.curState);
    if(this.visit)this.visit.meta[11]=Math.floor(this.simStep/4294967296);
    return true;
  }

  private replayRedoStep(): boolean {
    return this.crossSpan(1,1);
  }

  /**
   * Bit-exact involutory N2 bitwise XOR rewind across all t in (-infinity, +infinity):
   * replays every recorded gesture back to the first visit state, then steps smoothly past t = 0 into
   * unbounded signed negative time via an exact 0-byte-history modular bijection.
   */
  private crossSpan(dir: 1|-1,count: number){
    const v=this.visit!;
    const changed=v.ex.br_visit_walk(v.base,v.reg,dir,count);
    if(changed<0)throw Error("Brot interval outside active branch");
    this.finishWalk(changed);
    this.ringHead+=dir*count;this.ringLen+=dir*count;this.ringRedo-=dir*count;
    this.unpackCurrentState(this.curState);
    return changed!==0;
  }
  private advancePhase(count: number){
    const v=this.reserveVisit();
    if(!v.ex.br_visit_phase(v.base,v.reg,count,v.capacity))throw Error("Brot phase out of range");
    this.ringHead+=count;this.ringLen+=count;
    this.unpackCurrentState(this.curState);
  }
  rewindSteps(steps=1){
    if(this.machineHeld||!this.computer.isCoreReady)return false;
    const n=Math.trunc(steps);
    if(!Number.isSafeInteger(n)||n<=0)return false;
    if(!Number.isSafeInteger(this.simStep-n))return false;
    const span=Math.min(this.ringLen,n);
    let change=span>0&&this.crossSpan(-1,span);
    if(n>span){
      if(!this.inNegBijection)this.historyStart=this.simStep;
      this.simStep-=n-span-1;
      this.applyNegBijectionStep(-1);
      change=true;
    }
    if(change)this.pool.invalidateScene();
    this.computer.noteInput();this.emitSnapshot();
    return true;
  }

  togglePause(): boolean {
    return this.setPaused(!this.paused);
  }

  setPaused(paused: boolean): boolean {
    this.paused = paused;
    this.checkpointInput();
    this.emitSnapshot();
    return this.paused;
  }

  /** Deterministic signed exact step (N2 involutory proof: stepExact(+N) then stepExact(-N) restores exact digest). */
  stepExact(n:number){
    if(this.machineHeld||!this.computer.isCoreReady)return;
    let count=Math.trunc(n);
    if(!Number.isSafeInteger(count)||!count)return;
    if(!this.pointerDown && !this.activePointers.size)this.interactionActiveUntilMs=0;
    this.checkpointInput();
    if(count<0){this.rewindSteps(-count);return;}
    if(!Number.isSafeInteger(this.simStep+count) ||
       !Number.isSafeInteger(this.simStep+count-this.historyStart))return;
    let change=false;
    if(this.inNegBijection&&this.simStep<this.historyStart){
      const span=Math.min(count,this.historyStart-this.simStep);
      this.simStep+=span-1;
      this.applyNegBijectionStep(1);
      count-=span;
      change=true;
    }
    if(count&&this.ringRedo>0){
      const span=Math.min(count,this.ringRedo);
      change=this.crossSpan(1,span)||change;
      count-=span;
    }
    if(count){
      if(this.family==="julia")this.advanceJulia(count,false);
      else this.advancePhase(count);
      change=true;
    }
    if(change)this.pool.invalidateScene();
    this.emitSnapshot();
  }

  /** 128-bit deterministic hex digest over the full canonical 68-word N2 state + ring cursor + Metropolis counter. */
  stateDigest(): string {
    let h0 = 0x811c9dc5 >>> 0;
    let h1 = 0x9e3779b9 >>> 0;
    let h2 = 0x85ebca6b >>> 0;
    let h3 = 0xc2b2ae35 >>> 0;

    const mix = (v: number): void => {
      const x = v >>> 0;
      h0 = Math.imul((h0 ^ x) >>> 0, 0x01000193) >>> 0;
      h1 = Math.imul((h1 ^ ((x + 0x9e3779b9) >>> 0)) >>> 0, 0x85ebca6b) >>> 0;
      h2 = (((h2 << 13) | (h2 >>> 19)) ^ h0 ^ x) >>> 0;
      h3 = (Math.imul((h3 ^ h1 ^ ((x >>> 16) | (x << 16))) >>> 0, 0x27d4eb2f) + h2) >>> 0;
    };

    for (let i = 0; i < STATE_WORDS; i++) mix(this.curState[i]);
    if (this.dyadicChart.depth > 0) {
      const cw = serializeChartDescriptor(this.dyadicChart);
      for (let i = 0; i < cw.length; i++) mix(cw[i]);
    }
    if((this.simStep|0)!==this.simStep)mix(Math.floor(this.simStep/4294967296));
    if (isMetropolisFamily(this.family)) {
      mix(this.pool.metropolisSamples);
    }

    const hex = (u: number): string => (u >>> 0).toString(16).padStart(8, "0");
    return `${hex(h0)}${hex(h1)}${hex(h2)}${hex(h3)}`;
  }

  probePixel(nx: number, ny: number): PixelProbeResult {
    return this.pool.probePixel(nx, ny, this.buildFrameInput(false));
  }

  waitForPlateReady(timeoutMs = 15000, targetStage: 1 | 2 = 2): Promise<boolean> {
    return this.pool.waitForPlateReady(timeoutMs, targetStage);
  }

  private readPrecision(): BrotComputerSnapshot["precisionMode"] {
    return isMetropolisFamily(this.family)
      ? "metropolis"
      : this.log10Zoom<=1.75 ? "double"
      : "perturbation_bla";
  }

  private dockSnapshot(): BrotDockSnapshot {
    const list = CURATED_LANDMARKS[this.family];
    const lm = list[this.landmarkIndex] ?? list[0];
    const zoom = this.log10Zoom;
    return {
      family: this.family, landmarkId: lm.id, landmarkLabel: lm.label,
      palette: this.palette, log10Zoom: zoom, diving: this.dive !== null,
      get zoomLabel() { return formatZoomLabel(zoom); },
      maxIter: this.reportedBudget(), precisionMode: this.readPrecision(),
      metropolisSamples: this.pool.metropolisSamples,
      simStep: this.simStep, timeDirection: this.timeDirection, paused: this.paused,
      computerVisible: this.computer.visible, plateWidth: this.pool.plateWidth,
      plateHeight: this.pool.plateHeight, fps: Number(this.measuredFps.toFixed(1)),
      workMs: Number(this.measuredWorkMs.toFixed(2)),
    };
  }

  getSnapshot(): BrotComputerSnapshot {
    // Capture the exact values for this observation. The required decimal
    // precision changes with depth even when the anchor stays fixed.
    const {centerReQ,centerImQ,log10Zoom,dyadicChart}=this,nested=this.nested();
    const center=nested?this.basis(centerReQ,centerImQ,log10Zoom):undefined;
    const digits=Math.max(24,Math.ceil(Math.max(0,log10Zoom))+30);
    const exactCenter = dyadicChart.depth > 0 ? exactFromChart(dyadicChart, centerReQ, centerImQ) : null;
    const lmList = CURATED_LANDMARKS[this.family];
    const lm = lmList[this.landmarkIndex] ?? lmList[0];

    const compSlab = this.computer.getSlabBreakdown();
    const poolSlab = this.pool.getSlabBreakdown();
    const slabBreakdown: Record<string, number> = {
      ...compSlab,
      ...poolSlab,
      n2CurrentState: this.curState.byteLength,
      n2NextState: this.tmpState.byteLength,
      n2Origin: STATE_WORDS*4,
      n2VisitHeader: 48,
    };
    let workingSlabBytes = 0;
    for (const v of Object.values(slabBreakdown)) workingSlabBytes += v;

    const precisionMode = this.readPrecision();

    return {
      family: this.family,
      familyIndex: familyIndexOf(this.family),
      landmarkId: lm.id,
      landmarkIndex: this.landmarkIndex,
      landmarkCount: lmList.length,
      landmarkLabel: lm.label,
      palette: this.palette,
      paletteIndex: paletteIndexOf(this.palette),

      get centerRe(){return exactCenter ? exactToDecimalString(exactCenter.re, exactCenter.qBits, digits) : coordinate(true,centerReQ,log10Zoom,digits,nested,center?.re);},
      get centerIm(){return exactCenter ? exactToDecimalString(exactCenter.im, exactCenter.qBits, digits) : coordinate(false,centerImQ,log10Zoom,digits,nested,center?.im);},
      log10Zoom: this.log10Zoom,
      diving: this.dive!==null,
      zoomLabel: formatZoomLabel(this.log10Zoom),
      maxIter: this.reportedBudget(),
      precisionMode,
      refOrbitLen: this.pool.refOrbitLen,
      blaNodes: this.pool.blaNodes,
      glitchRebases: this.pool.glitchRebases,
      juliaRe: this.juliaRe,
      juliaIm: this.juliaIm,
      metropolisSamples: this.pool.metropolisSamples,
      metropolisTarget: this.pool.metropolisTarget,
      metropolisAcceptRate: Number(this.pool.metropolisAcceptRate.toFixed(4)),
      exposure: Number(this.exposure.toFixed(3)),

      workingSlabBytes,
      retainedHistoryBytes: this.retainedHistoryBytes,
      retainedChanges: this.visit?.meta[6] ?? 0,
      workingSlabKb: Number((workingSlabBytes / 1024).toFixed(1)),
      slabBreakdown,
      fps: Number(this.measuredFps.toFixed(1)),
      workMs: Number(this.measuredWorkMs.toFixed(2)),

      simStep: this.simStep,
      timeDirection: this.timeDirection,
      paused: this.paused,
      rewindDepth: this.ringLen,
      rewindCapacity: this.ringLen+this.ringRedo,

      computerVisible: this.computer.visible,
      computerBackend: this.computer.backend,
      computerTicks: this.computer.ticks,
      droppedTicks: this.droppedTicksVal,
      simUnits: this.computer.simUnits,
      vesselQ: this.computer.vesselQ.slice(),
      vesselFlux: this.computer.vesselFlux.slice(),
      vesselMeterNorm: this.computer.vesselMeterNorm.slice(),
      stateMutationSeq: this.computer.stateMutationSeq,

      brotBackend: this.pool.backend,
      brotStage: this.pool.presentedStage,
      plateWidth: this.pool.plateWidth,
      plateHeight: this.pool.plateHeight,
      framesRendered: this.pool.framesRendered,
      workersReady: this.pool.workersReady,
      sharedSlabActive: this.pool.sharedSlabActive,
      isSettled: this.pool.isSettled,
    };
  }

  private emitSnapshot(): void {
    this.onDock?.(this.dockSnapshot());
    if (this.onSnapshot) {
      this.onSnapshot(this.getSnapshot());
    }
  }

  /** Evaluate the actual complex coordinate at display time between
   * two committed machine steps. The shader receives a new orbit and
   * pixel scale, never a stretched copy of the previous image. */
  private displayInput(isInteractive: boolean, isAnimating: boolean, releaseX?: number): BrotFrameInput {
    const input=this.buildFrameInput(isInteractive,isAnimating);
    const v=this.visit;
    if(v && this.family==="julia" && !this.paused && !this.machineHeld && !this.pointerDown &&
       !this.inNegBijection){
      const remaining=Math.min(1,Math.max(0,this.computer.untilNextTick()*.06));
      const part=Math.round((this.timeDirection<0?remaining:1-remaining)*16777216);
      const ptr=v.ex.br_visit_view(v.base,v.reg,this.timeDirection,part);
      if(ptr){
        const mem=v.ex.memory.buffer;
        if(this.juliaView?.buffer!==mem || this.juliaView.byteOffset!==ptr)
          this.juliaView=new Float64Array(mem,ptr,3);
        const q=this.juliaView;
        const [juliaRe,juliaIm]=this.juliaPair(q[0],true,q[1],q[2]);
        return {...input,juliaRe,juliaIm};
      }
    }
    const d=this.dive;
    if (!d) return input;
    let target=d.targetX;
    // A lift can arrive between two clocks. Apply its final horizontal
    // displacement at the display time, without another simulation step.
    if(releaseX!==undefined && this.tap){
      const box=this.fullRect();
      target=v!.ex.br_hold_x(releaseX,box.left,box.width);
    }
    if(d.previousLog===this.log10Zoom&&target===d.targetX)return input;
    const log=v!.ex.br_hold_display(v!.reg,this.computer.untilNextTick());
    const anchorChart = d.anchor.chart ?? (this.dyadicChart.depth > 0 ? this.dyadicChart : emptyChart());
    const a = (anchorChart.depth === 0 && this.dyadicChart.depth === 0)
      ? (this.family==="mandelbrot"?widen(d.anchor,log):this.shipReturn()?powerWiden(d.anchor,log,this.signedVisit):d.anchor)
      : d.anchor;
    const relative = (anchorChart.depth === 0 && this.dyadicChart.depth === 0) ? this.basis(a.re,a.im,a.log) : undefined;
    const wantDepth = relative ? 0 : targetChartDepth(log);
    if (wantDepth > 0 || anchorChart.depth > 0 || this.dyadicChart.depth > 0) {
      const recharted = rechartDyadicPoint(anchorChart, a.re, a.im, wantDepth);
      const [dx, dy] = this.offsetAt(target, d.y, log, false, recharted.chart.dyadicExp);
      const placed = normalizeDyadicPoint(recharted.chart, recharted.localReQ - dx, recharted.localImQ - dy);
      return { ...input, centerReQ: placed.localReQ, centerImQ: placed.localImQ, log10Zoom: log, dyadicChart: placed.chart };
    }
    const [dx,dy]=this.offsetAt(target,d.y,log,!!relative);
    const re=(relative?rechart(a.re,relative.re,a.log,log,this.lift()):a.re)-dx;
    const im=(relative?rechart(a.im,relative.im,a.log,log,this.lift()):a.im)-dy;
    return {...input, centerReQ:re,centerImQ:im,log10Zoom:log};
  }

  private buildFrameInput(isInteractive: boolean, isAnimating = false): BrotFrameInput {
    return {
      cssWidth: this.cssW,
      cssHeight: this.cssH,
      dpr: this.dpr,
      family: this.family,
      palette: this.palette,
      landmarkId: (CURATED_LANDMARKS[this.family][this.landmarkIndex] ?? CURATED_LANDMARKS[this.family][0]).id,
      centerReQ: this.centerReQ,
      centerImQ: this.centerImQ,
      log10Zoom: this.log10Zoom,
      maxIter: this.maxIter,
      juliaRe: this.juliaRe,
      juliaIm: this.juliaIm,
      power: this.power,
      novaFlag: this.novaFlag,
      exposure: this.exposure,
      phaseShift: this.phaseShift,
      metroSeedBase: this.metroSeedBase,
      isInteractive,
      isAnimating,
      dyadicChart: this.dyadicChart,
    };
  }

  // =========================================================================
  // Direct Canvas Input on #brot-viewport Only (Zero Keyboard Listeners Here)
  // =========================================================================

  // A dive may be partway between two ticks at the instant a finger
  // lifts or a second finger lands. Store that pose as one reversible
  // camera change. The clock and the iteration budget stay untouched.
  private finishDive(releaseX?:number): void {
    if (!this.dive) return;
    if(!this.canAppend()){this.dive=null;return;}
    const pose=this.displayInput(true,false,releaseX);
    this.dive=null;
    const nextChart = pose.dyadicChart ?? this.dyadicChart;
    if (pose.log10Zoom===this.log10Zoom && pose.centerReQ===this.centerReQ &&
        pose.centerImQ===this.centerImQ && nextChart.depth===this.dyadicChart.depth) return;
    this.dyadicChart = nextChart;
    this.centerReQ=pose.centerReQ;
    this.centerImQ=pose.centerImQ;
    this.log10Zoom=pose.log10Zoom;
    this.commitStateOp(true);
    this.computer.noteInput();
    // Release is its own exact coordinate, even between display callbacks.
    this.emitSnapshot();
  }

  private pair() {
    const [a, b] = [...this.activePointers.values()];
    const rect = this.fullRect();
    return {
      x: ((a.x + b.x) * .5 - rect.left) / rect.width,
      y: ((a.y + b.y) * .5 - rect.top) / rect.height,
      distance: Math.hypot(a.x - b.x, a.y - b.y),
    };
  }

  private readonly onPointerDown = (e: PointerEvent): void => {
    if (e.button !== 0 || this.activePointers.size >= 2 || this.machineHeld || !this.computer.isCoreReady || !this.canAppend()) return;
    if (this.activePointers.has(e.pointerId)) return;
    if (this.activePointers.size === 1) this.finishDive(this.activePointers.values().next().value?.x);
    this.activePointers.set(e.pointerId, { x: e.clientX, y: e.clientY });
    this.pointerDown = true;
    this.pointerLastX = e.clientX;
    this.pointerLastY = e.clientY;
    this.pointerShift = e.shiftKey;
    try { this.brotCanvas.setPointerCapture(e.pointerId); } catch { /* synthetic event */ }
    if (this.activePointers.size === 2) {
      this.tap = null;
      this.lastClickMs = -Infinity;
      const p = this.pair();
      this.pinch = { ...this.pointAt(p.x, p.y), distance: Math.max(1, p.distance) };
    } else {
      this.tap = { x: e.clientX, y: e.clientY, t: performance.now(),
        hint: this.hitsDiveHint?.(e.clientX,e.clientY) ?? false };
    }
  };

  private readonly onPointerMove = (e: PointerEvent): void => {
    if (this.machineHeld || !this.pointerDown || !this.activePointers.has(e.pointerId)) return;
    this.activePointers.set(e.pointerId, { x: e.clientX, y: e.clientY });
    if (this.activePointers.size === 2 && this.pinch) {
      const p = this.pair();
      this.interactionActiveUntilMs = performance.now() + 120;
      this.placePoint(this.pinch, p.x, p.y, Math.max(1, p.distance) / this.pinch.distance);
      return;
    }
    if (this.dive) return;
    if (this.tap) {
      if (Math.hypot(e.clientX - this.tap.x, e.clientY - this.tap.y) < (e.pointerType === "touch" ? 6 : 3)) return;
      this.dive = null;
      this.tap = null;
      this.lastClickMs = -Infinity;
    }
    const rect = this.fullRect();
    const dnx = (e.clientX - this.pointerLastX) / Math.max(1, rect.width);
    const dny = (e.clientY - this.pointerLastY) / Math.max(1, rect.height);
    this.pointerLastX = e.clientX;
    this.pointerLastY = e.clientY;
    if (Math.abs(dnx) < 1e-5 && Math.abs(dny) < 1e-5) return;

    this.interactionActiveUntilMs = performance.now() + 160;
    if(!this.canAppend())return;
    if (this.pointerShift || e.shiftKey) {
      if (this.family === "julia") {
        this.juliaRe = Math.max(-1.6, Math.min(1.6, this.juliaRe + dnx * 1.4));
        this.juliaIm = Math.max(-1.6, Math.min(1.6, this.juliaIm - dny * 1.4));
      } else {
        this.exposure = Math.max(0.35, Math.min(2.6, this.exposure * Math.exp(-dny * 2.0 + dnx * 0.5)));
      }
      this.commitStateOp(true);
      this.emitSnapshot();
    } else {
      this.panBy(dnx, dny);
    }
  };

  private readonly onPointerUp = (e: PointerEvent): void => {
    if (!this.activePointers.delete(e.pointerId)) return;
    const now = performance.now();
    if (this.tap && e.type === "pointerup" && now - this.tap.t < 320 &&
        Math.hypot(e.clientX - this.tap.x, e.clientY - this.tap.y) < 5) {
      const twice = now - this.lastClickMs < 320 &&
        Math.hypot(e.clientX - this.lastClickX, e.clientY - this.lastClickY) < 32;
      this.lastClickMs = twice ? -Infinity : now;
      this.lastClickX = e.clientX;
      this.lastClickY = e.clientY;
      if (twice) {
        const box = this.fullRect();
        this.zoomAt((e.clientX - box.left) / box.width, (e.clientY - box.top) / box.height, 4);
      }
    }
    this.finishDive(e.type==="pointerup"?e.clientX:undefined);
    this.pinch = null;
    this.tap = null;
    const [remaining] = this.activePointers.values();
    this.pointerDown = !!remaining;
    if(!remaining)this.checkpointInput();
    this.pointerShift = false;
    if (remaining) {
      this.pointerLastX = remaining.x;
      this.pointerLastY = remaining.y;
    }
  };

  private readonly onWheel = (e: WheelEvent): void => {
    e.preventDefault();
    if (this.pinch) return;
    const rect = this.fullRect();
    const unit = e.deltaMode === 1 ? 16 : e.deltaMode === 2 ? rect.height : 1;
    const dy = Math.max(-300, Math.min(300, e.deltaY * unit));
    this.interactionActiveUntilMs = performance.now() + 120;
    this.zoomAt((e.clientX - rect.left) / rect.width, (e.clientY - rect.top) / rect.height,
      Math.exp(-dy * (e.ctrlKey ? .009 : .0022)));
  };

  private readonly onContextMenu = (e: MouseEvent): void => {
    e.preventDefault();
  };

  private bindViewportEvents(): void {
    this.brotCanvas.addEventListener("lostpointercapture", this.onPointerUp);
    this.brotCanvas.addEventListener("pointerdown", this.onPointerDown);
    window.addEventListener("pointermove", this.onPointerMove, { passive: true });
    window.addEventListener("pointerup", this.onPointerUp, { passive: true });
    window.addEventListener("pointercancel", this.onPointerUp, { passive: true });
    this.brotCanvas.addEventListener("wheel", this.onWheel, { passive: false });
    this.brotCanvas.addEventListener("contextmenu", this.onContextMenu);
  }

  private unbindViewportEvents(): void {
    this.brotCanvas.removeEventListener("lostpointercapture", this.onPointerUp);
    this.brotCanvas.removeEventListener("pointerdown", this.onPointerDown);
    window.removeEventListener("pointermove", this.onPointerMove);
    window.removeEventListener("pointerup", this.onPointerUp);
    window.removeEventListener("pointercancel", this.onPointerUp);
    this.brotCanvas.removeEventListener("wheel", this.onWheel);
    this.brotCanvas.removeEventListener("contextmenu", this.onContextMenu);
  }

  // =========================================================================
  // Fixed 60 Hz Always-On 12-Vessel Compute Core + Progressive Fractal Frame Loop
  // =========================================================================

  private readonly frameLoop = (nowMs: number,view?:BrotDisplayView): void => {
    if (!this.running || this.disposed) return;
    const began=performance.now();
    if(view){
      if(view.serial===this.lastOpportunity)return;
      this.lastOpportunity=view.serial;
    }
    this.requestDisplay();
    if(view){
      if(view.width!==this.backingW || view.height!==this.backingH || view.dpr!==this.dpr)
        this.sizeFor(view);
      else this.place(view);
    }else if(this.dpr!==(window.devicePixelRatio||1))this.resize();

    // A timer can arrive later than its native deadline. Drain only
    // already-due work before sampling an active flight.
    if (this.dive || (this.family==="julia" && !this.paused)) this.advanceDue();
    // The visible rectangle is a window on this native lattice. Never
    // rescale it to the full drawable or move the ray under the finger.
    const visible=!view || (view.visibleWidth>0 && view.visibleHeight>0);
    this.computer.present(this.dpr);
    if(!visible)return;
    // A parked reference can live on screen for hours. Start the
    // measurement clock on motion and count fresh submissions only.
    const moving=!!this.dive || this.pointerDown || (!this.paused &&
      (this.family==="julia" || (this.timeDirection<0 && this.ringLen>0)));
    if (!moving || !this.samplingMotion) {
      this.samplingMotion=moving;
      this.lastFrameMs=nowMs;
      this.lastRendered=this.pool.framesRendered;
      this.measuredFps=0;
      this.measuredWorkMs=this.workSum=this.workFrames=0;
    } else if (nowMs - this.lastFrameMs >= 500) {
      const frames = this.pool.framesRendered;
      this.measuredFps = 1000 * (frames - this.lastRendered) / (nowMs - this.lastFrameMs);
      this.measuredWorkMs = this.workFrames ? this.workSum / this.workFrames : 0;
      this.workSum = this.workFrames = 0;
      this.lastFrameMs = nowMs;
      this.lastRendered = frames;
    }
    if (this.apertureHeld) return;

    // Keep fractal worker pool live simultaneously beside the 12-vessel WebGPU computer
    {
      const isInteractive =
        this.pointerDown ||
        nowMs < this.interactionActiveUntilMs ||
        (!this.paused && this.timeDirection < 0 && this.ringLen > 0);
      const isAnimating =
        !isInteractive && !this.paused && this.timeDirection > 0 && this.family === "julia";
      this.pool.renderOrBlit(
        this.brotCtx,
        this.backingW,
        this.backingH,
        this.displayInput(isInteractive, isAnimating),view,
      );
      if (this.runtimeBus) {
        const rendered = this.pool.framesRendered;
        if (rendered !== this.lastFedFrame) {
          this.lastFedFrame = rendered;
          const cx = this.backingW >> 1;
          const cy = this.backingH >> 1;
          const rx = Math.max(16, this.backingW >> 4);
          const ry = Math.max(16, this.backingH >> 4);
          this.runtimeBus.liquidlight.invalidateDeviceRect(
            Math.max(0, cx - rx),
            Math.max(0, cy - ry),
            Math.min(this.backingW, cx + rx),
            Math.min(this.backingH, cy + ry),
          );
          this.runtimeBus.liquidlight.stepFrame(1);
          this.opticalSettled = false;
        } else if (!moving && this.pool.isSettled && !this.opticalSettled) {
          this.runtimeBus.liquidlight.stepFrame(0);
          this.opticalSettled = true;
        }
      }
    }
    if (moving) {
      this.workSum+=performance.now()-began;
      this.workFrames++;
    }

    this.emitSnapshot();
  };
}
