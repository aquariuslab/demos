// public/space/softspace-brot-worker.js
// Parallel native softspace WASM-SIMD128 fractal worker lane.
// Supports:
//   1. Escape-time striped rendering with zero-copy SharedArrayBuffer (`sharedRgba`)
//      and recyclable transferable ArrayBuffer ring fallback + dirtyMask/sceneGen skipping.
//   2. Parallel 3-band unbiased Metropolis-Hastings Nebulabrot/Buddhabrot accumulation
//      and parallel strip-local Beer-Lambert/AgX filmic tone mapping.

const DIRTY_UNIFORMS = 1;
const DIRTY_REF_BLA  = 2;
const DIRTY_ALL      = 3;
const MAX_RECYCLED_BUFFERS = 4;

let wasmExports = null;
let laneId = 0;
let attached = false;
let frame = null;
let lastPreparedGen = -1;
let lastPreparedW = 0;
let lastPreparedH = 0;
const recycledBuffers = [];

// Metropolis band state on this worker lane
let metroW = 0;
let metroH = 0;
let metroGeo = null;

function stashRecycledBuffer(buf) {
  if (!(buf instanceof ArrayBuffer) || buf.byteLength <= 0) return;
  if (recycledBuffers.length >= MAX_RECYCLED_BUFFERS) {
    let minIdx = 0;
    for (let i = 1; i < recycledBuffers.length; i++) {
      if (recycledBuffers[i].byteLength < recycledBuffers[minIdx].byteLength) minIdx = i;
    }
    if (recycledBuffers[minIdx].byteLength >= buf.byteLength) return;
    recycledBuffers[minIdx] = buf;
    return;
  }
  recycledBuffers.push(buf);
}

function acquireStripBuffer(stripBytes) {
  let bestIdx = -1;
  let bestLen = Infinity;
  for (let i = 0; i < recycledBuffers.length; i++) {
    const len = recycledBuffers[i].byteLength;
    if (len >= stripBytes && len < bestLen) {
      bestIdx = i;
      bestLen = len;
    }
  }
  if (bestIdx >= 0) {
    const buf = recycledBuffers[bestIdx];
    recycledBuffers.splice(bestIdx, 1);
    return buf;
  }
  return new ArrayBuffer(stripBytes);
}

function loadEscapeInputs(ex, msg, reserveBytes) {
  const rgbaPtr = ex.ss_brot_rgba_ptr(Math.max(64, attached ? Math.min(4*65536,reserveBytes) : reserveBytes));
  if (!rgbaPtr) return false;
  const dirtyMask = typeof msg.dirtyMask === 'number' ? msg.dirtyMask : DIRTY_ALL;

  if ((dirtyMask & DIRTY_UNIFORMS) !== 0 && msg.uniforms) {
    new Float64Array(ex.memory.buffer, ex.ss_brot_uniforms_ptr(), 64).set(msg.uniforms);
  }
  if ((dirtyMask & DIRTY_REF_BLA) !== 0) {
    if (msg.refOrbit && msg.refOrbit.length > 0) {
      new Float64Array(ex.memory.buffer, ex.ss_brot_ref_orbit_ptr(), msg.refOrbit.length).set(msg.refOrbit);
    }
    if (msg.blaBytes && msg.blaBytes.byteLength > 0) {
      new Uint8Array(ex.memory.buffer, ex.ss_brot_bla_ptr(), msg.blaBytes.byteLength).set(msg.blaBytes);
    }
    if (msg.pagedMeta && typeof ex.ss_brot_sync_paged_meta === 'function') {
      const pm = msg.pagedMeta;
      ex.ss_brot_sync_paged_meta(pm.totalLen | 0, pm.dynPage | 0, pm.tailPage | 0, pm.pageBlaCnt | 0, pm.blaMode | 0);
    }
  }
  return true;
}

function renderEscapeBand(ex, width, y0, y1, sharedRgba) {
  const rows = Math.max(0, y1 - y0);
  const stripBytes = width * rows * 4;
  if (stripBytes <= 0) return null;
  const rgbaPtr = ex.ss_brot_rgba_ptr(stripBytes);
  if (!rgbaPtr) return null;

  const t0 = performance.now();
  const lit = ex.ss_brot_render_rows(y0, y1, rgbaPtr) >>> 0;
  const rebases = ex.ss_brot_last_glitch_rebases() >>> 0;
  const renderMs = performance.now() - t0;
  const src = new Uint8Array(ex.memory.buffer, rgbaPtr, stripBytes);

  if (sharedRgba && y1 * width * 4 <= sharedRgba.byteLength) {
    new Uint8Array(sharedRgba, y0 * width * 4, stripBytes).set(src);
    return { lit, rebases, renderMs, shared: true, byteLength: stripBytes, buffer: null };
  }
  const outBuf = acquireStripBuffer(stripBytes);
  new Uint8Array(outBuf, 0, stripBytes).set(src);
  return { lit, rebases, renderMs, shared: false, byteLength: stripBytes, buffer: outBuf };
}

function renderTonemapBand(ex, width, height, y0, y1, sharedPlanar, sharedRgba) {
  const rows = Math.max(0, y1 - y0);
  const stripBytes = width * rows * 4;
  if (stripBytes <= 0 || !sharedPlanar) return null;

  const srcY0 = Math.max(0, y0 - 2);
  const srcY1 = Math.min(height, y1 + 2);
  const srcRows = srcY1 - srcY0;
  const planeFloats = width * srcRows;
  const tmPtr = ex.ss_brot_tonemap_slab_ptr(planeFloats * 3);
  const rgbaPtr = ex.ss_brot_rgba_ptr(stripBytes);
  if (!tmPtr || !rgbaPtr) return null;

  const fullPlane = width * height;
  const srcAll = new Float32Array(sharedPlanar);
  const dstTm = new Float32Array(ex.memory.buffer, tmPtr, planeFloats * 3);
  const rowOff = srcY0 * width;

  dstTm.set(srcAll.subarray(rowOff, rowOff + planeFloats), 0);
  dstTm.set(srcAll.subarray(fullPlane + rowOff, fullPlane + rowOff + planeFloats), planeFloats);
  dstTm.set(srcAll.subarray(fullPlane * 2 + rowOff, fullPlane * 2 + rowOff + planeFloats), planeFloats * 2);

  const t0 = performance.now();
  const lit = ex.ss_brot_metro_tonemap_strip(y0, y1, srcY0, srcRows, rgbaPtr) >>> 0;
  const renderMs = performance.now() - t0;
  const srcBytes = new Uint8Array(ex.memory.buffer, rgbaPtr, stripBytes);

  if (sharedRgba && y1 * width * 4 <= sharedRgba.byteLength) {
    new Uint8Array(sharedRgba, y0 * width * 4, stripBytes).set(srcBytes);
    return { lit, renderMs, shared: true, byteLength: stripBytes, buffer: null };
  }
  const outBuf = acquireStripBuffer(stripBytes);
  new Uint8Array(outBuf, 0, stripBytes).set(srcBytes);
  return { lit, renderMs, shared: false, byteLength: stripBytes, buffer: outBuf };
}

self.onmessage = async (ev) => {
  const msg = ev.data;
  if (!msg) return;

  if (msg.recycleBuffer) {
    stashRecycledBuffer(msg.recycleBuffer);
  }

  if (msg.type === 'init') {
    laneId = msg.workerId | 0;
    lastPreparedGen = -1;
    lastPreparedW = 0;
    lastPreparedH = 0;
    recycledBuffers.length = 0;
    try {
      const mod = msg.module instanceof WebAssembly.Module
        ? msg.module
        : await WebAssembly.compile(msg.wasmBytes);
      attached = !!msg.memory;
      if(attached){
        // No data or stack stores in the owner until this lane is bound.
        const ex = new WebAssembly.Instance(mod,{env:{memory:msg.memory}}).exports;
        ex.__stack_pointer.value = msg.bank + (10*laneId+1)*65536;
        const bytes=ex.br_lane_bind(laneId);
        if(!bytes || bytes>9*65536) throw Error("Lane layout");
        wasmExports = ex;
      }else{
        wasmExports = new WebAssembly.Instance(mod,{}).exports;
      }
      self.postMessage({ type: 'ready', workerId: laneId });
    } catch (err) {
      self.postMessage({ type: 'error', workerId: laneId, error: String(err) });
    }
    return;
  }

  if(msg.type === 'retire'){
    self.postMessage({type:'retired',workerId:laneId});
    self.close();
    return;
  }
  const ex = wasmExports;
  if (!ex) return;
  if(msg.type === 'fold'){
    const reply={type:'folded',workerId:laneId,session:msg.session,id:msg.id};
    try{
      if(!attached)throw Error("Detached");
      const u=new Float64Array(ex.memory.buffer,ex.ss_brot_uniforms_ptr(),64);
      if(msg.uniforms)u.set(msg.uniforms);
      if(msg.op==='open'){
        if(msg.filamentSheets && msg.filamentSheets.length > 0){
          new Float64Array(ex.memory.buffer, ex.ss_brot_ref_orbit_ptr(), msg.filamentSheets.length).set(msg.filamentSheets);
        }
        lastPreparedGen=-1;
        frame=null;
      }else if(msg.op==='plan'){
        reply.orbits=ex.br_pair_plan(msg.open)>>>0;
      }else if(msg.op==='sample'){
        reply.orbits=ex.br_pair_sample(msg.band,msg.step,msg.ptr)>>>0;
      }else if(msg.op==='advance'){
        u[23]=msg.band;
        u[24]=msg.minIter;
        u[25]=msg.maxIter;
        if(!(msg.phase?ex.br_pair_field(msg.slot,msg.phase):ex.br_lane_field(msg.slot,msg.start,msg.count,msg.step)))throw Error("Density window");
        reply.orbits=ex.ss_brot_metro_accumulate(msg.band,msg.proposals,msg.lo,msg.hi)>>>0;
        // at most 52,000 proposals plus 64 × 12 burn-in steps.
        reply.accepted=(ex.ss_brot_metro_last_accepted()|(u[27]<<16))>>>0;
        reply.sparse=!!ex.br_sparse_slot();
      }else if(msg.op==='light'){
        if(msg.sparse){
          if((ex.br_sparse_tone(msg.y,msg.end)>>>0)===0xffffffff)throw Error("Incomplete optical field");
        }else if(msg.paired)ex.br_pair_tone(msg.y,msg.end);
        else ex.br_lane_tone(msg.from,msg.height,msg.y,msg.end);
        reply.ptr=ex.ss_brot_rgba_ptr((msg.end-msg.y)*u[2]*4);
        if(!reply.ptr)throw Error("Strip window");
      }else throw Error("Unknown operation");
    }catch(err){reply.error=String(err)}
    self.postMessage(reply);
    return;
  }
  if (msg.type === 'frame') {
    const width = msg.width | 0;
    const height = msg.height | 0;
    const maxBandRows = Math.max(1, (msg.maxBandRows | 0) || height);
    if (width <= 0 || height <= 0 || !loadEscapeInputs(ex, msg, width * maxBandRows * 4)) {
      frame = null;
      self.postMessage({ type: 'prepared', frameId: msg.frameId, workerId: laneId, error: 'reserve' });
      return;
    }
    const sceneGen = typeof msg.sceneGen === 'number' ? msg.sceneGen : -1;
    const skipPrepare =
      sceneGen >= 0 &&
      sceneGen === lastPreparedGen &&
      width === lastPreparedW &&
      height === lastPreparedH;
    if (!skipPrepare) {
      ex.ss_brot_prepare_scene();
      lastPreparedGen = sceneGen;
      lastPreparedW = width;
      lastPreparedH = height;
    }
    const sharedRgba =
      typeof SharedArrayBuffer !== 'undefined' && msg.sharedRgba instanceof SharedArrayBuffer
        ? msg.sharedRgba
        : null;
    frame = { mode: 'escape', frameId: msg.frameId, width, height, sharedRgba, sharedPlanar: null };
    self.postMessage({ type: 'prepared', frameId: msg.frameId, workerId: laneId, prepareSkipped: skipPrepare });
    return;
  }

  if (msg.type === 'band') {
    const y0 = msg.y0 | 0;
    const y1 = msg.y1 | 0;
    if (!frame || frame.frameId !== msg.frameId) {
      self.postMessage({ type: 'strip', frameId: msg.frameId, workerId: laneId, y0, y1, stale: true });
      return;
    }
    if(attached && frame.mode==='escape'){
      const ptr=ex.ss_brot_rgba_ptr(frame.width*(y1-y0)*4);
      if(!ptr){self.postMessage({type:'error',error:'strip extent',workerId:laneId});return}
      const lit=ex.ss_brot_render_rows(y0,y1,ptr)>>>0;
      const rebases=ex.ss_brot_last_glitch_rebases()>>>0;
      // No following band may overwrite this address until its reader
      // acknowledges this one by asking for the next.
      self.postMessage({type:'strip',frameId:msg.frameId,workerId:laneId,y0,y1,ptr,lit,rebases});
      return;
    }
    const strip =
      frame.mode === 'tonemap'
        ? renderTonemapBand(ex, frame.width, frame.height, y0, y1, frame.sharedPlanar, frame.sharedRgba)
        : renderEscapeBand(ex, frame.width, y0, y1, frame.sharedRgba);

    if (!strip) {
      self.postMessage({ type: 'strip', frameId: msg.frameId, workerId: laneId, y0, y1, stale: true });
      return;
    }
    if (strip.shared) {
      self.postMessage({
        type: 'strip',
        frameId: msg.frameId,
        workerId: laneId,
        y0,
        y1,
        width: frame.width,
        lit: strip.lit,
        rebases: strip.rebases || 0,
        renderMs: strip.renderMs,
        shared: true,
        byteLength: strip.byteLength,
      });
      return;
    }
    self.postMessage(
      {
        type: 'strip',
        frameId: msg.frameId,
        workerId: laneId,
        y0,
        y1,
        width: frame.width,
        lit: strip.lit,
        rebases: strip.rebases || 0,
        renderMs: strip.renderMs,
        byteLength: strip.byteLength,
        buffer: strip.buffer,
      },
      [strip.buffer]
    );
    return;
  }

  // Metropolis-Hastings band setup & clear
  if (msg.type === 'metro_reset') {
    metroW = msg.width | 0;
    metroH = msg.height | 0;
    if (msg.uniforms) {
      new Float64Array(ex.memory.buffer, ex.ss_brot_uniforms_ptr(), 64).set(msg.uniforms);
      metroGeo = {
        width: msg.uniforms[2],
        height: msg.uniforms[3],
        centerRe: msg.uniforms[4],
        centerIm: msg.uniforms[5],
        pscaleMant: msg.uniforms[15],
        pscaleExp: msg.uniforms[16],
      };
    }
    if (msg.filamentSheets && msg.filamentSheets.length > 0) {
      new Float64Array(ex.memory.buffer, ex.ss_brot_ref_orbit_ptr(), msg.filamentSheets.length).set(msg.filamentSheets);
    }
    ex.ss_brot_metro_clear((metroW * metroH) >>> 0);
    self.postMessage({ type: 'metro_reset_done', sessionId: msg.sessionId, workerId: laneId });
    return;
  }

  // Metropolis-Hastings accumulation batch
  if (msg.type === 'metro_batch') {
    const band = msg.band | 0;
    // Restore only geometry + band uniform slots (disjoint from tonemap_frame's palette/exposure/norm slots)
    const u = new Float64Array(ex.memory.buffer, ex.ss_brot_uniforms_ptr(), 64);
    if (metroGeo) {
      u[2] = metroGeo.width;
      u[3] = metroGeo.height;
      u[4] = metroGeo.centerRe;
      u[5] = metroGeo.centerIm;
      u[15] = metroGeo.pscaleMant;
      u[16] = metroGeo.pscaleExp;
    }
    u[23] = band;
    if (typeof msg.minIter === 'number') u[24] = msg.minIter;
    if (typeof msg.maxIter === 'number') u[25] = msg.maxIter;
    if (msg.clearFirst) {
      ex.ss_brot_metro_clear((metroW * metroH) >>> 0);
    }
    const proposals = msg.proposals >>> 0;
    const seedLo = msg.seedLo >>> 0;
    const seedHi = msg.seedHi >>> 0;
    const t0 = performance.now();
    const orbits = ex.ss_brot_metro_accumulate(band, proposals, seedLo, seedHi) >>> 0;
    const accepted = ex.ss_brot_metro_last_accepted() >>> 0;
    const batchMs = performance.now() - t0;

    const laneSlot = msg.laneSlot | 0;
    const reply = {type:'metro_batch_done',sessionId:msg.sessionId,batchId:msg.batchId,
      workerId:laneId,laneSlot,band,orbits,accepted,proposals,batchMs};
    // No reduction can read this wave. Its complete cumulative state
    // remains in the machine for the next proposal, including phase two.
    if (msg.publishDensity === false) {
      self.postMessage(reply);
      return;
    }
    const count = metroW * metroH;
    const at = ex.ss_brot_density_ptr(count >>> 0);
    if (!at) {
      self.postMessage({type:'error',workerId:laneId,error:'density allocation'});
      return;
    }
    const source = new Float32Array(ex.memory.buffer,at,count);
    if (typeof SharedArrayBuffer !== 'undefined' && source.buffer instanceof SharedArrayBuffer) {
      // The parent reduces synchronously before releasing any writer.
      self.postMessage({...reply,shared:true,density:source});
    } else if (typeof SharedArrayBuffer !== 'undefined' && msg.sharedLaneDensity instanceof SharedArrayBuffer) {
      // Standalone older hosts supply their own receiving plane.
      new Float32Array(msg.sharedLaneDensity,laneSlot*count*4,count).set(source);
      self.postMessage({...reply,shared:true});
    } else {
      const copy = source.slice();
      self.postMessage({...reply,shared:false,densityBuffer:copy.buffer},[copy.buffer]);
    }
    return;
  }

  // Metropolis parallel strip tone mapping setup
  if (msg.type === 'tonemap_frame') {
    const width = msg.width | 0;
    const height = msg.height | 0;
    if (msg.uniforms) {
      new Float64Array(ex.memory.buffer, ex.ss_brot_uniforms_ptr(), 64).set(msg.uniforms);
    }
    const sharedRgba =
      typeof SharedArrayBuffer !== 'undefined' && msg.sharedRgba instanceof SharedArrayBuffer
        ? msg.sharedRgba
        : null;
    const sharedPlanar =
      typeof SharedArrayBuffer !== 'undefined' && msg.sharedPlanar instanceof SharedArrayBuffer
        ? msg.sharedPlanar
        : msg.planarBuffer || null;
    frame = { mode: 'tonemap', frameId: msg.frameId, width, height, sharedRgba, sharedPlanar };
    self.postMessage({ type: 'prepared', frameId: msg.frameId, workerId: laneId });
  }
};
