// src/engine/fluidKernel.ts
// Full-contact water physics, 5 analytic glass container forms (including vanish-to-spill),
// exact pairwise-odd reversible integer Möbius lattice, N3a calm-matter classification,
// and bit-exact involutory N2 bitwise XOR rewind ring.

export type ContainerForm = "tumbler" | "goblet" | "bowl" | "flask" | "open";
export type ContainerIndex = 0 | 1 | 2 | 3 | 4;

export interface ContainerProfile {
  readonly form: ContainerForm;
  readonly index: ContainerIndex;
  readonly kindCode: number;
  readonly visible: boolean;
  readonly rBase: number;
  readonly rRim: number;
  readonly height: number;
  readonly base: number;
  readonly wall: number;
}

export const CONTAINER_ORDER: readonly [
  ContainerForm,
  ContainerForm,
  ContainerForm,
  ContainerForm,
  ContainerForm,
] = ["tumbler", "goblet", "bowl", "flask", "open"] as const;

export const CONTAINER_PROFILES: Readonly<Record<ContainerForm, ContainerProfile>> = {
  tumbler: { form: "tumbler", index: 0, kindCode: 1, visible: true, rBase: 0.34, rRim: 0.40, height: 1.02, base: 0.08, wall: 0.028 },
  goblet:  { form: "goblet",  index: 1, kindCode: 2, visible: true, rBase: 0.22, rRim: 0.45, height: 1.08, base: 0.16, wall: 0.022 },
  bowl:    { form: "bowl",    index: 2, kindCode: 3, visible: true, rBase: 0.38, rRim: 0.62, height: 0.56, base: 0.06, wall: 0.026 },
  flask:   { form: "flask",   index: 3, kindCode: 4, visible: true, rBase: 0.46, rRim: 0.21, height: 1.08, base: 0.07, wall: 0.025 },
  open:    { form: "open",    index: 4, kindCode: 0, visible: false, rBase: 0.34, rRim: 0.40, height: 1.02, base: 0.08, wall: 0.028 },
};

export const WATER_PARCEL_COUNT = 8192;
const ROD_LANES = 2048;

// Exact volume up to a given height above the inner base.
function volume(p: ContainerProfile, dy: number) {
  const k = (p.rRim - p.rBase) / p.height;
  const a = p.rBase - p.wall + k * p.base, b = a + k * dy;
  return Math.PI / 3 * dy * (a*a + a*b + b*b);
}
function fillDepth(p: ContainerProfile) {
  return (p.height-p.base) * (p.form === "bowl" ? .72 : p.form === "flask" ? .64 : .78);
}
export const LATTICE_N = 32;
export const LATTICE_CELLS = LATTICE_N * LATTICE_N;
const BODY_WORDS = 8 + 384 * (19 + 9 + 1) + 6;
const POSE_WORDS = 36;
// Only an intervention has a record. Values are offsets into the vessel,
// so a memory extension cannot leave a detached view in the visit.
type Input = { profile?:ContainerProfile; touch?: number; boundaryTier?: number; contacts?: number; delta?: number; recipe?: number };

const M_LATTICE = 1474560000;

const WATER_MAT = {
  viscosity: 0.018,
  cohesion: 0.055,
  gravity: 1.0,
  stiffness: 0.65,
  thermal: 0.008,
  ior: 1.333,
  metallic: 0.0,
  emissive: 0.04,
  absorption: [0.17, 0.049, 0.024] as const,
  palette: [
    [0.74, 0.92, 1.0] as [number, number, number],
    [0.92, 0.98, 1.0] as [number, number, number],
    [0.36, 0.68, 0.94] as [number, number, number],
  ] as [[number, number, number], [number, number, number], [number, number, number]],
};

// Six float32 channels plus two byte channels. The last words preserve the
// exact double-precision rigid pose and controller state, including targets.
// Six float coordinates, one double heat integral and two byte flags.
const PARCEL_WORDS = 6 + 2 + .5;
const HISTORY_WORDS = WATER_PARCEL_COUNT * PARCEL_WORDS + ROD_LANES * 3 + BODY_WORDS + POSE_WORDS;
const DT = 1 / 60;

export class FluidKernel {
  readonly count = WATER_PARCEL_COUNT;
  get rewindCapacity() { return this.extent; }
  private body!: Float32Array;
  get fragmentCount() { return this.body?.[7]??0; }
  get shardCount() { return this.fragmentCount ? this.body[8+384*28+5] || this.body[7] : 0; }
  get impactSpeed() { return this.body?.[5]??0; }
  private releaseSpeed = [0,0,0,0];
  private lastMove = -1;
  private drop: number[] | null = null;
  private discontinuity = false;
  private previsit = 0;
  // First retained transition can start on either side of arrival.
  // Before it, only the analytic incoming wave owns the clock.
  private firstEdge = 0;
  private tier = 1;
  get scaleIndex() { return this.tier as 0|1|2|3; }
  materialWords?:Uint32Array;
  // Until admission only unbound controls exist. A view never owns a
  // second simulation, even when it belongs to a historical observation.
  viscousHeat!: Float64Array;
  get viscousHeatJ():number { return this.wasmSim?.ss_water_heat()??0; }
  px!: Float32Array;
  py!: Float32Array;
  pz!: Float32Array;
  vx!: Float32Array;
  vy!: Float32Array;
  vz!: Float32Array;
  n3a!: Uint8Array;
  private wasmSim: Record<string, any> | null = null;
  latField!: Int32Array;
  latMom!: Int32Array;

  // Marks which parcels remain inside the vessel cavity (prevents fast-tilt wall tunneling)
  private wasInside!: Uint8Array;

  private previous!: Uint32Array;
  private current!: Uint32Array;
  // Read the resident path by offset. No Map, copies of particle state or
  // second visit in JS. A growth of linear memory changes views, not offsets.
  get inputs(){
    const m=this.wasmSim;
    return {size:m?.ss_path_count()??0,has:(slot:number)=>!!m?.ss_path_at(slot)};
  }
  private shapeAt(ptr:number):ContainerProfile {
    if(!ptr)return this.arrivalProfile;
    const a=new Float64Array(this.wasmSim!.memory.buffer,ptr,9);
    return {rBase:a[0],rRim:a[1],height:a[2],base:a[3],wall:a[4],form:CONTAINER_ORDER[a[5]],
      index:a[6] as ContainerIndex,kindCode:a[7],visible:!!a[8]};
  }
  private edge(slot:number):Input|undefined {
    const m=this.wasmSim!,ptr=m.ss_path_at(slot);
    if(!ptr)return;
    const a=new Uint32Array(m.memory.buffer,ptr,6);
    return {delta:a[0],recipe:a[1],contacts:a[2],boundaryTier:a[3]===0xffffffff?undefined:a[3],
      profile:a[4]?this.shapeAt(a[4]):undefined,touch:a[5]};
  }
  private remember(first:number,count:number){
    const id=this.wasmSim!.ss_future_save(first,count)>>>0;
    this.refresh();
    return id;
  }
  private canFork(){
    return !!this.wasmSim && !this.rebuilding && !this.direct && !this.discontinuity &&
      !this.drop && !this.touchActive && this.drivenLane<0 && !this.pendingMarks.length;
  }
  pinFuture():number {
    return this.canFork()?this.remember(this.simStep-this.ringHead,this.ringHead):0;
  }
  savedFuture(index=0):number {
    return Number.isInteger(index)&&index>=0&&index<0xffffffff ? this.wasmSim?.ss_future_recent(index)>>>0 : 0;
  }
  openFuture(id:number):boolean {
    if(!Number.isInteger(id)||id<=0||id>0xffffffff||!this.canFork())return false;
    const m=this.wasmSim!,ptr=m.ss_future_read(id);
    if(!ptr)return false;
    const [first,count]=new Float64Array(m.memory.buffer,ptr,2);
    const from=this.ringHead;
    this.remember(this.firstEdge,this.extent);
    const common=m.ss_future_common(id,this.firstEdge,from);
    const hot=first===this.firstEdge && this.simStep===first+from && !!m.ss_future_hot(id);
    this.reserveMarks(this.peakMarks);
    if(!hot)this.traverse(-1,from-common);
    if(!m.ss_future_take(id,this.ringHead,common,Number(hot)))throw Error("missing vessel path");
    this.branchRevision++;
    if(hot){
      // Undo only divergent material changes, never the shared span of
      // physical time. Equal signed dates also share the reversible lattice.
      this.loadState();
      this.geometry=this.geometryAt(count);
      Object.assign(this.profile,this.geometry);
      this.restoreDrive(count-1,1,true);
      m.ss_v12_water_phase(BigInt(this.rodStep));
      if(count!==from)this.crossLattice(count<from?-1:1,Math.abs(count-from));
      this.simStep=first+count;this.simTime=this.simStep*DT;
      this.extent=this.ringLen=this.ringHead=count;
      this.ringRedo=0;
    }else{
      if(!common){
        this.previsit=this.simStep;
        this.geometry=this.arrivalProfile;
        Object.assign(this.profile,this.geometry);
        const delta=first-this.simStep;
        if(delta)this.beforeArrival(delta<0?-1:1,Math.abs(delta));
        m.ss_visit_begin();
      }
      this.firstEdge=first;
      this.extent=count;this.ringRedo=count-common;
      this.traverse(1,this.ringRedo);
    }
    return true;
  }
  private extent = 0;
  private branchRevision=0;
  // The same date can now name another physical trajectory. An in-flight
  // pressure observation can precede the commit which replaces the suffix.
  get observationBranch(){
    return this.branchRevision+Number(this.ringHead<this.extent&&!this.ringRedo);
  }
  private geometry: ContainerProfile = {...CONTAINER_PROFILES.tumbler};
  private arrivalProfile = this.geometry;
  private rebuilding = false;
  private peakMarks = 0;
  private bindings: (()=>void)[] = [];
  private patch?: Uint32Array;
  supported?: Uint8Array;
  private priorBody!: Float32Array;
  private cornersStill = false;
  private decoder?: FluidKernel;
  private pose!: Float64Array;
  get historyBytes(): number {
    return (this.previous?.byteLength??0)+(this.patch?.byteLength??0)+(this.wasmSim?.ss_visit_bytes()??0);
  }
  get nativeBytes(): number { return this.wasmSim?.memory.buffer.byteLength ?? 0; }
  interactions = 0;
  private rodEdits!: Uint32Array;
  private drivenLane = -1;
  private displacement = 0;
  rodStep = 0;

  // Addresses are continuous across the 2,048 independent channels.
  readRod(id: bigint, halfStep = BigInt(this.rodStep)*2n) {
    const m=this.wasmSim;
    if (!m || id<0n || id>=m.ss_rod_sites()*2048n*BigInt(m.ss_rod_sheets())) return null;
    const n=m.ss_rod_sites() as bigint;
    const channel=id/n, lane=Number(channel%2048n), sheet=Number(channel/2048n), site=id%n;
    const k=(halfStep%n+n)%n;
    const packet=m.ss_rod_origin(n,k,site) as bigint;
    const left=(site&1n)===(halfStep&1n)?site:(site+n-1n)%n;
    return {id, lane, sheet, site, halfStep, packet: channel*n+packet,
      center:m.ss_sheet_position(sheet,lane,n,k,site) as bigint,
      speed:(packet&1n)?-1024:1024,
      partner:channel*n+(site===left?(left+1n)%n:left),
      impactNumerator:m.ss_sheet_hit(sheet,lane,n,k,left) as number, denominator:2048};
  }
  // Partition one lane among its four parent parcels. This is a
  // bijection even when one parcel spans many transverse sheets.
  // The caller may inspect any instant in both upcoming half layers.
  // Keep the parcel frame fixed during the query. Only the contact
  // coordinate advances. This reads the active overlay without a step.
  materialContact(id: bigint, substep=0) {
    if(!Number.isInteger(substep)||substep<0||substep>4096)return null;
    const m=this.wasmSim;
    if(!m || typeof id!=="bigint" || id<0n)return null;
    const n=m.ss_rod_sites() as bigint, block=n*BigInt(m.ss_rod_sheets())/4n;
    const cell=id/block;
    if(cell>=8192n)return null;
    const lane=cell%2048n, offset=cell/2048n*block+id%block;
    const layer=BigInt(this.rodStep)*2n+BigInt(substep>>11);
    const r=this.readRod((offset/n*2048n+lane)*n+offset%n,layer);
    if(!r)return null;
    // Channel order and co-moving parcel order are different bijections.
    const other=BigInt(r.sheet)*n+r.partner%n;
    const partnerMaterial=(other/block*2048n+lane)*block+other%block;
    const t=substep&2047;
    const offset2=m.ss_sheet_offset2(r.sheet,r.lane,layer,r.site,t) as number;
    return {...r,partnerMaterial,substep:t,offset2,
      center2:r.site*2560n+BigInt(offset2),
      speedAt:t<r.impactNumerator?r.speed:-r.speed};
  }

  // Translate a material address by half of its own parcel. Preserve
  // every lower bit of the relative address. A round trip is exact even
  // at 10^24, without converting either the address or period to Number.
  contactFace(id:bigint,upper:boolean){
    const m=this.wasmSim;
    if(!m || id<0n)return null;
    const half=m.ss_rod_sites()*BigInt(m.ss_rod_sheets())/8n;
    if(id>=half*16384n)return null;
    return id+((upper?1n:0n)-(id/half)%2n)*half;
  }

  // Scrub the transverse position of the same contact. Measure from
  // the original press so returning the finger recovers every low bit,
  // including after dragging past a face. Never move a longitudinal site.
  contactHeight(id:bigint,travel:number){
    const m=this.wasmSim;
    if(!m || !Number.isFinite(travel) || id<0n)return null;
    const n=m.ss_rod_sites() as bigint,s=m.ss_rod_sheets();
    if(id>=n*BigInt(s)*2048n)return null;
    if(s===1)return id;
    const width=s/8, row=Number(id/n%BigInt(width));
    const target=Math.max(0,Math.min(width-1,row+Math.round(travel*width)));
    return id+BigInt(target-row)*n;
  }

  // An even packet travels two sites per physical step. Pick it by
  // counting back from the last D12 seam in this parcel's part of the
  // sheet. The next tick uses the ordinary collision law. No timer
  // and no delayed impulse are needed.
  contactCrossing(source: bigint, steps: number) {
    if(!Number.isSafeInteger(steps) || steps<1)return null;
    const r=this.materialContact(source);
    if(!r)return null;
    const m=this.wasmSim!, n=m.ss_rod_sites() as bigint;
    const block=n*BigInt(m.ss_rod_sheets())/4n;
    const back=2n*BigInt(steps-1);
    for(let c=11n;c>0n;c--){
      const site=2n*((n/2n)*c/12n)-back;
      if(site<0n)break;
      const id=source-r.site+site;
      if(id<0n || id/block!==source/block || (id+back)/block!==source/block)continue;
      return {id,sector:Number(c)+1,steps};
    }
    return null;
  }

  // Keep a pair of siblings on the same set of transverse sheets.
  // A parcel owns one quarter of the sheets at the two largest tiers.
  // Smaller tiers and explicit one-row edits retain their original path.
  private contactShape(folds:number){
    const sheets=this.wasmSim!.ss_rod_sheets();
    if(folds<=44 || sheets<4)return {power:folds,across:0};
    const room=Math.floor(Math.log2(sheets/4));
    const across=Math.min(room,folds-44+(folds&1));
    return {power:folds-across,across};
  }
  // A pair of successive levels uses the identical material head. The
  // shorter tree ends exactly where the longer enters its second child.
  // An even packet travels two sites per step. Locate the join 32 steps
  // upstream of a sector seam, so the common half passes first. Nothing
  // in the evolution knows a gesture occurred or schedules a response.
  contactTree(source:bigint,requested:number){
    const edge=this.contactCrossing(source,1);
    if(!edge || !Number.isSafeInteger(requested) || requested<1)return null;
    const m=this.wasmSim!,r=this.materialContact(edge.id);
    if(!r)return null;
    const n=m.ss_rod_sites() as bigint,block=n*BigInt(m.ss_rod_sheets())/4n;
    const room=(r.packet%n)/2n+1n;
    const total=m.ss_rod_sheets();
    const folds=Math.min(requested,total>=4?44+Math.floor(Math.log2(total/4)):room.toString(2).length-1);
    if(!folds)return null;
    const {power,across}=this.contactShape(folds);
    const width=2**across;
    const stop=total>=4 ? (1+Math.floor(r.sheet/(total/4)))*(total/4) : 1;
    // At the upper face, shift the base back just far enough to keep
    // the picked sheet in this parcel's half-open interval.
    const first=Math.min(r.sheet,stop-width);
    const base=edge.id+BigInt(first-r.sheet)*n;
    const join=1n<<BigInt((power-1)|1);
    const ahead=join>32n ? 2n*(join-32n) : 0n;
    if(ahead){
      const span=2n*((1n<<BigInt(power))-1n);
      for(let c=BigInt(edge.sector-1);c>0n;c--){
        const seam=2n*((n/2n)*c/12n),site=seam+ahead;
        if(site>=n)continue;
        const id=base-r.site+site;
        if(id<0n || id/block!==source/block || (id-ahead)/block!==source/block)continue;
        const packet=(r.packet%n+site-r.site+n)%n;
        if(packet>=span)return {id,sector:Number(c)+1,steps:1,folds,width,power};
      }
    }
    // A small packet run or a sheet edge may already meet the aperture.
    if((1n<<BigInt(power))>room)return null;
    return {...edge,id:base,folds,width,power};
  }

  // One material event changes one packet, independently of the lane's
  // steering actuator. Only the changed keys cross the history boundary.
  private readonly pendingMarks: number[] = [];
  get contactBytes(): number { return (this.wasmSim?.ss_mark_count() ?? 0)*16; }
  private marks(): Uint32Array {
    const m=this.wasmSim!;
    return new Uint32Array(m.memory.buffer,m.ss_mark_ptr(),m.ss_mark_count()*4);
  }
  private reserveMarks(count:number): void {
    const m=this.wasmSim!, old=m.memory.buffer;
    const bytes=m.ss_mark_ptr()+count*16-old.byteLength;
    if(bytes<=0)return;
    m.memory.grow(Math.ceil(bytes/65536));
    this.refresh();
  }
  private refresh():void {
    if(this.current.buffer!==this.wasmSim!.memory.buffer)for(const bind of this.bindings)bind();
  }
  private record(ptr=0):Uint32Array|undefined {
    const m=this.wasmSim!;
    return ptr?new Uint32Array(m.memory.buffer,ptr,m.ss_visit_size(ptr)/4):undefined;
  }
  private flipMark(lane:number,sheet:number,packet:bigint,bits:number):void {
    const m=this.wasmSim!;
    this.reserveMarks(m.ss_mark_count()+1);
    if(!m.ss_mark_flip(lane,sheet,packet,bits))throw Error("invalid packet overlay");
  }
  private clearMarks(): void {
    if(!this.wasmSim || !this.contactBytes)return;
    for(const word of this.marks())this.pendingMarks.push(word);
    this.wasmSim.ss_mark_load(0);
  }
  // A compact reversible edit to a run of travelling packet origins.
  // Head is a current material address. A run never changes its identities
  // on a scale change. Reject overlaps rather than losing the prior run.
  setStrip(id: bigint, order: number, displacement: number, depth=1): boolean {
    if(!this.wasmSim || !Number.isInteger(depth)||depth<1||depth>order || order>61)return false;
    // The ordinary alternating-strip API addresses a single row. A fully
    // nested touch additionally owns its transverse exponent.
    const {power,across}=order===depth ? this.contactShape(order) : {power:order,across:0};
    if(!Number.isInteger(order)||order<1||power>47||
       !Number.isInteger(displacement)||Math.abs(displacement)>63)return false;
    const r=this.materialContact(id);
    if(!r)return false;
    const m=this.wasmSim!, packet=r.packet % m.ss_rod_sites();
    const rows=m.ss_rod_sheets();
    if(across && r.sheet+2**across>(1+Math.floor(r.sheet/(rows/4)))*(rows/4))return false;
    const tag=across ? 46+across : depth-1;
    const sheet=(r.sheet+(power<<20)+(tag<<26))>>>0;
    const bits=(m.ss_mark_raw(r.lane,sheet,packet)^displacement)&255;
    if(!bits)return true;
    this.reserveMarks(m.ss_mark_count()+1);
    if(!m.ss_mark_flip(r.lane,sheet,packet,bits))return false;
    this.pendingMarks.push((Number(packet)<<8)|bits,Number(packet>>24n),sheet,r.lane);
    this.ringRedo=0;
    this.wake(.4);
    this.recordBoundary();
    return true;
  }
  setContact(id: bigint, displacement: number): boolean {
    if(!this.moveContact(id,displacement))return false;
    this.ringRedo=0;
    this.wake(.4);
    this.recordBoundary();
    return true;
  }
  // Identify an edge, not just its date. Replacing a branch at the
  // same step invalidates the old touch without retaining a stale frame.
  markTouch(x:number,y:number,source:bigint,steps:number,shift:number,folds=0):number {
    const token=this.wasmSim!.ss_path_touch(this.ringHead-1,x,y,steps,Number(source&0xffffffffn),
      Number(source>>32n&0xffffffffn),Number(source>>64n),shift,folds);
    this.refresh();
    return token;
  }
  lastMark(){
    const m=this.wasmSim!,ptr=m.ss_path_finger(this.ringHead);
    if(!ptr)return null;
    const a=new DataView(m.memory.buffer);
    const token=a.getUint32(ptr+20,true);
    const source=a.getBigUint64(token+24,true) | BigInt(a.getUint32(token+32,true))<<64n;
    return {token,source,step:this.firstEdge+a.getFloat64(ptr+24,true),
      x:a.getFloat64(token,true),y:a.getFloat64(token+8,true),
      steps:a.getFloat64(token+16,true),shift:a.getInt32(token+36,true),folds:a.getUint32(token+40,true)};
  }
  hasTouch(step:number,token:number):boolean {
    const index=step-this.firstEdge;
    return !!token && index<this.ringHead+this.ringRedo && this.edge(index)?.touch===token;
  }
  private moveContact(id: bigint,displacement:number):boolean {
    if(!Number.isInteger(displacement) || Math.abs(displacement)>63)return false;
    const r=this.materialContact(id);
    if(!r)return false;
    const m=this.wasmSim!;
    const packet=r.packet % m.ss_rod_sites();
    const inherited=m.ss_mark_parent(r.lane,r.sheet,packet);
    const target=displacement===inherited?0:(displacement||128);
    const bits=(m.ss_mark_raw(r.lane,r.sheet,packet)^target)&255;
    if(!bits)return true;
    this.flipMark(r.lane,r.sheet,packet,bits);
    this.pendingMarks.push((Number(packet)<<8)|bits,Number(packet>>24n),r.sheet,r.lane);
    return true;
  }

  x = 0;
  z = 0;
  private targetX = 0;
  private targetZ = 0;
  private direct = false;
  private ringHead = 0;
  private ringLen = 0;
  private ringRedo = 0;

  // Vessel & physical state
  containerForm: ContainerForm = "tumbler";
  angle = 0;
  angleTarget = 0;
  angVel = 0;
  private pivoting = false;
  liftY = 0;
  liftTarget = 0;
  pourActive = false;
  simStep = 0;
  simTime = 0;
  latEpoch = 0;
  private activityEnergy = 0.004;
  private touchActive = false;
  private volumeScaleVal = 1.0;
  private filledForm: Exclude<ContainerForm,"open"> = "tumbler";
  get parcelSpacing(): number {
    const p = this.profile;
    return Math.cbrt(volume(p,fillDepth(p)) / this.count);
  }
  private readonly scaledProfileCache: {
    form: ContainerForm;
    scale: number;
    prof: ContainerProfile;
  } = {
    form: "tumbler",
    scale: 1.0,
    prof: { ...CONTAINER_PROFILES.tumbler },
  };

  readonly material = WATER_MAT;

  // Bind the executing 12-vessel machine's memory. Never create a second solver.
  bindMachine(ex: Record<string, any>, _module?: WebAssembly.Module, entropy?:Uint32Array): void {
      if(ex.ss_wsim_count()!==WATER_PARCEL_COUNT)throw Error("liquid ABI");
      if(ex.ss_glass_words()!==BODY_WORDS)throw Error("glass ABI");
      ex.ss_rod_scale(this.tier);
      const mem = ex.memory.buffer as ArrayBuffer;
      if (ex.ss_n2_words() !== HISTORY_WORDS) throw Error("water overlay layout");
      this.previous = new Uint32Array(mem,ex.ss_n2_base(),HISTORY_WORDS);
      this.current = new Uint32Array(mem,ex.ss_n2_state(),HISTORY_WORDS);
      const tiles = Math.ceil(HISTORY_WORDS/64);
      this.patch = new Uint32Array(mem,ex.ss_n2_patch(),Math.ceil(tiles/128)*4+64*tiles);
      this.priorBody = new Float32Array(mem,this.previous.byteOffset +
        (HISTORY_WORDS-POSE_WORDS-BODY_WORDS)*4,BODY_WORDS);
      this.pose = new Float64Array(mem,this.current.byteOffset+(HISTORY_WORDS-POSE_WORDS)*4,POSE_WORDS/2);
      this.px = new Float32Array(mem, ex.ss_wsim_px_ptr(), this.count);
      this.py = new Float32Array(mem, ex.ss_wsim_py_ptr(), this.count);
      this.pz = new Float32Array(mem, ex.ss_wsim_pz_ptr(), this.count);
      this.vx = new Float32Array(mem, ex.ss_wsim_vx_ptr(), this.count);
      this.vy = new Float32Array(mem, ex.ss_wsim_vy_ptr(), this.count);
      this.vz = new Float32Array(mem, ex.ss_wsim_vz_ptr(), this.count);
      this.viscousHeat = new Float64Array(mem,ex.ss_wsim_heat_ptr(),this.count);
      this.n3a = new Uint8Array(mem, ex.ss_wsim_n3a_ptr(), this.count);
      this.wasInside = new Uint8Array(mem, ex.ss_wsim_inside_ptr(), this.count);
      this.latField=new Int32Array(mem,ex.ss_lattice_field(),LATTICE_CELLS);
      this.latMom=new Int32Array(mem,ex.ss_lattice_momentum(),LATTICE_CELLS);
      this.wasmSim = ex;
      this.supported = new Uint8Array(mem,ex.ss_wsim_support_ptr(),this.count);
      if(this.rebuilding)this.materialWords=entropy;
      else if(entropy){
        if(entropy.length!==this.count)throw Error("material word count");
        if(entropy.buffer===mem&&entropy.byteOffset===17*65536){
          if(ex.ss_site_material(entropy.byteOffset)!==this.count)throw Error("site material address");
        }else{
          new Uint32Array(mem,ex.ss_material_inlet(),this.count).set(entropy);
          if(ex.ss_material_install()!==this.count)throw Error("pbit material round trip");
        }
        this.materialWords=new Uint32Array(mem,ex.ss_material_words(),this.count);
      }
      this.body = new Float32Array(mem,ex.ss_glass_ptr(),BODY_WORDS);
      this.rodEdits = new Uint32Array(mem,ex.ss_rod_edits_ptr(),ROD_LANES*3);
      this.bindings=[];
      for(const [key,v] of Object.entries(this)){
        if(!ArrayBuffer.isView(v)||v.buffer!==mem)continue;
        const view=v as Uint32Array, ctor=view.constructor as typeof Uint32Array;
        const start=view.byteOffset,n=view.length;
        this.bindings.push(()=>Reflect.set(this,key,new ctor(ex.memory.buffer,start,n)));
      }
      if(!this.rebuilding){
        this.fill();
        if(this.pivoting){
          const target=this.pivotStep(0);
          this.targetX=this.x+target[1];
          this.liftTarget=target[2];
        }
        this.resetXorRingAtCurrentState();
      }
  }

  grab(x: number, y: number, aspect: number, yaw: number, pitch: number, zoom: number): boolean {
    const p = this.profile;
    if (!this.wasmSim || !p.visible) return false;
    this.lastMove=performance.now();this.releaseSpeed.fill(0);
    return !!this.wasmSim.ss_grab(x, y, aspect, yaw, pitch, zoom, p.rBase, p.rRim,
      p.height, p.base, p.wall, this.angle, this.x, this.liftY, this.z);
  }

  drag(x: number, y: number, turn: number): void {
    const ex = this.wasmSim;
    if (!ex) return;
    const t = new Float32Array(ex.memory.buffer, ex.ss_drag(x, y, turn), 4);
    this.drivenLane = Math.min(ROD_LANES-1,Math.max(0,Math.floor(y*ROD_LANES)));
    this.displacement = Math.round(63*Math.sin(t[0]));
    const now=performance.now(), dt=Math.max(.008,(now-this.lastMove)*.001);
    const old=[this.targetX,this.liftTarget,this.targetZ,this.angleTarget];
    const v=[t[1],t[2],t[3],t[0]];
    for(let i=0;i<4;i++){
      const limit=i===3?9:i===1?6:3.7;
      const speed=Math.max(-limit,Math.min(limit,(v[i]-old[i])/dt));
      this.releaseSpeed[i]=.38*this.releaseSpeed[i]+.62*speed;
    }
    this.lastMove=now;
    this.body.fill(0,0,8);this.drop=null;
    this.angleTarget = t[0];
    this.targetX = t[1];
    this.liftTarget = t[2];
    this.targetZ = t[3];
    this.pivoting = false;
    this.direct = true;
    this.ringRedo = 0;
    this.pourActive = Math.abs(t[0]) > .25;
    this.wake();
  }

  release(): void {
    this.setTouchActive(false);
    const attenuation=Math.exp(-Math.max(0,performance.now()-this.lastMove-18)*.029);
    this.drop=this.releaseSpeed.map(v=>v*attenuation);
    this.ringRedo=0;
    this.pourActive = false;
  }

  /** Literal byte sum of the live interior working Softspace slabs (0 B delta across 1e15..1e24). */
  get workingSlabBytes(): number {
    if(!this.wasmSim)return 0;
    return (
      this.px.byteLength +
      this.py.byteLength +
      this.pz.byteLength +
      this.vx.byteLength +
      this.vy.byteLength +
      this.vz.byteLength +
      this.viscousHeat.byteLength + (this.materialWords?.byteLength ?? 0) +
      this.n3a.byteLength +
      this.wasInside.byteLength +
      this.rodEdits.byteLength + this.body.byteLength +
      this.latField.byteLength +
      this.latMom.byteLength
    );
  }

  get volumeScale(): number {
    return this.volumeScaleVal;
  }

  get profile(): ContainerProfile {
    const base = CONTAINER_PROFILES[this.filledForm];
    const sc = this.volumeScaleVal;
    if (this.scaledProfileCache.prof.visible!==this.shellVisible || this.scaledProfileCache.form !== this.filledForm || this.scaledProfileCache.prof.index !== CONTAINER_PROFILES[this.containerForm].index || this.scaledProfileCache.scale !== sc) {
      const hScale = 1.0 + (sc - 1.0) * 0.52;
      this.scaledProfileCache.form = this.filledForm;
      this.scaledProfileCache.scale = sc;
      this.scaledProfileCache.prof = {
        form: base.form,
        index: CONTAINER_PROFILES[this.containerForm].index,
        kindCode: CONTAINER_PROFILES[this.containerForm].kindCode,
        visible: this.shellVisible,
        rBase: base.rBase * sc,
        rRim: base.rRim * sc,
        height: base.height * hScale,
        base: base.base * (1.0 + (sc - 1.0) * 0.30),
        wall: base.wall * (1.0 + (sc - 1.0) * 0.22),
      };
    }
    return this.scaledProfileCache.prof;
  }

  /** Smoothly expand or contract physical vessel volume in place with zero heap allocation. */
  setVolumeScale(scale: number,tier: 0|1|2|3=this.scaleIndex): number {
    const priorTier=this.tier;
    this.tier=tier;
    this.wasmSim?.ss_rod_scale(tier);
    const next = Math.max(1.0, Math.min(2.0, Number.isFinite(scale) ? scale : 1.0));
    const prev = this.volumeScaleVal;
    if (Math.abs(next - prev) < 1e-4) {
      // Equal volume can still change the number of sites. That edit
      // must have an inverse even if every parcel stays in place.
      if(tier!==priorTier)this.recordBoundary(priorTier);
      return prev;
    }
    const rRatio = next / prev;
    const hPrev = 1.0 + (prev - 1.0) * 0.52;
    const hNext = 1.0 + (next - 1.0) * 0.52;
    const yRatio = hNext / hPrev;
    this.volumeScaleVal = next;

    this.wasmSim?.ss_water_resize(rRatio,yRatio);
    this.wake(0.95);
    this.recordBoundary(priorTier);
    return this.volumeScaleVal;
  }

  get shellVisible(): boolean {
    return !this.fragmentCount && CONTAINER_PROFILES[this.containerForm].visible;
  }

  get rewindDepth(): number {
    return this.ringLen;
  }

  get radialSpread(): number {
    const p=this.profile;
    return this.wasmSim?.ss_water_spread(Math.max(p.rBase,p.rRim))??0;
  }

  /** Counts of spilled and airborne parcels for the readout. */
  getParcelCounts(): { spilledParcels: number; airborneParcels: number } {
    const counts=this.wasmSim?.ss_water_count(Number(!this.shellVisible))??0;
    return {spilledParcels:counts&65535,airborneParcels:counts>>>16};
  }

  // Only the presentation clock may sleep. Exact steps always run the
  // complete solver. A moving wall, a travelling drop or a pending replay
  // takes priority over the mean kinetic energy of the column.
  canSleep(): boolean {
    if (!this.wasmSim || this.ringRedo || (this.ringHead===0 && this.previsit < 0) || this.discontinuity || this.drop ||
        this.direct || !this.isCalm() || this.activityEnergy > 0.0001) return false;
    if (this.body[4] && !this.fragmentCount) return false;
    if (this.fragmentCount && !this.cornersStill) return false;
    return !!this.wasmSim?.ss_water_quiet(Number(this.shellVisible),this.parcelSpacing);
  }

  // A tabletop can return an impulse every step without the face going
  // anywhere. Compare all three material vertices after the constraint
  // solve. The old state is already in the undo buffer. Bound translation
  // and rotation together even for a very long, narrow piece.
  private settledCorners(): boolean {
    const a=this.body, b=this.priorBody;
    if (a[7]!==b[7] || this.activityEnergy>.0001) return false;
    const limit=(.01*this.parcelSpacing)**2;
    for (let i=0; i<a[7]; ++i) {
      const p=8+19*i;
      const dx=a[p]-b[p],dy=a[p+1]-b[p+1],dz=a[p+2]-b[p+2];
      if (a[p+3]**2+a[p+4]**2+a[p+5]**2>.01) return false;
      for(let j=p+9;j<p+18;j+=3) {
        const x=dx+a[j]-b[j],y=dy+a[j+1]-b[j+1],z=dz+a[j+2]-b[j+2];
        if(x*x+y*y+z*z>limit) return false;
      }
    }
    return true;
  }

  isCalm(): boolean {
    return (
      this.activityEnergy < 0.012 &&
      Math.abs(this.angle - this.angleTarget) < 0.004 &&
      Math.abs(this.liftY - this.liftTarget) < 0.0001 &&
      Math.hypot(this.x-this.targetX, this.z-this.targetZ) < .0001 &&
      !this.touchActive
    );
  }

  wake(energy = 1.0): void {
    if (energy > this.activityEnergy) this.activityEnergy = energy;
  }

  setTouchActive(active: boolean): void {
    this.touchActive = active;
    if (active) this.wake(1.0);
  }

  private capture(): void {
    this.pose.set([this.angle,this.x,this.liftY,this.z,this.angleTarget,this.targetX,
      this.liftTarget,this.targetZ,this.angVel,this.profile.index,this.activityEnergy,Number(this.pourActive),this.rodStep,this.volumeScaleVal,this.tier,CONTAINER_PROFILES[this.filledForm].index,Number(this.pivoting),this.interactions]);
  }

  private resetXorRingAtCurrentState(): void {
    this.capture();
    this.wasmSim!.ss_visit_start();
    this.firstEdge=this.simStep;
    this.branchRevision++;
    this.geometry=this.arrivalProfile={...this.profile};
    this.extent=this.ringHead=this.ringLen=this.ringRedo=0;
  }

  private recordBoundary(priorTier=this.tier): void {
    this.interactions=0;
    if(!this.wasmSim)return;
    this.stepReversibleLattice(1);
    this.simStep++;this.simTime=this.simStep*DT;
    this.commit(2,-1,priorTier);
  }

  private commit(kind:number,lane:number,boundaryTier?:number):void {
    const m=this.wasmSim!,i=this.ringHead;
    this.capture();
    if(this.rebuilding){m.ss_visit_sync();return;}
    if(i<this.extent){
      this.remember(this.firstEdge,this.extent);
      m.ss_path_fork(i);
      this.branchRevision++;
      m.ss_visit_cut(i);
    }
    if(!i){this.firstEdge=this.simStep-1;m.ss_visit_begin();}
    const p=this.profile,g=this.geometry;
    // Geometry is an independent input. Two cylinders can have the same
    // form, tier and scale and completely different natural periods.
    const shape=g.form!==p.form || g.index!==p.index || g.kindCode!==p.kindCode || g.rBase!==p.rBase ||
      g.rRim!==p.rRim || g.height!==p.height || g.base!==p.base || g.wall!==p.wall;
    if(kind||this.pendingMarks.length||shape){
      const f:Input={};
      if(shape)f.profile=this.geometry={...p};
      if(boundaryTier!==undefined)f.boundaryTier=boundaryTier;
      if(kind===2)f.delta=m.ss_visit_exception();
      else f.recipe=m.ss_visit_steer(lane,this.displacement);
      if(this.pendingMarks.length){
        this.peakMarks=Math.max(this.peakMarks,m.ss_mark_count()+this.pendingMarks.length/4);
        f.contacts=m.ss_visit_events(this.pendingMarks.length);
        this.record(f.contacts)!.set(this.pendingMarks);
        this.pendingMarks.length=0;
      }
      m.ss_path_push(i,f.delta??0,f.recipe??0,f.contacts??0,boundaryTier??-1,
        shape?CONTAINER_ORDER.indexOf(p.form):-1,p.index,p.kindCode,Number(p.visible),
        p.rBase,p.rRim,p.height,p.base,p.wall);
      this.refresh();
    }
    // The N2 involution already advanced the live basis. Neither a
    // second sync nor a whole vessel sample is needed for that edge.
    if(kind!==2)m.ss_visit_advance(i+1);
    this.extent=this.ringHead=++this.ringLen;
    this.ringRedo=0;
  }
  private geometryAt(t:number):ContainerProfile {
    return this.shapeAt(this.wasmSim!.ss_path_shape(t));
  }
  private loadState():void {
    [this.angle,this.x,this.liftY,this.z,this.angleTarget,this.targetX,this.liftTarget,this.targetZ,this.angVel]=this.pose;
    this.containerForm=CONTAINER_ORDER[this.pose[9]];
    this.activityEnergy=this.pose[10];this.pourActive=!!this.pose[11];this.rodStep=this.pose[12];
    this.volumeScaleVal=this.pose[13];this.tier=this.pose[14];this.pivoting=!!this.pose[16];this.interactions=this.pose[17];
    this.filledForm=CONTAINER_ORDER[this.pose[15]] as Exclude<ContainerForm,"open">;
    this.drivenLane=-1;this.drop=null;this.touchActive=this.direct=false;
    this.wasmSim?.ss_rod_scale(this.tier);
  }
  private edit(lane:number,dx:number):void{
    if(lane<0)return;
    const m=this.wasmSim!,n=m.ss_rod_sites() as bigint;
    const boundary=(n*BigInt(lane%12)/24n)*2n;
    m.ss_rod_edit(lane,m.ss_rod_origin(n,BigInt(this.rodStep)*2n,boundary),dx);
  }
  // A resident date never needs a secondary step. For a missing
  // evaluation start at the closest existing predecessor and stop at
  // the requested date. Never evaluate a speculative neighbor.
  private warm(index:number):void{
    const host=this.wasmSim!;
    if(index<=0 || index>this.extent || host.ss_visit_at(index))return;
    let base=host.ss_visit_floor(index);
    host.ss_visit_enter(this.peakMarks);
    try{
      this.refresh();
      if(!this.decoder){
        const d=this.decoder=new FluidKernel();
        d.rebuilding=true;
        d.bindMachine(host,undefined,this.materialWords);
      }
      this.decoder.refresh();
      if(host.ss_visit_n2_floor){
        const n2=host.ss_visit_n2_floor(index);
        if(n2>base)base=n2;
      }
      this.reconstruct(base,index);
    }finally{ host.ss_visit_leave(); }
  }
  private reconstruct(base:number,index:number):void{
    const d=this.decoder!,m=this.wasmSim!;
    if(!m.ss_visit_restore(base))throw Error("missing trajectory basis");
    d.loadState();
    Object.assign(d.profile,this.geometryAt(base));
    d.simStep=this.firstEdge+base;d.simTime=d.simStep*DT;d.firstEdge=d.simStep;
    if(!m.ss_mark_load(0))throw Error("packet basis");
    m.ss_path_cross(0,base);
    const stride=m.ss_visit_stride();
    // Fill adjacent missing dates while they are already in this child.
    // Earlier coarse gaps can span more than one stride.
    const start=index-(m.ss_visit_window?.() ?? stride)+1;
    for(let t=base+1;t<=index;t++){
      const f=this.edge(t-1);
      if(f?.contacts)m.ss_path_cross(t-1,t);
      if(f && !f.recipe){
        if(f.delta && !m.ss_visit_apply(f.delta))throw Error("invalid water overlay");
        d.loadState();
      }else if(f?.recipe){
        if(!m.ss_visit_rebuild(BigInt(d.rodStep),f.recipe))throw Error("invalid water intervention");
        d.loadState();
      }else if(!d.stepForward(true))throw Error("inactive child");
      if(f?.profile)Object.assign(d.profile,f.profile);
      d.simStep=this.firstEdge+t;d.simTime=d.simStep*DT;
      if(t<start){
        if(t%stride===0)m.ss_visit_waypoint(t);
      }else{
        if(!m.ss_visit_at(t))m.ss_visit_refill(t,index);
      }
    }
  }
  // Channel readings belong to the last *completed* physical interval.
  // A contact or scale edit alone leaves that reading intact. On undoing
  // a physical step into a run of edits, resolve the preceding interval
  // with its original marks and scale. No full drive array in the journal.
  private restoreDrive(slot:number,dir:1|-1,force=false):void {
    const m=this.wasmSim!;
    const tick=BigInt(this.rodStep);
    if(!force && this.edge(slot)?.boundaryTier!==undefined && m.ss_rod_head()===tick)return;
    const end=dir===1 ? slot+1 : slot;
    let start=end, tier=this.tier;
    if(tick!==0n)while(start>0){
      const f=this.edge(start-1);
      if(f?.boundaryTier===undefined)break;
      start--;
      m.ss_path_cross(start+1,start);
      tier=f.boundaryTier;
    }
    if(tier!==this.tier)m.ss_rod_scale(tier);
    m.ss_rod_restore(tick);
    if(tier!==this.tier)m.ss_rod_scale(this.tier);
    if(start<end)m.ss_path_cross(start,end);
  }
  private restore(slot:number,dir:1|-1):void{
    // Verify the temporal join before applying an involution. Checking
    // the base of the first edge once per crossing also catches a wrong
    // incoming phase before it can corrupt the rod clock.
    if(slot===0 && dir===1){
      if(this.simStep!==this.firstEdge)throw Error("contact clock mismatch");
      if(!this.wasmSim!.ss_visit_join())throw Error("contact source mismatch");
    }
    const m=this.wasmSim!,t=slot+(dir>0?1:0);
    const inverse=m.ss_path_invert(t-dir,t);
    if(!inverse && !m.ss_visit_at(t))this.warm(t);
    m.ss_path_cross(t-dir,t);
    if(!inverse && !m.ss_visit_restore(t))throw Error("missing trajectory sample");
    this.loadState();
    if(this.edge(slot)?.profile)this.geometry=this.geometryAt(t);
    Object.assign(this.profile,this.geometry);
    this.restoreDrive(slot,dir);
    this.wasmSim?.ss_v12_water_phase(BigInt(this.rodStep));
    this.stepReversibleLattice(dir);
    this.simStep+=dir;this.simTime=this.simStep*DT;
  }

  private crossLattice(dir:1|-1,n:number):void{
    if(!this.rebuilding)this.wasmSim!.ss_lattice_span(dir,BigInt(n));
    this.latEpoch+=dir*n;
  }
  // The signed channel phase and standing slosh mode meet the initial
  // column at zero without reflecting any visitor input.
  private beforeArrival(dir:1|-1,nSteps=1):void{
    const prior=this.previsit;
    this.previsit+=dir*nSteps;
    this.loadState();
    const omega=Math.sqrt(9.80665*1.841/this.profile.rRim);
    const a=omega*(prior*DT),b=omega*(this.previsit*DT);
    this.wasmSim!.ss_visit_slosh(this.profile.base,this.profile.height,omega,
      1-Math.cos(a),Math.sin(a),1-Math.cos(b),Math.sin(b),
      (prior?1:0)|(this.previsit?2:0));
    const n=this.wasmSim!.ss_rod_sites() as bigint;
    const k=Number((BigInt(this.previsit)%(n/2n)+n/2n)%(n/2n));
    this.rodStep=k;
    this.wasmSim!.ss_rod_restore(BigInt(k));
    this.wasmSim!.ss_v12_water_phase(BigInt(k));
    this.crossLattice(dir,nSteps);
    this.simStep+=dir*nSteps;this.simTime=this.simStep*DT;
    this.capture();this.wasmSim!.ss_visit_signed_pose();
  }

  /**
   * Exact pairwise-odd reversible integer kick-and-drift lattice evolution with Z/2Z Möbius
   * half-twist seam across x=0 <-> x=N-1 (bit-exact involutory forward/backward).
   */
  stepReversibleLattice(direction: 1 | -1): void {
    this.crossLattice(direction,1);
  }

  private fill(): void {
    const p=this.profile, depth=fillDepth(p), full=volume(p,depth);
    const spacing=Math.cbrt(full / this.count);
    const mass=998.2*spacing**3;
    const scale=this.materialWords ? Math.sqrt(3*1.380649e-23*293.15/mass)/512 : 0;
    this.wasmSim!.ss_water_fill(p.rBase,p.rRim,p.height,p.base,p.wall,
      depth,spacing,full,scale,Number(!this.shellVisible));
  }

  initContainedWater(form: Exclude<ContainerForm, "open">): void {
    this.body?.fill(0);this.drop=null;this.pivoting=false;
    this.containerForm = this.filledForm = form;
    this.x = this.z = this.targetX = this.targetZ = 0;
    this.direct = this.touchActive = false;

    this.angle = 0;
    this.angleTarget = 0;
    this.angVel = 0;
    this.liftY = 0;
    this.liftTarget = 0;
    this.pourActive = false;
    if(!this.wasmSim)this.simTime=this.simStep=0;
    this.rodStep = 0;
    this.rodEdits?.fill(0);
    this.clearMarks();
    this.drivenLane=-1;
    this.wasmSim?.ss_rod_restore(0n);
    this.latEpoch = 0;
    if(this.wasmSim){
      this.latField.fill(0);
      this.latMom.fill(0);
      this.fill();
    }
    this.activityEnergy = 0.004;
    this.recordBoundary();
  }

  /**
   * Switch container form. Switching to 'open' vanishes the glass wall immediately so the
   * standing water column collapses and spills freely across the reflective obsidian plinth.
   * Switching back to any enclosed vessel cleanly re-contains and refills it.
   */
  setContainer(form: ContainerForm): ContainerForm {
    if (form === "open") {
      // Removing a boundary supplies no impulse. Pressure and gravity
      // act on precisely the same moving liquid on the following tick.
      this.body?.fill(0);this.drop=null;this.pivoting=false;
      this.containerForm = "open";
      this.x = this.z = this.targetX = this.targetZ = 0;
      this.direct = this.touchActive = false;
      this.pourActive = false;
      this.angle = 0;
      this.angleTarget = 0;
      this.liftY = 0;
      this.liftTarget = 0;
      this.angVel = 0;
      this.wasInside?.fill(0);
      this.wake(1.4);
      this.recordBoundary();
      return this.containerForm;
    }

    this.initContainedWater(form);
    return this.containerForm;
  }

  private pivotStep(dt:number) {
    const m=this.wasmSim!;
    const ptr=m.ss_v12_pivot(this.angle,this.angleTarget,this.angVel,
      this.profile.height,this.profile.rBase,dt);
    return new Float64Array(m.memory.buffer,ptr,3);
  }

  triggerPourImpulse(targetAngleRad?: number): boolean {
    this.ringRedo = 0;
    if(this.body)this.body[4]=0;
    this.drop=null;
    if (!this.shellVisible) {
      this.initContainedWater("tumbler");
    }
    if (typeof targetAngleRad === "number") {
      this.angleTarget = Math.max(-1.5, Math.min(1.5, targetAngleRad));
      this.pourActive = Math.abs(this.angleTarget) > 0.15;
    } else if (this.pourActive || Math.abs(this.angleTarget) > 0.25) {
      this.pourActive = false;
      this.angleTarget = 0;
      this.liftTarget = 0;
    } else {
      this.pourActive = true;
      this.angleTarget = 0.96;
    }
    this.pivoting = true;
    if(this.wasmSim){
      const target=this.pivotStep(0);
      this.targetX=this.x+target[1];
      this.liftTarget=target[2];
    }
    this.wake(1.35);
    return this.pourActive;
  }

  // The same support picks the contact for a tap or a single-packet edit.
  // Zero is a pure query. A miss must never reuse the last selected parcel.
  // A hold and a moving tap read the same top-face address, including
  // after a population change is reversed at a fixed volume.
  surfaceAddress(parcel: number): bigint | null {
    const m=this.wasmSim;
    if(!m||!this.materialWords||!Number.isInteger(parcel)||parcel<0||parcel>=this.count)return null;
    const addr=m.ss_surface_packet(parcel,this.parcelSpacing);
    if(!addr)return null;
    const site=new Uint32Array(m.memory.buffer,addr,4);
    const w=BigInt(site[0]),x=BigInt(site[1]),z=BigInt(site[2]);
    return (BigInt(parcel)+1n)*(w*w*(w/2n))-w*w+z*w+x;
  }

  pickContact(nx: number, ny: number, picked: boolean): number {
    return this.tapField(nx,ny,0,picked);
  }

  private tapField(nx:number,ny:number,strength:number,picked:boolean): number {
    const ex=this.wasmSim;
    if (!ex || !Number.isFinite(strength+nx+ny))return -1;
    const p=this.profile;
    if(p.visible){
      const c=Math.cos(this.angle),s=Math.sin(this.angle);
      const hit=picked?new Float32Array(ex.memory.buffer,ex.ss_tap_point(nx,ny),3):null;
      const count=this.count-(ex.ss_water_count(0)&65535);
      const mass=count*this.parcelSpacing**3;
      if(mass<=0)return -1;
      let lo=0,hi=p.height-p.base;
      for(let k=0;k<16;k++){
        const mid=.5*(lo+hi);
        if(volume(p,mid)<mass)lo=mid;else hi=mid;
      }
      const depth=.5*(lo+hi);
      const slope=(p.rRim-p.rBase)/p.height;
      const radius=p.rBase-p.wall+slope*(p.base+(slope<0?depth:0));
      const x=hit?.[0]??((nx-.5)*2*radius),z=hit?.[2]??0;
      const reach=Math.min(1,.32*radius/Math.max(Math.hypot(x,z),1e-8));
      const r=radius*.65;
      const h=Math.min(depth*.68,Math.max(r*.75,depth*.48));
      const top=p.base+depth;
      const y=top-h*Math.max(.14,Math.min(.64,(top-(hit?.[1]??(p.height*(1-ny))))/depth));
      // The centre pushes down. The stream function brings water up
      // around it. The free surface then evolves under the pressure solve.
      ex.ss_a4_tap(this.x,this.liftY,this.z,c,s,x*reach,y,z*reach,
        r,h,-2.2*strength*Math.min(1,h/r),1);
    }else{
      const d=this.parcelSpacing;
      ex.ss_a4_tap(0,0,0,1,0,(nx-.5)*1.4,d*.48,(ny-.55)*1.4,
        .35*this.volumeScale,Math.max(2*d,.16),-.92*strength,0);
    }
    return ex.ss_a4_parcel();
  }

  applySplashImpulse(nx: number, ny: number, strength = 1.0, picked=false): void {
    if(!this.wasmSim || !Number.isFinite(strength+nx+ny) || !strength)return;
    const parcel=this.tapField(nx,ny,strength,picked);
    if(parcel<0)return;
    this.ringRedo=0;
    const id=this.surfaceAddress(parcel);
    if(id!==null)this.moveContact(id,Math.round(63*Math.tanh(strength)));
    this.wake(1.25);this.discontinuity=true;
  }

  stepForward(force = false,
      observe?: (fraction:number,pose:Float32Array)=>void): boolean {
    // Replaying the recorded visit unconditionally at the left end
    // would also be wrong if a visitor goes farther into the past.
    const join=this.ringRedo ? this.firstEdge : 0;
    if(!this.rebuilding && this.ringHead===0 && this.simStep<join && !this.direct && !this.discontinuity && !this.pivoting){
      this.beforeArrival(1);return true;
    }
    if (this.ringRedo > 0) {
      this.restore(this.ringHead, 1);
      this.ringHead++;
      this.ringLen++;
      this.ringRedo--;
      return true;
    }
    const ex = this.wasmSim;
    if (!ex || (!force && this.isCalm())) return false;
    const p = this.profile;
    const a0 = this.angle, x0 = this.x, y0 = this.liftY, z0 = this.z;
    const dynamic=!!this.body[4]&&!this.touchActive&&!this.direct;
    let kind=0;
    if(!this.rebuilding){
      this.capture();
      kind=ex.ss_visit_input_kind();
      if(!kind && (this.direct||this.drivenLane>=0||this.touchActive && this.body[4]))kind=1;
    }
    let da=this.angleTarget-a0,dx=this.targetX-x0,dy=this.liftTarget-y0;
    const dz=this.targetZ-z0;
    if(this.pivoting && !dynamic && !this.direct){
      // A critically damped angular actuator turns the glass about the
      // grip. The support point stays on the table as the base pivots.
      const step=this.pivotStep(DT);
      da=step[0];dx=step[1];dy=step[2]-y0;
    }
    this.direct=false;
    this.angVel=da/DT;
    const travel=Math.abs(da)*p.height+Math.hypot(dx,dy,dz);
    // Keep gravitational motion resolved when the marker spacing is
    // small. The same substep count is saved with the replay recipe.
    const spacing=this.parcelSpacing;
    const gravitySteps=DT*Math.sqrt(9.80665/spacing)/.22;
    const steps=Math.max(2,Math.ceil(gravitySteps),Math.ceil(travel/.042));
    const lane=this.drivenLane;
    this.edit(lane,this.displacement);this.drivenLane=-1;
    const args=[Number(this.shellVisible),p.rBase,p.rRim,p.height,p.base,p.wall,a0,x0,y0,z0,da,dx,dy,dz,steps,spacing,Number(dynamic)];
    // No event, promise, history operation or second body can enter
    // between these two calls. The optical aperture borrows this pose.
    // A free vessel derives its substeps from the incoming velocity.
    // Ask it for the central crossing of that same integration.
    const cut=observe && !this.rebuilding ? (dynamic?1:steps>>>1) : 0;
    let interrupted=false,failure:unknown;
    let energy=ex.ss_v12_water(BigInt(this.rodStep),...args,cut);
    if(cut && energy>=0){
      try{
        observe!(dynamic ? .5 : cut/steps,new Float32Array(ex.memory.buffer,ex.ss_v12_pose(),4));
      }catch(error){
        interrupted=true;failure=error;
      }finally{
        energy=ex.ss_v12_resume();
      }
    }
    if (energy < 0) return false;
    this.rodStep = Number(ex.ss_rod_head());
    const pose = new Float32Array(ex.memory.buffer,ex.ss_v12_pose(),4);
    if(dynamic){
      this.angVel=(pose[0]-a0)/DT;
      [this.angleTarget,this.targetX,this.liftTarget,this.targetZ]=pose;
    }
    this.angle = pose[0]; this.x = pose[1]; this.liftY = pose[2]; this.z = pose[3];
    this.activityEnergy = Math.max(this.activityEnergy*Math.exp(-DT*4), energy/this.count);
    this.cornersStill = this.fragmentCount>0 && this.settledCorners();
    this.interactions = ex.ss_wsim_interactions();
    this.stepReversibleLattice(1);
    this.simStep++;
    this.simTime = this.simStep * DT;
    const event=this.discontinuity||this.drop;
    if(this.drop){
      const [ux,uy,uz,w]=this.drop;
      const arm=ex.ss_glass_centre(p.rBase,p.rRim,p.height,p.base,p.wall);
      this.body.set([ux+w*arm*Math.cos(this.angle),uy-w*arm*Math.sin(this.angle),uz,w,1,0,0,0]);
      this.drop=null;
    }
    this.discontinuity=false;
    this.commit(event?2:kind,lane);
    if(interrupted)throw failure;
    return true;
  }

  // Observe an existing visit at one coordinate. Each sparse contact
  // intervening between the endpoints must be crossed, in input order.
  // No intermediate aperture, drive readout or image is required.
  private traverse(dir:1|-1,n:number):void {
    if(!n)return;
    const m=this.wasmSim!,from=this.ringHead,t=from+dir*n;
    if(n===1)this.restore(dir<0?t:from,dir);
    else {
      if(!from && (this.simStep!==this.firstEdge || !m.ss_visit_join()))
        throw Error("contact source mismatch");
      const inverse=m.ss_path_invert(from,t);
      if(!inverse && !m.ss_visit_at(t))this.warm(t);
      m.ss_path_cross(from,t);
      if(!inverse && !m.ss_visit_restore(t))throw Error("missing trajectory endpoint");
      this.loadState();
      this.geometry=this.geometryAt(t);
      Object.assign(this.profile,this.geometry);
      this.restoreDrive(dir<0?t:t-1,dir);
      m.ss_v12_water_phase(BigInt(this.rodStep));
      this.crossLattice(dir,n);
      this.simStep=this.firstEdge+t;this.simTime=this.simStep*DT;
    }
    this.ringHead=t;
    this.ringLen+=dir*n;this.ringRedo-=dir*n;
  }
  rewindSteps(steps = 1): boolean {
    const n=Math.trunc(steps);
    if(!this.wasmSim||!Number.isSafeInteger(n)||n<=0)return false;
    const span=Math.min(n,this.ringHead);
    this.traverse(-1,span);
    if(span<n)this.beforeArrival(-1,n-span);
    return true;
  }

  /** Observe signed time exactly. New forward intervals run the coupled law. */
  stepExact(n: number): void {
    let k = Math.trunc(n);
    if(!Number.isSafeInteger(k)||!k||!this.wasmSim)return;
    if(k<0){this.rewindSteps(-k);return;}
    const join=this.ringRedo ? this.firstEdge : 0;
    if(this.ringHead===0 && this.simStep<join && !this.direct && !this.discontinuity && !this.pivoting){
      const prior=Math.min(k,join-this.simStep);
      this.beforeArrival(1,prior);
      k-=prior;
    }
    const span=Math.min(k,this.ringRedo);
    this.traverse(1,span);
    for(let i=span;i<k;i++)this.stepForward(true);
  }

  /** Digest the live physical state, including momenta and containment. */
  stateDigest(): string {
    if(!this.wasmSim)return "";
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

    mix(this.simStep | 0);
    this.capture();
    for (const word of this.current) mix(word);
    if(this.contactBytes)for(const word of this.marks())mix(word);
    for (let i = 0; i < this.latField.length; i++) mix(this.latField[i]);
    for (let i = 0; i < this.latMom.length; i++) mix(this.latMom[i]);

    const hex = (u: number): string => (u >>> 0).toString(16).padStart(8, "0");
    return `${hex(h0)}${hex(h1)}${hex(h2)}${hex(h3)}`;
  }

}

export { M_LATTICE };
