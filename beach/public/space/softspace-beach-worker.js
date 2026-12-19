// public/space/softspace-beach-worker.js
// Parallel WASM-SIMD128 coastal optics lane worker. Zero external libraries, zero GPU offload.
// Reads the authoritative 512x256 contact lattice float record slab from ping-pong SharedArrayBuffer
// (or transferable fallback), renders strictly lane-count-independent row bands (with 1-row AA halo),
// and writes RGBA8 strips directly into sharedRgba (or recyclable transferable ArrayBuffer ring).

const MAX_FOOTPRINTS = 128;
const MAX_RIPPLES = 64;
const REC_BYTES = 512 * 256 * 8 * 4;
const MAX_RECYCLED_BUFFERS = 4;

let ex = null;
let laneId = 0;
let sharedRec = null;
let recOffsets;
let frame = null;
let lastLatGen = -1;
let lastSceneGen = -1;
let lastPreparedW = 0;
let lastPreparedH = 0;
const recycledBuffers = [];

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

function loadWorld(world, seedLo, seedHi, fpKeep) {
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
    ex.ss_beach_set_ripple(i, r.x, r.z, r.t0, r.amp);
  }
  ex.ss_beach_set_seed(seedLo >>> 0, seedHi >>> 0);
  if (fpKeep && fpKeep.length >= MAX_FOOTPRINTS) {
    new Float32Array(ex.memory.buffer, ex.ss_beach_fp_keep_ptr(), MAX_FOOTPRINTS).set(fpKeep.subarray(0, MAX_FOOTPRINTS));
  }
}

self.onmessage = async (ev) => {
  const msg = ev.data;
  if (!msg) return;

  if (msg.recycleBuffer) {
    stashRecycledBuffer(msg.recycleBuffer);
  }

  if (msg.type === "init") {
    laneId = msg.workerId | 0;
    lastLatGen = -1;
    lastSceneGen = -1;
    lastPreparedW = 0;
    lastPreparedH = 0;
    recycledBuffers.length = 0;
    try {
      const mod =
        msg.module instanceof WebAssembly.Module
          ? msg.module
          : await WebAssembly.compile(msg.wasmBytes);
      const inst = await (typeof openCoast === "function" ? openCoast(mod) : WebAssembly.instantiate(mod, {}));
      ex = inst.exports;
      ex.ss_beach_planes();
      recOffsets = msg.recOffsets || [0, REC_BYTES];
      sharedRec =
        typeof SharedArrayBuffer !== "undefined" && msg.sharedRec instanceof SharedArrayBuffer
          ? msg.sharedRec
          : null;
      self.postMessage({ type: "ready", workerId: laneId });
    } catch (err) {
      self.postMessage({ type: "error", workerId: laneId, error: String(err) });
    }
    return;
  }

  if (!ex) return;

  if (msg.type === "frame") {
    const width = msg.width | 0;
    const height = msg.height | 0;
    if (width <= 0 || height <= 0) {
      frame = null;
      return;
    }

    const latGen = msg.latGen | 0;
    const latChanged = latGen !== lastLatGen;
    if (latChanged && latGen > 0) {
      const recPtr = ex.ss_beach_rec_ptr();
      const dst = new Uint8Array(ex.memory.buffer, recPtr, REC_BYTES);
      if (sharedRec && sharedRec.byteLength >= REC_BYTES * 2) {
        const slot = (msg.recSlot | 0) & 1;
        dst.set(new Uint8Array(sharedRec, recOffsets[slot], REC_BYTES));
      } else if (msg.recCopy && msg.recCopy.byteLength === REC_BYTES) {
        dst.set(new Uint8Array(msg.recCopy));
      }
      ex.ss_beach_lat_sync_view(msg.x0, msg.z0);
      lastLatGen = latGen;
    }

    const sceneGen = msg.sceneGen | 0;
    const needPrepare =
      latChanged ||
      sceneGen !== lastSceneGen ||
      width !== lastPreparedW ||
      height !== lastPreparedH;

    if (needPrepare) {
      loadWorld(msg.world, msg.seedLo, msg.seedHi, msg.fpKeep);
      ex.ss_beach_prepare_frame(msg.fullW??width,msg.fullH??height);
      lastSceneGen = sceneGen;
      lastPreparedW = width;
      lastPreparedH = height;
    }

    const sharedRgba =
      typeof SharedArrayBuffer !== "undefined" && msg.sharedRgba instanceof SharedArrayBuffer
        ? msg.sharedRgba
        : null;
    frame = {
      frameId: msg.frameId | 0,
      width,
      height,
      originX:msg.originX??0,originY:msg.originY??0,period:msg.period??0,
      aaEnable: msg.aaEnable ? 1 : 0,
      sharedRgba,
    };
    return;
  }

  if (msg.type === "band") {
    const y0 = msg.y0 | 0;
    const y1 = msg.y1 | 0;
    if (!frame || frame.frameId !== (msg.frameId | 0)) {
      self.postMessage({ type: "strip", frameId: msg.frameId, workerId: laneId, y0, y1, stale: true });
      return;
    }

    const rows = Math.max(0, y1 - y0);
    const stripBytes = frame.width * rows * 4;
    if (stripBytes <= 0) {
      self.postMessage({ type: "strip", frameId: msg.frameId, workerId: laneId, y0, y1, width: frame.width, shared: true, byteLength: 0 });
      return;
    }

    ex.ss_beach_render_window(y0,y1,frame.aaEnable,frame.originX,frame.originY,
                              frame.width,frame.height,frame.period);
    const rgbaPtr = ex.ss_beach_rgba_ptr(stripBytes);
    const src = new Uint8Array(ex.memory.buffer, rgbaPtr, stripBytes);

    if (frame.sharedRgba && y1 * frame.width * 4 <= frame.sharedRgba.byteLength) {
      new Uint8Array(frame.sharedRgba, y0 * frame.width * 4, stripBytes).set(src);
      self.postMessage({
        type: "strip",
        frameId: frame.frameId,
        workerId: laneId,
        y0,
        y1,
        width: frame.width,
        shared: true,
        byteLength: stripBytes,
      });
      return;
    }

    const outBuf = acquireStripBuffer(stripBytes);
    new Uint8Array(outBuf, 0, stripBytes).set(src);
    self.postMessage(
      {
        type: "strip",
        frameId: frame.frameId,
        workerId: laneId,
        y0,
        y1,
        width: frame.width,
        shared: false,
        byteLength: stripBytes,
        buffer: outBuf,
      },
      [outBuf],
    );
  }
};
