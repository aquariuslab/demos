// public/space/softspace-beach-sim-worker.js
// Dedicated Web Worker running the authoritative 512x256 Q10.22 integer contact lattice,
// 20-keyframe 5 s dissipative rewind ring, unbounded bit-reversible negative-time core,
// footprint washout, and self-tests off the main thread.
// The reader owns the published slot. Three workers share one physical
// lattice and write the next slot in disjoint row intervals. Release each
// phase only after its producer bands have completed.

const NX = 512;
const NZ = 256;
const CELLS = NX * NZ;
const REC_BYTES = CELLS * 8 * 4;
const CTRL_CMD = 0, CTRL_SEQ = 1, CTRL_DONE_1 = 2, CTRL_DONE_2 = 6;
const CTRL_SHIFT = 8;
const CMD_STEP_BATCH = 4, CMD_SHUTDOWN = 99;

let wasmMod = null;
let ex = null;
let sharedRec = null;
let recOffsets;
let haloSab = null;
let ctrl = null;
let issued,issuedKeep;
const READY=16,MAX_FOOTPRINTS=128,MAX_RIPPLES=64;

let latGen = 0;
let workingSlabBytes = 0;
let lastDigest = "0000000000000000";

let helpersOnline = 0;
let cmdSeq = 0;
let arrival = null,resident=false;

function memU8() {
  return new Uint8Array(ex.memory.buffer);
}

function applyWorld(world, seedLo, seedHi) {
  const fps = world.footprints || [];
  const rips = world.ripples || [];
  ex.ss_beach_set_world_scalars(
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
    ex.ss_beach_set_footprint(i, f.x, f.z, f.radius, f.depth);
  }
  for (let i = 0; i < rips.length && i < MAX_RIPPLES; i++) {
    const r = rips[i];
    ex.ss_coast_offer(i, r.x, r.z, r.t0, r.amp);
  }
  ex.ss_beach_set_seed(seedLo >>> 0, seedHi >>> 0);
}

function hex64(lo, hi) {
  const h = ((BigInt(hi >>> 0) << 32n) | BigInt(lo >>> 0)).toString(16);
  return h.padStart(16, "0");
}

function waitSlotAtLeast(idx, target) {
  for (let i = 0; i < 256; i++) {
    if (((Atomics.load(ctrl, idx)-target)|0)>=0) return;
  }
  while (true) {
    const cur = Atomics.load(ctrl, idx);
    if (((cur-target)|0)>=0) return;
    Atomics.wait(ctrl, idx, cur, 5);
  }
}

function dispatchHelpersCmd(cmd) {
  const seq = cmdSeq = (cmdSeq+1)|0;
  Atomics.store(ctrl, CTRL_CMD, cmd);
  Atomics.store(ctrl, CTRL_SEQ, seq);
  Atomics.notify(ctrl, CTRL_SEQ, 2);
  return seq;
}

function waitHelpersDone(seq) {
  waitSlotAtLeast(CTRL_DONE_1, seq);
  waitSlotAtLeast(CTRL_DONE_2, seq);
}

function runMasterParallelChunk(steps, pack) {
  if(!ex.ss_v12_coast_begin(steps,pack))throw Error("Inactive coast");
  const seq=dispatchHelpersCmd(CMD_STEP_BATCH);
  ex.ss_v12_coast_band(0);
  waitHelpersDone(seq);
  if (!ex.ss_beach_rows_end(steps)) throw Error("Inconsistent shore clock");
}

function runCoast(target, settle) {
  const from=ex.ss_beach_lat_clock();
  let command=-1;
  while ((command=ex.ss_coast_schedule(target,settle,command))>=0)
    runMasterParallelChunk(command>>>1,command&1);
  return ex.ss_beach_lat_clock()-from;
}

function runHelperLoop(bandId) {
  const done = bandId===1 ? CTRL_DONE_1 : CTRL_DONE_2;
  let seen=0;
  for (;;) {
    while (Atomics.load(ctrl,CTRL_SEQ)===seen) Atomics.wait(ctrl,CTRL_SEQ,seen);
    seen=Atomics.load(ctrl,CTRL_SEQ);
    if (Atomics.load(ctrl,CTRL_CMD)===CMD_SHUTDOWN) return;
    ex.ss_v12_coast_band(bandId);
    Atomics.store(ctrl,done,seen);
    Atomics.notify(ctrl,done,1);
  }
}

function publishRec(type, reqId, settled, stepsTaken, skipDigest, slot) {
  // Internal segments, including a footprint birth, must all write the
  // *same* unpublished slot. Advance only at the publication barrier.
  ++latGen;

  const fpKeepPtr = ex.ss_beach_fp_keep_ptr();
  const fpKeep=issuedKeep??new Float32Array(MAX_FOOTPRINTS);
  fpKeep.set(new Float32Array(ex.memory.buffer, fpKeepPtr, MAX_FOOTPRINTS));

  if (!skipDigest) {
    ex.ss_beach_lat_compute_digest();
    lastDigest = hex64(ex.ss_beach_lat_digest_lo(), ex.ss_beach_lat_digest_hi());
  }

  const simStep = ex.ss_beach_lat_clock() | 0;
  if(issued && type==="state"){
    if(Atomics.load(ctrl,READY))throw Error("Unconsumed coast publication");
    issued[0]=reqId;issued[1]=latGen;issued[2]=slot;
    issued[3]=+settled;issued[4]=stepsTaken;issued[5]=simStep;
    issued[6]=ex.ss_beach_lat_x0();issued[7]=ex.ss_beach_lat_z0();
    issued[8]=ex.ss_beach_lat_n_inj()>>>0;
    issued[9]=firstStep??ex.ss_beach_lat_rewind_min_clock();
    issued[10]=Math.max(0,simStep-(firstStep??simStep));
    issued[11]=+(ex.ss_beach_lat_in_reversible_core()!==0);
    issued[12]=workingSlabBytes;
    issued[13]=parseInt(lastDigest.slice(0,8),16);
    issued[14]=parseInt(lastDigest.slice(8),16);
    issued.set(new Float64Array(ex.memory.buffer,ex.ss_v12_coast_read(),41),15);
    // Release all three bands, the washout factors and the lens as a
    // single observation. The wake contains no state or address.
    Atomics.store(ctrl,READY,1);
    self.postMessage(1);
    return;
  }
  const payload = {
    type,
    reqId: reqId | 0,
    latGen,
    recSlot: slot,
    settled: Boolean(settled),
    stepsTaken: stepsTaken | 0,
    simStep,
    timeS: simStep / 120,
    machine: new Float64Array(ex.memory.buffer,ex.ss_v12_coast_read(),41).slice(),
    x0: ex.ss_beach_lat_x0(),
    z0: ex.ss_beach_lat_z0(),
    nInj: ex.ss_beach_lat_n_inj() >>> 0,
    rewindMinStep: firstStep ?? ex.ss_beach_lat_rewind_min_clock(),
    rewindDepthSteps: Math.max(0,simStep-(firstStep??simStep)),
    inReversibleCore: ex.ss_beach_lat_in_reversible_core() !== 0,
    latticeDigest: lastDigest,
    workingSlabBytes,
    fpKeep,
  };

  if (sharedRec && sharedRec.byteLength >= REC_BYTES * 2) {
    payload.shared = true;
    self.postMessage(payload);
    return;
  }

  const recPtr = ex.ss_beach_rec_ptr();
  const copyBuf = new ArrayBuffer(REC_BYTES);
  new Uint8Array(copyBuf).set(new Uint8Array(ex.memory.buffer, recPtr, REC_BYTES));
  payload.shared = false;
  payload.recBuffer = copyBuf;
  self.postMessage(payload, [copyBuf]);
}

// Only inputs are authoritative. A checkpoint is an optional evaluation
// of their prefix. Preserve insertion order within the visible 64 / 12
// windows, even when a later press has an earlier birth time.
const keys=new Map(), prints=[], splashes=[], turns=[], weather=[];
let firstStep=null, arrivalWorld=null, lastWind;
const born=f=>f.bornStep??-Infinity;
const dropped=r=>Math.round(r.t0*120);
function after(list,t){
  let l=0,h=list.length;
  while(l<h){
    const m=(l+h)>>>1;
    if(list[m]<=t)l=m+1;else h=m;
  }
  return l;
}
function turn(t){
  if(!Number.isInteger(t))return;
  const i=after(turns,t);
  if(!i||turns[i-1]!==t)turns.splice(i,0,t);
}
function latest(events,t,limit,when,end=events.length){
  const active=[];
  for(let i=end;i-- && active.length<limit;)if(when(events[i])<=t)active.push(events[i]);
  return active.reverse();
}
// Positions are append-only. A carry supersedes its source only from
// its birth, leaving both sides of a signed visit independently legible.
function activeSand(t,end=prints.length){
  const active=[];
  let moved;
  for(let i=end;i-- && active.length<MAX_FOOTPRINTS;){
    const f=prints[i];
    if(born(f)>t || moved?.has(f.source??i))continue;
    if(f.source!==undefined)(moved??=new Set()).add(f.source);
    active.push(f);
  }
  return active.reverse();
}
function atClock(world,t){
  const out={...world,timeS:t/120,footprints:activeSand(t),ripples:latest(splashes,t,MAX_RIPPLES,dropped)};
  for(let j=weather.length;j--;)if(weather[j].at<=t){
    out.windMps=weather[j].wind;break;
  }
  return out;
}
// The coast retains the previous forcing until we finish its inverse.
// Supply the original inputs, including older prints outside today's 64.
function reverseInputs(msg,target,dirty,joined){
  if(!ex.ss_contact_reverse_begin(target,dirty,firstStep??NaN,joined))return;
  const end=prints.length-(msg.births?.footprints.length??0);
  do{
    const high=ex.ss_beach_lat_clock();
    let cut=target;
    for(let j=0;j<end;j++){
      const date=born(prints[j]);
      ex.ss_contact_reverse_date(date);
      if(date>cut && date<high && Number.isInteger(date))cut=date;
    }
    if(!ex.ss_contact_reverse_take())break;
    const active=activeSand(cut,end);
    for(let j=active.length;j--;){
      const f=active[j];
      if(!ex.ss_contact_reverse_stamp(born(f),f.x,f.z,f.radius,f.depth))break;
    }
  }while(ex.ss_contact_reverse_end());
}
function record(msg,before){
  let dirty=Infinity;
  const added=msg.births??(firstStep===null?msg.world:null);
  if(added){
    for(const f of added.footprints){prints.push(f);turn(born(f));dirty=Math.min(dirty,born(f));}
    for(const r of added.ripples){splashes.push(r);turn(dropped(r));dirty=Math.min(dirty,dropped(r));}
  }
  const wind=msg.world.windMps;
  if(lastWind!==wind){
    const at=firstStep===null?-Infinity:before;
    weather.push({at,wind});turn(at);dirty=Math.min(dirty,at);lastWind=wind;
  }
  if(firstStep!==null && dirty<Infinity){
    const cut=Math.max(dirty,firstStep);
    ex.ss_beach_invalidate_after(cut);
    for(const t of keys.keys())if(t>cut)keys.delete(t);
  }
  return dirty;
}
function saveVisit(clock) {
  if (keys.has(clock) || ex.ss_beach_lat_in_reversible_core()) return;
  ex.ss_arrival_store();
  const a=ex.ss_arrival_ptr();
  // A live visit with over 16 roots cannot fit the portable entry
  // header. Keep the previous exact key and its dated contact stream.
  if(new DataView(ex.memory.buffer,a,4).getUint32(0,true)!==1)return;
  const data=memU8().slice(a,a+ex.ss_arrival_size());
  let stored=Promise.resolve({data});
  if(typeof CompressionStream!=="undefined" && typeof DecompressionStream!=="undefined"){
    stored=new Response(new Blob([data]).stream().pipeThrough(new CompressionStream("gzip")))
      .arrayBuffer().then(bytes=>({bytes})).catch(()=>({data}));
  }
  keys.set(clock,stored);
  // Bound the resident cache without discarding input history.
  if(keys.size>24){
    const sorted=Array.from(keys.keys()).sort((a,b)=>a-b);
    let remove=1,score=Infinity;
    for(let j=1;j<sorted.length-2;j++){
      const cost=(sorted[j+1]-sorted[j-1])/Math.max(1,clock-sorted[j]);
      if(cost<score){score=cost;remove=j;}
    }
    keys.delete(sorted[remove]);
  }
}
async function recallVisit(to,world,lo,hi) {
  const start=Math.max(firstStep,to);
  let clock=firstStep;
  if(!resident){
  // Recreate the last exchange even at the exact compressed key.
  for(const n of keys.keys())if(n<start&&n>clock)clock=n;
  const entry=await keys.get(clock);
  const bytes=entry.data||new Uint8Array(await new Response(new Blob([entry.bytes]).stream()
    .pipeThrough(new DecompressionStream("gzip"))).arrayBuffer());
  memU8().set(bytes,ex.ss_arrival_ptr());
  }
  if(!ex.ss_visit_open(clock))throw Error("coast checkpoint mismatch");
  // Walk the actual input boundaries from this key. A large jump is
  // partitioned before the native cold-start threshold.
  if(clock<start){
    const target=atClock(world,start);
    applyWorld(target,lo,hi);
    executeSync(target,lo,hi);
  }
  applyWorld(world,lo,hi);
}

function executeSync(world, seedLo, seedHi) {
  const to=Math.round(world.timeS*120);
  // Recover the actual starting clock before planning births. A rewind
  // from 700 to 644 can first land at 630 and cross a print born at 637.
  // This applies identically to the one-band and three-band executions.
  if(firstStep!==null && ex.ss_beach_lat_plan_update()===2){
    if(!ex.ss_beach_lat_restore_keyframe(to))throw Error("coast key disappeared");
  }
  let from=ex.ss_beach_lat_clock();
  let steps=0;
  if(firstStep!==null && from>=firstStep && from<to) {
    // Apply a newly born impulse at its own clock, before leaving it.
    // The footprint at t enters the bed during the kick from t to t+1.
    let i=after(turns,from);
    while(from<to){
      const end=Math.min(to,turns[i]??Infinity,from+480);
      const edge=atClock(world,from);
      if(edge.ripples.some(r=>dropped(r)===from)){
        applyWorld(edge,seedLo,seedHi);
        ex.ss_beach_lat_inject_due_now(1);
      }
      edge.timeS=end/120;
      applyWorld(edge,seedLo,seedHi);
      steps+=syncSegment(edge,seedLo,seedHi);
      from=end;
      if(end===turns[i])i++;
      else if(end===to){applyWorld(world,seedLo,seedHi);return steps;}
    }
    applyWorld(world,seedLo,seedHi);
  }else if(firstStep!==null && from<to){
    for(let j=after(turns,from);j<turns.length && turns[j]<=to;j++){
      const t=turns[j];
      const edge={...atClock(world,t-1),timeS:t/120};
      applyWorld(edge,seedLo,seedHi);
      steps+=syncSegment(edge,seedLo,seedHi,false);
      if(t<firstStep && t<to && splashes.some(r=>dropped(r)===t)){
        const input=atClock(world,t);
        applyWorld(input,seedLo,seedHi);
        steps+=syncSegment(input,seedLo,seedHi,false);
      }
    }
    applyWorld(world,seedLo,seedHi);
  }
  return steps+syncSegment(world,seedLo,seedHi);
}
function syncSegment(world, seedLo, seedHi, observe=true) {
  const target = Math.floor(world.timeS * 120 + 0.5);
  const canParallel = helpersOnline >= 2 && sharedRec && sharedRec.byteLength >= REC_BYTES * 2;
  if (!canParallel) {
    const stepsTaken = ex.ss_v12_coast(observe?3:4,0,NZ);
    return stepsTaken;
  }

  const plan = ex.ss_beach_lat_plan_update();
  if (plan === 3) {
    const stepsTaken = ex.ss_v12_coast(observe?3:4,0,NZ);
    return stepsTaken;
  }

  // Use the same native reconstruction in motion and at rest.
  const recMode = 1;

  let rewound = 0;
  let preSteps = 0;
  if (plan === 1) {
    const warmupEnd = ex.ss_beach_lat_begin_dissip_init(target) | 0;
    const initClock = ex.ss_beach_lat_clock() | 0;
    if (warmupEnd === 390 && initClock === 30) {
      const defWorld = {
        timeS: 3.25,
        sunElev: 0.34,
        sunAzim: 0.42,
        tideM: world.tideM,
        windMps: 6.5,
        camYaw: 0,
        camPitch: 0,
        camY: 2.35,
        frameId: 1,
        footprints: [
          { x: -2.6, z: -3.2, radius: 0.32, depth: 0.14 },
          { x: -1.9, z: -2.5, radius: 0.32, depth: 0.14 },
          { x: -1.2, z: -1.9, radius: 0.34, depth: 0.13 },
        ],
        ripples: [
          { x: 1.5, z: 3.8, t0: 1.8, amp: 0.14 },
          { x: 4.2, z: 7.5, t0: 2.4, amp: 0.11 },
        ],
      };
      applyWorld(defWorld, seedLo, seedHi);
      preSteps=runCoast(warmupEnd,1);
      applyWorld(world, seedLo, seedHi);
    }
  } else if (plan === 2) {
    if (!ex.ss_beach_lat_restore_keyframe(target)) {
      const stepsTaken = ex.ss_v12_coast(3,0,NZ);
      return stepsTaken;
    }
    rewound = 1;

  }

  let curClock = ex.ss_beach_lat_clock() | 0;
  if (curClock >= target) {
    ex.ss_beach_lat_inject_due_now(0);
    if (!rewound) {
      runMasterParallelChunk(0, recMode);
      ex.ss_beach_lat_finish_dissip_sync(0, 0);
      return 0;
    }
    ex.ss_beach_lat_phase_rec_rows(0, NZ);
    ex.ss_beach_lat_finish_dissip_sync(0, rewound);
    return 0;
  }

  const stepsTaken=runCoast(target,0);
  ex.ss_beach_lat_finish_dissip_sync(preSteps + stepsTaken, rewound);
  if (ex.ss_beach_lat_should_save_keyframe()) {
    ex.ss_beach_lat_save_keyframe_now();
  }
  return preSteps + stepsTaken;
}

function readSelftestStruct(instEx, ok) {
  const ptr = instEx.ss_beach_selftest_out_ptr();
  const dv = new DataView(instEx.memory.buffer, ptr, 72);
  const u32 = (o) => dv.getUint32(o, true);
  const i32 = (o) => dv.getInt32(o, true);
  const cvol = Number((BigInt(i32(12)) << 32n) | BigInt(u32(8)));
  const pchk = ((BigInt(u32(32)) << 32n) | BigInt(u32(28))).toString();
  return {
    passed: Boolean(ok && u32(0) === 1),
    contactRev: u32(4) === 1,
    contactVolDelta: cvol,
    contactRewind: u32(16) === 1,
    probesOk: u32(20),
    probesTotal: u32(24),
    probeChecksum: pchk,
    geoOk: u32(36) === 1,
    bandParityOk: u32(40) === 1,
    pixelDigest: hex64(u32(44), u32(48)),
    latticeDigest: hex64(u32(52), u32(56)),
    particleArrayBytes: u32(60),
    footprintVolErr: dv.getFloat64(64, true),
    workingSlabBytes: instEx.ss_beach_working_slab_bytes() >>> 0,
  };
}

const handleMessage = async (ev) => {
  const msg = ev.data;
  if (!msg) return;

  if (msg.type === "init_helper") {
    try {
      wasmMod =
        msg.module instanceof WebAssembly.Module
          ? msg.module
          : await WebAssembly.compile(msg.wasmBytes);
      const inst = await openCoast(wasmMod,msg.region,msg.bandId || 0);
      ex = inst.exports;
      recOffsets = msg.recOffsets || [0, REC_BYTES];
      sharedRec = msg.sharedRec;
      haloSab = msg.syncAt ? msg.region.buffer : msg.haloSab;
      ctrl = new Int32Array(haloSab,msg.syncAt||0,32);
      arrival = msg.arrival;
      const bandId = msg.bandId === 2 ? 2 : 1;
      self.postMessage({ type: "helper_ready", bandId });
      runHelperLoop(bandId);
    } catch (err) {
      self.postMessage({ type: "error", error: String(err) });
    }
    return;
  }

  if (msg.type === "init") {
    try {
      wasmMod =
        msg.module instanceof WebAssembly.Module
          ? msg.module
          : await WebAssembly.compile(msg.wasmBytes);
      const inst = await openCoast(wasmMod,msg.region,msg.bandId || 0);
      ex = inst.exports;
      if(msg.banks){
        if(!ex.ss_coast_bind_keys(...msg.banks))throw Error("Shore storage overlaps the reader");
        resident=true;
      }
      ex.ss_beach_planes();
      recOffsets = msg.recOffsets || [0, REC_BYTES];
      sharedRec =
        typeof SharedArrayBuffer !== "undefined" && msg.sharedRec instanceof SharedArrayBuffer
          ? msg.sharedRec
          : null;
      haloSab =
        typeof SharedArrayBuffer !== "undefined" && msg.haloSab instanceof SharedArrayBuffer
          ? msg.haloSab
          : null;
      if(msg.syncAt && msg.region){
        haloSab=msg.region.buffer;
        issued=new Float64Array(haloSab,msg.syncAt+128,56);
        issuedKeep=new Float32Array(haloSab,msg.syncAt+576,MAX_FOOTPRINTS);
      }
      if (haloSab) {
        ctrl = new Int32Array(haloSab,msg.syncAt||0,32);
        helpersOnline = typeof msg.helpersOnline === "number" ? msg.helpersOnline | 0 : 0;
      }
      workingSlabBytes = ex.ss_beach_working_slab_bytes() >>> 0;
      ex.ss_beach_default_world();
      arrival = msg.arrival;
      self.postMessage({
        type: "ready",
        workingSlabBytes,
        recBytes: ex.ss_beach_rec_bytes() >>> 0,
      });
    } catch (err) {
      self.postMessage({ type: "error", error: String(err) });
    }
    return;
  }

  if (msg.type === "helpers_online") {
    helpersOnline = haloSab && sharedRec ? (msg.count | 0) : 0;
    return;
  }

  if (!ex) return;

  if (msg.type === "hold") {
    ex.ss_v12_hold(performance.now(),Number(msg.value));
    return;
  }
  if (msg.type === "sync") {
    const slot = msg.recSlot===0 || msg.recSlot===1 ? msg.recSlot : ((latGen+1)&1);
    if (sharedRec && !ex.ss_beach_write_view(recOffsets[slot]))
      throw Error("Invalid coast output slot");
    if (msg.reset) {
      keys.clear();prints.length=splashes.length=weather.length=turns.length=0;
      firstStep=arrivalWorld=null;lastWind=undefined;
      ex.ss_beach_lat_reset();
    }
    const target=Math.round(msg.world.timeS*120);
    // A cancelled successor can still occupy the producer. A change
    // in wind starts on the accepted lattice, never that successor.
    const dirty=record(msg,msg.fromStep ?? ex.ss_beach_lat_clock());
    reverseInputs(msg,target,dirty,0);
    if(msg.residentInputs) {
      const view=atClock(msg.world,target);
      msg.world.footprints=view.footprints;
      msg.world.ripples=view.ripples;
    }
    applyWorld(msg.world, msg.seedLo, msg.seedHi);
    let boundArrival=false;
    if (arrival) {
      if (!msg.reset && arrival.byteLength<=ex.ss_arrival_capacity()) {
        const start=resident?arrival.bank:ex.ss_beach_lat_w_ptr();
        if(!resident && arrival instanceof ArrayBuffer)
          new Uint8Array(ex.memory.buffer,start,arrival.byteLength).set(new Uint8Array(arrival));
        if (ex.ss_arrival_from_bank(start,arrival.byteLength) && ex.ss_arrival_open()) {
          boundArrival=true;
          // Cold rewind needs the decoded state. In the shared visit the
          // original already has its own address in the resident machine.
          if(!resident){
            const dest=ex.ss_arrival_ptr();
            const data=memU8().slice(dest,dest+ex.ss_arrival_size());
            keys.set(ex.ss_beach_lat_clock(),Promise.resolve({data}));
          }
        }
      }
      arrival=null;
    }
    const before=ex.ss_beach_lat_clock();
    // A late gesture belongs to the preceding physical date. Retract
    // the outstanding drift before applying it. The previous generation
    // stays published until the changed wave has crossed all three bands.
    const route=ex.ss_coast_route(target,dirty,firstStep??NaN);
    const [cut,crossing,shift,to]=new Float64Array(ex.memory.buffer,route,4);
    const direct=shift?ex.ss_coast_shift(to):0;
    if(issued)ctrl[CTRL_SHIFT]=direct;
    if(!direct && firstStep!==null && before>dirty && dirty>=firstStep && target>=firstStep) {
      // The finger may have landed while the previous wave was in flight.
      // Replay from the last unaffected state, never apply the edit late.
      // A live touch is usually just one wave step behind. Its preceding
      // resident key already owns the untouched prefix. Restore that
      // prefix directly, leaving the split at the new input to executeSync.
      if(cut<=ex.ss_beach_lat_rewind_min_clock() || !ex.ss_beach_lat_restore_keyframe(cut))
        await recallVisit(cut,msg.world,msg.seedLo,msg.seedHi);
    }
    // The hot key at arrival can already contain a visitor's first
    // impulse. Negative time must depart from the immutable, pre-input
    // arrival instead. On the way back, meet that boundary explicitly,
    // so a splash born there is applied before the next flux update.
    const rejoin=crossing && ex.ss_coast_rejoin();
    if(!rejoin && firstStep!==null && before>=firstStep && target<firstStep && (resident || keys.has(firstStep))){
      // Walk to the earliest applicable contact on the entering
      // side. The native edge removes same-date interventions.
      const incoming=arrivalWorld;
      // Continue from the exact live tide, including a two-step return,
      // only after testing every arrival field and active input.
      if(!crossing || !ex.ss_coast_depart())
        await recallVisit(firstStep,incoming,msg.seedLo,msg.seedHi);
      // On a cold return, strike the first user ripple at its actual
      // date even when there is no footprint or it left the visible window.
      let start=target;
      for(let j=incoming.footprints.length;j<prints.length;j++){
        const t=born(prints[j]);
        if(Number.isInteger(t)&&t<start)start=t;
      }
      for(let j=incoming.ripples.length;j<splashes.length;j++){
        const t=dropped(splashes[j]);
        if(Number.isInteger(t)&&t<start)start=t;
      }
      // A pristine interval with identical external inputs needs
      // only the final, published signed evaluation.
      const same=(a,b,keys)=>a.length===b.length &&
        a.every((f,i)=>keys.every(k=>f[k]===b[i][k]));
      if(start!==target || !same(incoming.footprints,msg.world.footprints,["x","z","radius","depth"]) ||
          !same(incoming.ripples,msg.world.ripples,["x","z","t0","amp"])){
        const base={...incoming,timeS:start/120};
        applyWorld(base,msg.seedLo,msg.seedHi);
        syncSegment(base,msg.seedLo,msg.seedHi);
        if(start<target){
          const input=atClock(msg.world,start);
          applyWorld(input,msg.seedLo,msg.seedHi);
          syncSegment(input,msg.seedLo,msg.seedHi);
        }
      }
      applyWorld(msg.world,msg.seedLo,msg.seedHi);
    }else if(rejoin){
      applyWorld(atClock(msg.world,firstStep-1),msg.seedLo,msg.seedHi);
      reverseInputs(msg,target,dirty,1);
      applyWorld(msg.world,msg.seedLo,msg.seedHi);
    }else if(firstStep!==null && before<firstStep && target>firstStep){
      const edge={...msg.world,timeS:firstStep/120,
        ripples:msg.world.ripples.filter(r=>Math.round(r.t0*120)<=firstStep),
        footprints:activeSand(firstStep)};
      applyWorld(edge,msg.seedLo,msg.seedHi);
      executeSync(edge,msg.seedLo,msg.seedHi);
      applyWorld(msg.world,msg.seedLo,msg.seedHi);
    }else if(!direct && firstStep!==null && target<=ex.ss_beach_lat_rewind_min_clock() &&
        !ex.ss_beach_lat_in_reversible_core() && ex.ss_beach_lat_rewind_min_clock()>firstStep){
      await recallVisit(target,msg.world,msg.seedLo,msg.seedHi);
    }
    const skipDigest = Boolean(msg.skipDigest);
    const stepsTaken = executeSync(msg.world, msg.seedLo, msg.seedHi);
    const reached=ex.ss_beach_lat_clock();
    if(firstStep===null){
      // Bind one native arrival. Every other time is an evaluation of
      // the same input tree. No periodic worker-side copies or gzip jobs.
      if(resident && (!boundArrival || reached!==630))ex.ss_arrival_store();
      firstStep=reached;
      arrivalWorld=msg.world;
    }
    if(!resident && reached>=firstStep && (!keys.size || reached-Math.max(...keys.keys())>=480))saveVisit(reached);
    publishRec("state", msg.reqId, true, stepsTaken, skipDigest, slot);
    return;
  }

  if (msg.type === "selftest") {
    try {
      let result;
      if (msg.parity && wasmMod) {
        const fresh = await openCoast(wasmMod);
        const fex = fresh.exports;
        const ok = fex.ss_beach_parity_selftest();
        result = readSelftestStruct(fex, ok);
      } else {
        const ok = ex.ss_beach_run_live_selftest();
        result = readSelftestStruct(ex, ok);
      }
      self.postMessage({ type: "selftest_result", reqId: msg.reqId | 0, result });
    } catch (err) {
      self.postMessage({ type: "selftest_result", reqId: msg.reqId | 0, error: String(err) });
    }
  }
};

// The outer site reuses one memory for its current child. No future write
// can reach that memory after this worker acknowledges its retirement.
let inProgress=0,retiring=false;
function retired(){
  if(retiring && !inProgress)self.postMessage({type:"retired"});
}
self.onmessage=async ev=>{
  if(retiring)return;
  if(ev.data?.type==="retire"){retiring=true;retired();return;}
  ++inProgress;
  try{await handleMessage(ev);}
  finally{--inProgress;retired();}
};
