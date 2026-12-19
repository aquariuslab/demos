// public/space/softspace-vessel12-worker.js
// Pure-CPU freestanding softspace_vessel12.wasm optical worker (zero GPU, zero imports, 1 band/lane).
let ex = null;
let laneId = 0;

self.onmessage = async (ev) => {
  const m = ev.data;
  if (!m) return;
  if (m.type === "init") {
    laneId = m.workerId | 0;
    try {
      const mod = m.module instanceof WebAssembly.Module
        ? m.module
        : await WebAssembly.compile(m.wasmBytes);
      const inst = await (typeof openCoast === "function" ? openCoast(mod) : WebAssembly.instantiate(mod, {}));
      ex = inst.exports;
      ex.ss_v12_init();
      self.postMessage({ type: "ready", workerId: laneId });
    } catch (err) {
      self.postMessage({ type: "error", workerId: laneId, error: String(err) });
    }
    return;
  }
  if (m.type === "render" && ex) {
    new Float64Array(ex.memory.buffer, ex.ss_v12_lens_ptr(), 41).set(m.lens);
    ex.ss_v12_observe();
    const w = m.width | 0;
    const h = m.height | 0;
    const y0 = m.y0 | 0;
    const y1 = m.y1 | 0;
    const bytes = w * (y1-y0) * 4;
    const shared = !!m.sharedRgba;
    const out = shared ? new Uint8Array(m.sharedRgba, y0*w*4, bytes) : new Uint8Array(bytes);
    const rows = Math.max(1, Math.floor(1048576 / w));
    let lit = 0;
    for (let y = y0; y < y1; y += rows) {
      const end = Math.min(y1,y+rows);
      lit += ex.ss_v12_render_band(w,h,y,end,m.yaw,m.pitch,m.dist,m.focusRing|0) >>> 0;
      out.set(new Uint8Array(ex.memory.buffer,ex.ss_v12_rgba_ptr(),w*(end-y)*4),(y-y0)*w*4);
    }
    const packet = {type:"band", frameId:m.frameId, workerId:laneId,y0,y1,lit,shared};
    if (shared) self.postMessage(packet);
    else self.postMessage({...packet,buffer:out.buffer},[out.buffer]);
  }
};
