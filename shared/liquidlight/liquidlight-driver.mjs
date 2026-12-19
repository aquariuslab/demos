// liquidlight-driver.mjs: universal display driver for the liquidlight observer lattice.
//
// Zero dependencies, one ESM module. It binds wasm/liquidlight_core.wasm (0 imports) to one display surface
// under the presentation contract of draft-lmtlssss-liquidlight-00, Section 9:
//
//   1. one observer per device pixel: the surface, the drawing buffer and the lattice have the same W x H;
//   2. at most one present per display opportunity, and every write to display memory happens inside the
//      frame callback (input, timers, worker replies and resize notifications only record state and request
//      a frame);
//   3. one protocol run per frame: world step, wake resolution, observation, seal commit, one dirty-rectangle
//      write (a frame with zero active observers writes nothing);
//   4. demand-driven cadence: a surface at rest requests no display opportunities;
//   5. full edge-to-edge camera plane with the visible device-pixel rectangle tracked separately;
//   6. deferred resize; 7. persistence of the sealed linear memory.
//
// The module runs unchanged in a browser and in node (tests inject the environment).

export const LIQUIDLIGHT_DRIVER = Object.freeze({ name: 'liquidlight-driver', revision: '00', stepBudget: 12 });

// CSS for a full camera plane behind floating or translucent browser chrome. The page also needs
// <meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">.
export const LIQUIDLIGHT_SURFACE_CSS = 'position:fixed;inset:0;width:100vw;height:100vh;height:100lvh;display:block;touch-action:none';

const LL_CFG_FRAMEBUFFER = 1;
const PAGE = 65536;

/** Thin binding of the freestanding core. One instance holds one lattice. */
export class LiquidLightCore {
  #x; #memory; #cfgPtr = 0; #arenaPtr = 0; #arenaBytes = 0;
  width = 0; height = 0; ready = false;

  static async instantiate(source) {
    let bytes = source;
    if (typeof source === 'string' || (typeof URL !== 'undefined' && source instanceof URL)) {
      bytes = new Uint8Array(await (await fetch(source)).arrayBuffer());
    }
    let module, instance;
    if (bytes instanceof WebAssembly.Module) {
      module = bytes;
      const imports = WebAssembly.Module.imports(module);
      if (imports.length !== 0) throw new Error(`liquidlight core must have 0 imports, found ${imports.length}`);
      instance = await WebAssembly.instantiate(module, {});
    } else {
      const raw = bytes instanceof ArrayBuffer ? new Uint8Array(bytes) : bytes;
      const res = await WebAssembly.instantiate(raw, {});
      module = res.module;
      instance = res.instance;
      const imports = WebAssembly.Module.imports(module);
      if (imports.length !== 0) throw new Error(`liquidlight core must have 0 imports, found ${imports.length}`);
    }
    return new LiquidLightCore(instance, module);
  }

  constructor(instance, module) {
    this.#x = instance.exports;
    this.#memory = instance.exports.memory;
    this.module = module;
    this.#cfgPtr = (this.#x.__heap_base.value + 15) & ~15;
    this.#arenaPtr = this.#cfgPtr + 64;
  }

  get exports() { return this.#x; }
  get memory() { return this.#memory; }

  #ensure(bytes) {
    const have = this.#memory.buffer.byteLength;
    if (have < bytes) this.#memory.grow(Math.ceil((bytes - have) / PAGE));
  }

  /** Creates the lattice for a W x H device-pixel surface. Every record starts as vacuum. */
  init(width, height, { cellShift = 4, plateBits = 10, maxEntities = 4096, ringBytes = 8 << 20, framebuffer = true, sealKey = [0n, 0n] } = {}) {
    this.#ensure(this.#arenaPtr);
    let dv = new DataView(this.#memory.buffer);
    const c = this.#cfgPtr;
    dv.setUint32(c, width, true); dv.setUint32(c + 4, height, true); dv.setUint32(c + 8, cellShift, true);
    dv.setUint32(c + 12, plateBits, true); dv.setUint32(c + 16, maxEntities, true); dv.setUint32(c + 20, ringBytes, true);
    dv.setUint32(c + 24, framebuffer ? LL_CFG_FRAMEBUFFER : 0, true); dv.setUint32(c + 28, 0, true);
    dv.setBigUint64(c + 32, BigInt.asUintN(64, sealKey[0]), true); dv.setBigUint64(c + 40, BigInt.asUintN(64, sealKey[1]), true);
    const bytes = Number(this.#x.ll_arena_bytes(c));
    if (!bytes) throw new Error(`liquidlight: lattice ${width}x${height} is outside the supported range`);
    this.#ensure(this.#arenaPtr + bytes);
    if (this.#x.ll_init(this.#arenaPtr, BigInt(bytes), c) !== 0) throw new Error('liquidlight: ll_init failed');
    this.#arenaBytes = bytes; this.width = width; this.height = height; this.ready = true;
    return this;
  }

  // Layer 1 feed (adapters)
  /** kind: 0 shard, 1 droplet, 2 emitter. Position in Q8 device pixels (X right, Y up, Z away); radius in Q4. */
  addEntity(kind, material, x, y, z, radiusQ4, tiltPhase = 0, azimuthPhase = 0) {
    return this.#x.ll_entity_add(kind, material, x | 0, y | 0, z | 0, radiusQ4 >>> 0, tiltPhase >>> 0, azimuthPhase >>> 0);
  }
  launch(id, vx, vy, vz, omega = 0) { return this.#x.ll_entity_launch(id, vx | 0, vy | 0, vz | 0, omega >>> 0); }
  /**
   * Exact additive deposit into fine cell (cu, cv, slab). sign is +1 or -1; remove exactly what was added.
   * The core logs the deposit as a boundary event and a rewind removes it. Returns -3, with the state unchanged,
   * when the event log (4,096 events between anchors) is full.
   */
  depositCell(cu, cv, slab, material, areaQ8, nu = 0, nv = 0, sign = 1) {
    return this.#x.ll_deposit_cell(cu, cv, slab, material, areaQ8 >>> 0, nu | 0, nv | 0, sign);
  }
  /**
   * The same deposit for a world that keeps its own history: no event is logged, so the count is unbounded.
   * Before a rewind the caller applies the opposite exchange for every exchange made after the target state.
   */
  exchangeCell(cu, cv, slab, material, areaQ8, nu = 0, nv = 0, sign = 1) {
    return this.#x.ll_exchange_cell(cu, cv, slab, material, areaQ8 >>> 0, nu | 0, nv | 0, sign);
  }
  /** material: { tau:[r,g,b], eta, sigma, var, lens, le:[r,g,b], shadow:[r,g,b], focus } with byte fields. */
  setMaterial(slot, m) {
    const at = this.#cfgPtr + 48;   // the 16 bytes between the configuration record and the arena
    const u8 = new Uint8Array(this.#memory.buffer, at, 16);
    u8.set([m.tau?.[0] ?? 0, m.tau?.[1] ?? 0, m.tau?.[2] ?? 0, m.eta ?? 0, m.sigma ?? 0, m.var ?? 0, m.lens ?? 0,
            m.le?.[0] ?? 0, m.le?.[1] ?? 0, m.le?.[2] ?? 0, m.shadow?.[0] ?? 0, m.shadow?.[1] ?? 0, m.shadow?.[2] ?? 0,
            m.focus ?? 0, 0, 0]);
    return this.#x.ll_material_set(slot, at);
  }
  /** Optics and camera constants; valid only while the lattice is vacuum (right after init). */
  opticsSet(field, index, value) { return this.#x.ll_optics_set(field, index, value | 0); }
  lattice() {
    return { columnsU: this.#x.ll_lattice_info(0), columnsV: this.#x.ll_lattice_info(1), latticeBits: this.#x.ll_lattice_info(2),
             plateBits: this.#x.ll_lattice_info(3), cells: this.#x.ll_lattice_info(4), texels: this.#x.ll_lattice_info(5),
             cellShift: this.#x.ll_lattice_info(6) };
  }
  entityCount() { return this.#x.ll_entity_count(); }
  sceneGlass(entities, seed = 0x51A7n) { return this.#x.ll_scene_glass_build(entities, BigInt(seed)); }
  fracture() { return this.#x.ll_scene_fracture(); }
  ripple(on) { this.#x.ll_scene_ripple(on ? 1 : 0); }
  anchor() { return this.#x.ll_anchor(); }
  unfoldToAnchor() { return this.#x.ll_unfold_to_anchor(); }

  // frame protocol
  frameBegin(ticks) { return this.#x.ll_frame_begin(ticks >>> 0); }
  observe(count) { return count ? this.#x.ll_observe_batch(0, count) : 0; }
  frameEnd() { this.#x.ll_frame_end(); }
  /** Addresses (y * width + x) of this frame's active observers. Valid between frameBegin and frameEnd. */
  activeList() { return new Uint32Array(this.#memory.buffer, this.#x.ll_active_list(), this.#x.ll_active_count()); }
  /** External query backend: commits 3 words per active observer [first, first + count) read at `pointer`. */
  commitSamples(first, count, pointer) { this.#x.ll_commit_batch(first, count, pointer); }
  /** A scratch region of the linear memory behind the arena. Returns its byte offset. */
  scratch(bytes) {
    const p = (this.#arenaPtr + this.#arenaBytes + 15) & ~15;
    this.#ensure(p + bytes);
    return p;
  }
  setVisibleRect(x0, y0, x1, y1) { this.#x.ll_set_visible_rect(x0, y0, x1, y1); }
  invalidateAll() { this.#x.ll_invalidate_all(); }
  presentRect() {
    const x0 = this.#x.ll_present_rect(0), y0 = this.#x.ll_present_rect(1), x1 = this.#x.ll_present_rect(2), y1 = this.#x.ll_present_rect(3);
    return x1 > x0 && y1 > y0 ? { x: x0, y: y0, width: x1 - x0, height: y1 - y0 } : null;
  }
  /** RGBA8 view of the present buffer. Valid until the next init. */
  framebuffer() { return new Uint8ClampedArray(this.#memory.buffer, this.#x.ll_framebuffer(), this.width * this.height * 4); }

  /**
   * The display encoding of the core: 1,024 radiance codes to bytes. It is read from the core's own commit path
   * on a 64 x 16 probe lattice, so it is the table the present buffer was written with.
   */
  static async displayTable(module) {
    const probe = new LiquidLightCore(await WebAssembly.instantiate(module, {}), module);
    probe.init(64, 16, { cellShift: 3, plateBits: 7, maxEntities: 16, ringBytes: 1 << 16, framebuffer: true });
    probe.invalidateAll();
    const n = probe.frameBegin(0);
    if (n !== 1024) throw new Error(`liquidlight: display table probe woke ${n} observers, expected 1024`);
    const ptr = probe.scratch(n * 12), active = probe.activeList();
    const out = new Uint32Array(probe.memory.buffer, ptr, n * 3);
    for (let i = 0; i < n; i++) { const c = active[i]; out[3 * i] = c | (c << 10) | (c << 20); out[3 * i + 1] = 0; out[3 * i + 2] = 2; }
    probe.commitSamples(0, n, ptr);
    probe.frameEnd();
    const fb = probe.framebuffer(), table = new Uint8Array(1024);
    for (let c = 0; c < 1024; c++) table[c] = fb[4 * c];
    return table;
  }

  /**
   * Derives the whole present buffer from the observer lattice (after a restore). Forward frames and rewinds
   * keep the buffer current by themselves. Returns the number of pixels whose bytes changed.
   */
  rebuildFramebuffer() { return this.#x.ll_framebuffer_rebuild(); }
  /** Holds the observers of a device-pixel rectangle for one exact re-observation at the next frame. */
  invalidateRect(x0, y0, x1, y1) { this.#x.ll_invalidate_rect(x0, y0, x1, y1); }

  // ledgers and integrity
  header() {
    const p = this.#x.ll_frame_header(), dv = new DataView(this.#memory.buffer);
    return {
      width: dv.getUint32(p + 8, true), height: dv.getUint32(p + 12, true), maxSteps: dv.getUint16(p + 22, true),
      frameEpoch: dv.getBigInt64(p + 24, true), worldTick: dv.getBigUint64(p + 32, true),
      n3a: [dv.getUint32(p + 40, true), dv.getUint32(p + 44, true), dv.getUint32(p + 48, true), dv.getUint32(p + 52, true)],
      woken: dv.getUint32(p + 56, true), chain: dv.getBigUint64(p + 120, true),
    };
  }
  stats() {
    const p = this.#x.ll_stats(), dv = new DataView(this.#memory.buffer);
    const u = (i) => Number(dv.getBigUint64(p + 8 * i, true));
    return { entities: u(0), entitiesMoving: u(1), depositUpdates: u(2), observers: u(14), woken: u(15), querySteps: u(20),
             queryCount: u(21), maxSteps: u(22), wakeCandidates: u(23), deferredTiles: u(30) };
  }
  audit() { this.#x.ll_audit_reset(); return this.#x.ll_audit_rows(0, this.height); }
  heldObservers() { return this.#x.ll_audit_info(3); }
  sealAudit() { return this.#x.ll_seal_audit() === 1; }
  parityScan() { return this.#x.ll_parity_scan(); }

  /** The complete state of the surface: the core's linear memory. */
  snapshot() { return { width: this.width, height: this.height, memory: new Uint8Array(this.#memory.buffer).slice() }; }

  /** Restores a surface into a fresh instance of the same module. Refuses a state whose seal audit fails. */
  static async restore(module, snapshot) {
    const instance = await WebAssembly.instantiate(module, {});
    const core = new LiquidLightCore(instance, module);
    core.#ensure(snapshot.memory.length);
    new Uint8Array(core.#memory.buffer).set(snapshot.memory);
    core.width = snapshot.width; core.height = snapshot.height; core.ready = true;
    core.#arenaBytes = Number(core.#x.ll_arena_bytes(core.#cfgPtr));   // the configuration record travels with the memory
    const h = core.header();
    if (h.width !== snapshot.width || h.height !== snapshot.height || !core.sealAudit()) {
      throw new Error('liquidlight: restored surface refused (state_mismatch in the seal audit)');
    }
    return core;
  }
}

function defaultEnv() {
  const g = globalThis;
  return {
    requestAnimationFrame: g.requestAnimationFrame ? g.requestAnimationFrame.bind(g) : null,
    cancelAnimationFrame: g.cancelAnimationFrame ? g.cancelAnimationFrame.bind(g) : null,
    now: () => g.performance.now(),
    devicePixelRatio: () => g.devicePixelRatio || 1,
    ResizeObserver: g.ResizeObserver ?? null,
    visualViewport: g.visualViewport ?? null,
    window: typeof g.addEventListener === 'function' ? g : null,
    document: g.document ?? null,
    ImageData: g.ImageData ?? null,
  };
}

/**
 * The driver. `world` is an adapter object:
 *   mount(core, driver)          feed Layer 1 after a lattice is created (also after a resize)
 *   input(event, core, driver)   optional: apply one queued input inside the frame
 *   feed(core, timeMs, driver)   optional: sparse Layer 1 deposits for this frame, before the world step
 *   ticks(timeMs, core)          optional: world ticks for this frame (default: fixed-period clock)
 *   observe(core, count, driver) optional: external query backend; commits samples for the active observers
 *   active(core)                 optional: true while the world still moves
 *   rest(core, driver)           optional: the surface came to rest (anchor, persist)
 *   beforeRewind(core, driver)   optional: return exchanges made since the anchor, before the core unfolds
 *   rewound(core, driver)        optional: the core is back at the anchor
 *   restored(core, driver)       optional: a stored surface was accepted
 *   options                      optional: core.init options
 */
export class LiquidLightDriver {
  #surfaceClock; #interval = 0;
  #env; #canvas; #world; #core = null; #module = null; #wasm;
  #ctx = null; #image = null; #presenter;
  #handle = 0; #inCallback = false; #destroyed = false; #hidden = false; #starting = false;
  #pendingSize = null; #size = { width: 0, height: 0, dpr: 1 };
  #inputs = []; #listeners = []; #observer = null;
  #tickPeriodMs; #maxTicksPerFrame; #clock = { last: -1, acc: 0 };
  #views = new Map(); #serial = 0; #subscribers = new Map(); #nextHandle = 1;
  stats = { frames: 0, presents: 0, presentedPixels: 0, offCallbackWrites: 0, requests: 0, idleFrames: 0, resizes: 0, restores: 0, restoreRefusals: 0, rewinds: 0, derivedPixels: 0 };
  lastRestoreError = null;

  constructor({ canvas, wasm, world = {}, env = null, presenter = null, tickPeriodMs = 1000 / 60, maxTicksPerFrame = 2, visibleRect = null }) {
    this.#env = { ...defaultEnv(), ...(env ?? {}) };
    this.#canvas = canvas; this.#wasm = wasm; this.#world = world; this.#presenter = presenter;
    this.#tickPeriodMs = tickPeriodMs; this.#maxTicksPerFrame = maxTicksPerFrame;
    if (visibleRect) this.visibleRect = visibleRect;
    // The lattice owns geometry and resize notifications. Only the physical
    // simulation uses tickPeriodMs. Subscribers receive the host cadence.
    this.#surfaceClock = new LiquidLightDisplayClock({ env: this.#env, exclusive: true,
      measure: (_, v) => { const r = this.#pendingSize ?? this.#size; v.width = r.width; v.height = r.height; v.dpr = r.dpr; } });
  }

  get core() { return this.#core; }
  get size() { return { ...this.#size }; }
  get pending() { return this.#handle !== 0; }

  /**
   * Loads the core, wires notifications, and requests the first display opportunity. No pixel is written here.
   * `restore(width, height)` may return a stored snapshot for this device-pixel size; an accepted snapshot is
   * presented once with zero observation work, and a refused one falls back to building from the world.
   */
  async start({ restore = null } = {}) {
    const probe = await LiquidLightCore.instantiate(this.#wasm);
    this.#module = probe.module;
    this.#core = probe;
    this.#starting = true;
    this.#wire();
    this.#measure();
    let restored = false;
    if (restore && this.#pendingSize) {
      try {
        const snap = await restore(this.#pendingSize.width, this.#pendingSize.height);
        const want = this.#pendingSize;
        if (snap && want && snap.width === want.width && snap.height === want.height) { this.#starting = false; await this.restore(snap); restored = true; }
      } catch (err) { this.stats.restoreRefusals++; this.lastRestoreError = err; }
    }
    this.#starting = false;
    if (!restored) this.request();
    return this;
  }

  /** Requests one display opportunity. Safe to call from any handler; it never draws. */
  request() {
    if (this.#destroyed || this.#hidden || this.#starting || this.#handle !== 0) return;
    this.stats.requests++;
    this.#handle = this.#surfaceClock.write(this.#canvas, this.#frame);
  }

  /** Queues an input for the next frame and requests it. */
  input(event) { this.#inputs.push(event); this.request(); }

  destroy() {
    this.#destroyed = true;
    if (this.#handle) this.#surfaceClock.cancel(this.#handle);
    this.#handle = 0;
    for (const [target, type, fn] of this.#listeners) target.removeEventListener(type, fn);
    this.#listeners = [];
    this.#observer?.disconnect?.();
  }

  // ── notifications: record state and request a frame; never write display memory ──

  #listen(target, type, fn) {
    if (!target?.addEventListener) return;
    target.addEventListener(type, fn, { passive: true });
    this.#listeners.push([target, type, fn]);
  }

  #wire() {
    const env = this.#env, canvas = this.#canvas;
    if (env.ResizeObserver) {
      this.#observer = new env.ResizeObserver((entries) => {
        const e = entries[entries.length - 1];
        this.#measure(e);
        this.request();
      });
      try { this.#observer.observe(canvas, { box: 'device-pixel-content-box' }); } catch { this.#observer.observe(canvas); }
    }
    const wake = () => this.request();
    this.#listen(env.visualViewport, 'resize', wake);
    this.#listen(env.visualViewport, 'scroll', wake);
    this.#listen(env.window, 'scroll', wake);
    this.#listen(env.window, 'resize', () => { this.#measure(); this.request(); });
    this.#listen(env.document, 'visibilitychange', () => {
      this.#hidden = env.document.visibilityState === 'hidden';
      if (!this.#hidden) this.request();
    });
    for (const type of ['pointerdown', 'pointermove', 'pointerup', 'pointercancel']) {
      this.#listen(canvas, type, (ev) => {
        const p = this.toDevice(ev.clientX, ev.clientY);
        this.input({ type, x: p.x, y: p.y, pointerId: ev.pointerId ?? 0, buttons: ev.buttons ?? 0 });
      });
    }
  }

  /** Device-pixel size of the surface. Prefers the device-pixel content box when it agrees with CSS size x DPR. */
  #measure(entry = null) {
    const dpr = this.#env.devicePixelRatio();
    const rect = this.#canvas.getBoundingClientRect();
    let w = Math.round(rect.width * dpr), h = Math.round(rect.height * dpr);
    const box = entry?.devicePixelContentBoxSize?.[0];
    if (box && Math.abs(box.inlineSize - w) <= 1 && Math.abs(box.blockSize - h) <= 1) { w = box.inlineSize; h = box.blockSize; }
    if (w > 0 && h > 0 && (w !== this.#size.width || h !== this.#size.height || dpr !== this.#size.dpr)) {
      this.#pendingSize = { width: w, height: h, dpr };
    }
  }

  toDevice(clientX, clientY) {
    const rect = this.#canvas.getBoundingClientRect(), dpr = this.#size.dpr;
    return { x: Math.round((clientX - rect.left) * dpr), y: Math.round((clientY - rect.top) * dpr) };
  }

  /**
   * Visible device-pixel rectangle of the surface. The camera plane is the whole surface; this rectangle only
   * selects which addresses are observed now. The area behind translucent or floating browser chrome counts as
   * visible, so the height is the larger of the layout and the visual viewport.
   */
  visibleRect() {
    const { width, height, dpr } = this.#size, env = this.#env;
    const rect = this.#canvas.getBoundingClientRect();
    const vv = env.visualViewport, win = env.window;
    const viewW = Math.max(win?.innerWidth ?? 0, vv?.width ?? 0) || rect.right;
    const viewH = Math.max(win?.innerHeight ?? 0, vv?.height ?? 0) || rect.bottom;
    const x0 = Math.max(0, Math.floor(-rect.left * dpr)), y0 = Math.max(0, Math.floor(-rect.top * dpr));
    const x1 = Math.min(width, Math.ceil((viewW - rect.left) * dpr)), y1 = Math.min(height, Math.ceil((viewH - rect.top) * dpr));
    return { x: x0, y: y0, width: Math.max(0, x1 - x0), height: Math.max(0, y1 - y0) };
  }

  #applySize() {
    const next = this.#pendingSize;
    this.#pendingSize = null;
    this.#size = next;
    const canvas = this.#canvas;
    if (canvas.width !== next.width) canvas.width = next.width;
    if (canvas.height !== next.height) canvas.height = next.height;
    // The lattice is rebuilt in place: ll_init resets every record to vacuum, so the next frame observes all.
    this.#core.init(next.width, next.height, this.#world.options ?? {});
    this.#image = null;
    this.#clock = { last: -1, acc: 0 };
    this.#world.mount?.(this.#core, this);
    this.stats.resizes++;
  }

  #ticks(time) {
    if (this.#world.ticks) return this.#world.ticks(time, this.#core) >>> 0;
    if (this.#world.active && !this.#world.active(this.#core)) {
      // A sleeping world does not charge the next touch for its idle time.
      this.#clock.last = -1;
      this.#clock.acc = 0;
      return 0;
    }
    if (this.#clock.last < 0) { this.#clock.last = time; return 0; }
    this.#clock.acc += time - this.#clock.last;
    this.#clock.last = time;
    // Debit only the ticks the cavity accepts. After a delayed display
    // opportunity the remaining whole steps and fraction stay in phase.
    const n = Math.min(this.#maxTicksPerFrame, Math.floor(this.#clock.acc / this.#tickPeriodMs));
    this.#clock.acc -= n * this.#tickPeriodMs;
    return n;
  }

  // ── the frame callback: the only place that writes display memory ──

  #frame = (time, view) => {
    this.#interval = view.interval;
    this.#handle = 0;
    if (this.#destroyed) return;
    this.#inCallback = true;
    try {
      if (this.#pendingSize) this.#applySize();
      const core = this.#core;
      if (!core?.ready) return;
      const vis = this.visibleRect();
      core.setVisibleRect(vis.x, vis.y, vis.x + vis.width, vis.y + vis.height);
      const inputs = this.#inputs.splice(0);
      if (this.#world.input) for (const ev of inputs) this.#world.input(ev, core, this);
      this.#world.feed?.(core, time, this);
      const active = core.frameBegin(this.#ticks(time));
      if (this.#world.observe) this.#world.observe(core, active, this); else core.observe(active);
      core.frameEnd();
      this.stats.frames++;
      this.#serial++;
      this.#notify(time, vis);
      const rect = core.presentRect();
      if (rect) this.#present(core, rect); else this.stats.idleFrames++;
      if (active > 0 || this.#pendingSize || this.#inputs.length || this.#subscribers.size || (this.#world.active?.(core) ?? false)) this.request();
      else {
        this.#surfaceClock.rest(this.#canvas);
        this.#world.rest?.(core, this);
      }
    } finally {
      this.#inCallback = false;
    }
  };

  #present(core, rect) {
    if (!this.#inCallback) { this.stats.offCallbackWrites++; throw new Error('liquidlight: present outside the frame callback'); }
    if (this.#presenter) {
      this.#presenter.present(core.framebuffer(), core.width, core.height, rect);
    } else {
      this.#ctx ??= this.#canvas.getContext('2d', { alpha: false, desynchronized: true });
      if (!this.#image || this.#image.data.buffer !== core.memory.buffer) {   // a grown memory detaches the old view
        this.#image = new this.#env.ImageData(core.framebuffer(), core.width, core.height);
      }
      this.#ctx.putImageData(this.#image, 0, 0, rect.x, rect.y, rect.width, rect.height);
    }
    this.stats.presents++;
    this.stats.presentedPixels += rect.width * rect.height;
  }

  /** Schedules one display opportunity that writes `rect` (default: the whole surface) from the present buffer. */
  #presentOnce(rect = null) {
    const core = this.#core;
    const once = (time, view) => {
      this.#interval = view.interval;
      this.#handle = 0; this.#inCallback = true;
      try {
        if (this.#canvas.width !== core.width) this.#canvas.width = core.width;
        if (this.#canvas.height !== core.height) this.#canvas.height = core.height;
        this.stats.frames++; this.#serial++;
        this.#present(core, rect ?? { x: 0, y: 0, width: core.width, height: core.height });
      } finally { this.#inCallback = false; }
      if (this.#pendingSize || this.#inputs.length || this.#subscribers.size || (this.#world.active?.(core) ?? false)) this.request();
    };
    if (this.#handle) this.#surfaceClock.cancel(this.#handle);
    this.stats.requests++;
    this.#handle = this.#surfaceClock.write(this.#canvas, once);
  }

  /**
   * Restores a stored surface and presents it once, inside the next frame callback, with zero observation work.
   * The seal audit decides acceptance; the present buffer is derived from the accepted observers, so stored
   * display bytes are never trusted.
   */
  async restore(snapshot) {
    const core = await LiquidLightCore.restore(this.#module, snapshot);
    this.#pendingSize = null;
    this.#size = { width: snapshot.width, height: snapshot.height, dpr: this.#env.devicePixelRatio() };
    this.#core = core; this.#image = null;
    this.stats.restores++;
    this.stats.derivedPixels += core.rebuildFramebuffer();
    this.#world.restored?.(core, this);
    this.#presentOnce();
    return core;
  }

  /**
   * N2 rewind to the anchor: world, Layer 2, observers, envelope and present buffer return bit-exactly. The
   * rectangle the rewind changed is written once at the next display opportunity.
   * Returns the number of frames unwound, or a negative code when the rewind is refused.
   */
  rewind() {
    const core = this.#core;
    this.#world.beforeRewind?.(core, this);   // a world with exchanges returns them here, before the unfold
    const frames = core.unfoldToAnchor();
    if (frames <= 0) return frames;
    this.stats.rewinds++;
    this.#clock = { last: -1, acc: 0 };
    this.#world.rewound?.(core, this);
    const rect = core.presentRect();
    if (rect) this.#presentOnce(rect); else this.request();
    return frames;
  }

  // ── host display facade: request / cancel / read with a view per frame ──
  // The interactive instruments of the reference ecosystem consume exactly this interface. A subscriber's
  // callback runs once per display opportunity, inside the driver's frame, before the driver's single write.

  #view(canvas) {
    const own = canvas === this.#canvas;
    const dpr = this.#env.devicePixelRatio();
    let width, height, vis;
    if (own) { ({ width, height } = this.#pendingSize ?? this.#size); vis = this.visibleRect(); }
    else {
      const r = canvas.getBoundingClientRect();
      width = Math.round(r.width * dpr); height = Math.round(r.height * dpr);
      const win = this.#env.window, vv = this.#env.visualViewport;
      const viewW = Math.max(win?.innerWidth ?? 0, vv?.width ?? 0) || r.right, viewH = Math.max(win?.innerHeight ?? 0, vv?.height ?? 0) || r.bottom;
      const x0 = Math.max(0, Math.floor(-r.left * dpr)), y0 = Math.max(0, Math.floor(-r.top * dpr));
      const x1 = Math.min(width, Math.ceil((viewW - r.left) * dpr)), y1 = Math.min(height, Math.ceil((viewH - r.top) * dpr));
      vis = { x: x0, y: y0, width: Math.max(0, x1 - x0), height: Math.max(0, y1 - y0) };
    }
    return { width, height, x: vis.x, y: vis.y, visibleWidth: vis.width, visibleHeight: vis.height, dpr, serial: this.#serial, interval: this.#interval };
  }

  get display() {
    return {
      request: (canvas, fn) => { const h = this.#nextHandle++; this.#subscribers.set(h, { canvas, fn }); this.request(); return h; },
      cancel: (handle) => { this.#subscribers.delete(handle); },
      read: (canvas) => this.#view(canvas),
    };
  }

  #notify(time) {
    if (!this.#subscribers.size) return;
    const limit = this.#nextHandle;
    for (const [handle, sub] of this.#subscribers) {
      if (handle >= limit) break;
      this.#subscribers.delete(handle);
      sub.fn(time, this.#view(sub.canvas));
    }
  }
}

/** Convenience: create a driver, start it, and return it. */
export async function createLiquidLight(options) {
  return new LiquidLightDriver(options).start();
}

// liquidlight display clock. the observation surface owns one exclusive
// writer per canvas. instruments can also subscribe to the same opportunity
// without authorising another write. the world keeps its own tick period.
export class LiquidLightDisplayClock {
 constructor({env,exclusive=false,measure}={}){
  const stats={opportunities:0,callbacks:0,requests:0}
  const win=()=>env?.window??globalThis.window
  const ratio=()=>env?.devicePixelRatio?.()||globalThis.devicePixelRatio||1
  const resize=()=>env?.ResizeObserver??globalThis.ResizeObserver
  const owners=new WeakMap(),pending=new Map()
  let glass
  // The image beneath translucent browser controls is visible. The shell
  // supplies the same dynamic underlay that it already uses for placement.
  function glassSurface(plane,origin,extent){
   glass=origin?{plane,origin,extent}:undefined
  }
  let clock=null,sequence=0,serial=0,previous,observed,observer
  function owner(canvas){
   let entry=owners.get(canvas)
   if(!entry){
     entry={canvas,view:{serial:0,interval:0},handle:0}
     owners.set(canvas,entry)
   }
   return entry
  }
  function observe(canvas){
   if(measure||canvas===observed||!resize())return
   observer??=new (resize())(changes=>{
     for(const change of changes){
       const size=change.devicePixelContentBoxSize?.[0]
       if(!size||change.target!==observed)continue
       const o=owners.get(change.target)
       if(!o)continue
       o.box=size
       o.css=change.contentRect
       o.scale=ratio()
     }
   })
   if(observed){
     if(observer.unobserve)observer.unobserve(observed)
     else observer.disconnect()
   }
   observed=canvas
   try{observer.observe(canvas,{box:'device-pixel-content-box'})}
   catch{observer.observe(canvas)}
  }
  // The stage carries the camera even when the browser can see only
  // part of it. A gesture still names the same point on that camera.
  function rect(canvas){
   return (owners.get(canvas)?.plane||canvas).getBoundingClientRect()
  }
  function project(canvas,v){
   const o=owner(canvas)
   o.plane??=canvas.parentElement
   const area=o.area??={x:0,y:0,width:0,height:0}
   const cropped=o.zoom>1&&v.visibleWidth>0&&v.visibleHeight>0&&
     (v.visibleWidth<v.width||v.visibleHeight<v.height)
   const x=cropped?v.x:0,y=cropped?v.y:0
   const width=cropped?v.visibleWidth:v.width,height=cropped?v.visibleHeight:v.height
   if(x===area.x&&y===area.y&&width===area.width&&height===area.height&&
      o.fullW===v.width&&o.fullH===v.height&&cropped===!!o.before)return area
   if(cropped){
     // Only full-stage surfaces opt in. Percentages name the part of
     // their original plane occupied by this 1:1 device-pixel window.
     const s=canvas.style
     o.before??=[s.left,s.top,s.width,s.height]
     s.left=100*x/v.width+'%'
     s.top=100*y/v.height+'%'
     s.width=100*width/v.width+'%'
     s.height=100*height/v.height+'%'
   }else if(o.before){
     const s=canvas.style
     ;[s.left,s.top,s.width,s.height]=o.before
     o.before=undefined
   }
   area.x=x;area.y=y;area.width=width;area.height=height
   o.fullW=v.width;o.fullH=v.height
   return area
  }
  function read(canvas){
   const o=owner(canvas),v=o.view
   const r=rect(canvas),vp=env?.visualViewport??win()?.visualViewport
   const scale=ratio(),zoom=vp?.scale||1,dpr=scale*zoom
   // A fractional css edge can round to either adjacent device pixel.
   // Use the compositor's actual extent when it belongs to this layout.
   // Some webviews deliver CSS-sized boxes under a different emulated
   // device ratio. Physical edge rounding must stay inside floor..ceil.
   const spans=(n,css)=>n>=Math.floor(css*scale)&&n<=Math.ceil(css*scale)
   const box=o.scale===scale&&o.css?.width===r.width&&o.css.height===r.height&&
     spans(o.box.inlineSize,r.width)&&spans(o.box.blockSize,r.height)&&o.box
   const width=Math.max(1,Math.round(box?box.inlineSize*zoom:r.width*dpr))
   const height=Math.max(1,Math.round(box?box.blockSize*zoom:r.height*dpr))
   o.zoom=zoom
   const under=zoom===1&&glass?.plane.contains(canvas)
   const x=(vp?.offsetLeft||0)-r.left,y=(vp?.offsetTop||0)-r.top-(under?glass.origin:0)
   const clip=(n,max)=>Math.max(0,Math.min(max,Math.round(n*dpr)))
   v.width=width;v.height=height;v.dpr=dpr
   v.x=clip(x,width);v.y=clip(y,height)
   v.visibleWidth=clip(x+(vp?.width??win()?.innerWidth??r.width),width)-v.x
   v.visibleHeight=clip(y+(under?glass.extent:vp?.height??win()?.innerHeight??r.height),height)-v.y
   return v
  }

  // after all writers, publish only the latest requested section.
  const sections=new Map()
  let delivering=false
  function section(canvas,fn){
   sections.set(canvas,fn)
   issue()
  }
  function sleep(){
   if(!pending.size&&!sections.size&&clock!==null){
    if(env?.requestAnimationFrame)env.cancelAnimationFrame?.(clock)
    else cancelAnimationFrame(clock)
    clock=null
   }
  }
  function forget(canvas){sections.delete(canvas);sleep()}
  function issue(){
   if(delivering||clock!==null||(!pending.size&&!sections.size))return
   stats.requests++
   clock=env?.requestAnimationFrame?env.requestAnimationFrame(deliver):requestAnimationFrame(deliver)
  }
  function deliver(time){
   clock=null
   if(time===previous){issue();return}
   const last=sequence,interval=previous===undefined?0:time-previous
   previous=time;serial++;delivering=true
   stats.opportunities++
   try{
    for(const [handle,job] of pending){
     if(handle>last)break
     pending.delete(handle)
     const o=job.owner||job,fn=job.fn
     if(job===o){o.handle=0;o.fn=undefined}
     try{
      // A second subscriber sees the very same physical observation.
      // No later registration can change the date of this delivery.
      const v=o.view
      if(v.serial!==serial){
       if(measure)measure(o.canvas,v)
       else read(o.canvas)
       v.interval=o.last===serial-1?interval:0
       o.last=serial;v.serial=serial
      }
      stats.callbacks++
      fn(time,v)
     }catch(error){queueMicrotask(()=>{throw error})}
    }
    if(sections.size){
     for(const [canvas,fn] of Array.from(sections)){
      if(sections.get(canvas)!==fn)continue
      sections.delete(canvas)
      try{fn(time)}catch(error){queueMicrotask(()=>{throw error})}
     }
    }
   }finally{delivering=false;issue()}
  }
  // A frame can be requested after a promise or a worker response.
  // An empty queue alone says nothing about time in the active world.
  function rest(canvas){
   const o=owners.get(canvas)
   if(o)o.last=undefined
  }
  function write(canvas,fn){
   const o=owner(canvas)
   if(o.handle)return o.handle
   observe(canvas)
   o.fn=fn;o.handle=++sequence
   pending.set(o.handle,o)
   issue()
   return o.handle
  }
  function subscribe(canvas,fn){
   const handle=++sequence
   pending.set(handle,{owner:owner(canvas),fn})
   issue()
   return handle
  }
  function cancel(handle){
   const job=pending.get(handle)
   if(!job)return
   pending.delete(handle)
   if(!job.owner){job.handle=0;job.fn=undefined;job.last=undefined}
   sleep()
  }
  Object.assign(this,{read,request:exclusive?write:subscribe,write,cancel,rest,rect,project,
    observe:section,forget,glassSurface,stats})
 }
}
