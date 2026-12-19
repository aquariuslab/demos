// shared.mjs: common pieces of the liquidlight adapters.
//
// An adapter connects one existing project to the driver at the narrowest seam that project already has.
// Rollout has two stages (spec/ROLLOUT-MATRIX.md):
//   stage 1  the project keeps its renderer and takes its display opportunities from liquidlight
//            (one callback per opportunity, unique serials, visible device-pixel rectangle);
//   stage 2  the project feeds Layer 1 and the observer lattice presents.

/** One documented integration point. `verified` is true only when the line was read in refs/ during this work. */
export const seam = (file, line, note, verified) => Object.freeze({ file, line, note, verified });

/**
 * A stage object with the interface the four instruments read from `window.__aquariusStage`
 * (refs/water/src/main.ts:21-38): display, material, worker, machine, memory, acquire(), register().
 * `program` supplies the instrument's own wasm program: { url } or { bytes }, plus optional imports;
 * `acquire` replaces the loader where an instrument expects its site's own program record (fluid does).
 */
export function createStage(display, { program = null, acquire = null, material = undefined, worker = undefined, machine = undefined, fetchImpl = globalThis.fetch } = {}) {
  const registered = new Map();
  let acquired = null, memory = null;
  return {
    display, material, worker, machine,
    get memory() { return memory; },
    acquire() {
      if (acquire) return (acquired ??= Promise.resolve(acquire()));   // the site's own program loader, used verbatim
      if (!program) return Promise.reject(new Error('stage: no program was supplied to acquire'));
      acquired ??= (async () => {
        const bytes = program.bytes ?? new Uint8Array(await (await fetchImpl(program.url)).arrayBuffer());
        const mod = await WebAssembly.compile(bytes);
        const instance = await WebAssembly.instantiate(mod, program.imports ?? {});
        memory = instance.exports.memory ?? null;
        const buffer = bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength);
        return { mod, bytes: buffer, instance };
      })();
      return acquired;
    },
    register(name, boot) { registered.set(name, boot); },
    /** Boots a registered instrument. The site owns this step; here it is explicit. */
    mount(name) { const boot = registered.get(name); if (!boot) throw new Error(`stage: ${name} is not registered`); return boot(); },
    registered: () => [...registered.keys()],
  };
}

/**
 * Sparse cell feed for a project that owns its own world. Each item (parcel, particle, tile) has one deposit.
 * update() emits a removal and an addition only when the item's cell or mass changed, so matter at rest emits
 * zero traffic and every deposit is removed exactly as it was added (the accumulators are an abelian group).
 *
 * The feed uses the core's exchange entry: the core keeps no event for these deposits, so their count is
 * unbounded, and the feed is the one that returns them. With `journal: true` the feed records every exchange
 * since mark(); rewind() applies the opposite exchanges in reverse order and restores its own bookkeeping. A
 * driver world calls mark() when it anchors and rewind() in its beforeRewind hook.
 */
export class CellFeed {
  #core; #material; #n; #cu; #cv; #slab; #area; #nu; #nv; #live; #journal = null;
  deltas = 0;

  constructor(core, capacity, material, { journal = false } = {}) {
    this.#core = core; this.#material = material; this.#n = capacity;
    this.#cu = new Uint16Array(capacity); this.#cv = new Uint16Array(capacity); this.#slab = new Uint8Array(capacity);
    this.#area = new Uint32Array(capacity); this.#nu = new Int8Array(capacity); this.#nv = new Int8Array(capacity);
    this.#live = new Uint8Array(capacity);
    if (journal) this.#journal = [];
  }

  /** Returns 1 when the item's deposit changed, 0 when nothing was emitted, -1 when the core refused it. */
  update(i, cu, cv, slab, areaQ8, nu = 0, nv = 0) {
    const live = areaQ8 > 0;
    const was = this.#live[i];
    if (was && live && this.#cu[i] === cu && this.#cv[i] === cv && this.#slab[i] === slab && this.#area[i] === areaQ8
        && this.#nu[i] === nu && this.#nv[i] === nv) return 0;
    if (!was && !live) return 0;
    const before = was ? [this.#cu[i], this.#cv[i], this.#slab[i], this.#area[i], this.#nu[i], this.#nv[i]] : null;
    if (was) {
      this.#core.exchangeCell(before[0], before[1], before[2], this.#material, before[3], before[4], before[5], -1);
      this.#live[i] = 0; this.deltas++;
    }
    if (live) {
      if (this.#core.exchangeCell(cu, cv, slab, this.#material, areaQ8, nu, nv, 1) !== 0) {
        if (was) { this.#core.exchangeCell(before[0], before[1], before[2], this.#material, before[3], before[4], before[5], 1); this.#live[i] = 1; this.deltas--; }
        return -1;   // refused: the item keeps its previous deposit
      }
      this.#cu[i] = cu; this.#cv[i] = cv; this.#slab[i] = slab; this.#area[i] = areaQ8; this.#nu[i] = nu; this.#nv[i] = nv;
      this.#live[i] = 1; this.deltas++;
    }
    this.#journal?.push(i, before);
    return 1;
  }

  /** Declares the present deposits the state a later rewind() returns to. */
  mark() { if (this.#journal) this.#journal.length = 0; }
  get journaled() { return this.#journal ? this.#journal.length / 2 : 0; }

  /** Returns every exchange made since mark(), newest first. Call before the core unfolds. */
  rewind() {
    const j = this.#journal;
    if (!j) throw new Error('CellFeed: rewind needs { journal: true }');
    for (let k = j.length - 2; k >= 0; k -= 2) {
      const i = j[k], before = j[k + 1];
      if (this.#live[i]) {
        this.#core.exchangeCell(this.#cu[i], this.#cv[i], this.#slab[i], this.#material, this.#area[i], this.#nu[i], this.#nv[i], -1);
        this.#live[i] = 0; this.deltas++;
      }
      if (before) {
        this.#core.exchangeCell(before[0], before[1], before[2], this.#material, before[3], before[4], before[5], 1);
        this.#cu[i] = before[0]; this.#cv[i] = before[1]; this.#slab[i] = before[2]; this.#area[i] = before[3]; this.#nu[i] = before[4]; this.#nv[i] = before[5];
        this.#live[i] = 1; this.deltas++;
      }
    }
    j.length = 0;
  }

  clear() { for (let i = 0; i < this.#n; i++) this.update(i, 0, 0, 0, 0); }
}

/** Maps a device-pixel position and a depth fraction (0 near, 1 far) to a fine cell of the lattice. */
export function cellOf(core, x, y, depth01) {
  const { columnsU, columnsV, cellShift } = core.lattice();
  const cu = Math.min(columnsU - 1, Math.max(0, x >> cellShift));
  const cv = Math.min(columnsV - 1, Math.max(0, y >> cellShift));
  const slab = Math.min(7, Math.max(0, Math.floor(depth01 * 8)));
  return { cu, cv, slab };
}

/** Covered area in Q8 device pixels (pixels * 256), bounded by one cell. */
export function areaQ8(core, pixels) {
  const b = 1 << core.lattice().cellShift;
  return Math.max(1, Math.min(b * b * 256, Math.round(pixels * 256)));
}

/** Installs a stage as `window.__aquariusStage` before the instrument's entry module runs. */
export function installStage(windowLike, display, options = {}) {
  const stage = createStage(display, options);
  windowLike.__aquariusStage = stage;
  return stage;
}

/**
 * External plate ledger: an application that computes its own per-pixel result (an orbit plate, a trail plate)
 * acts as the query backend of the observer lattice. The lattice keeps what it keeps for its own query:
 * N3a state, the dirty rectangle, the N2 history and the seal. Use as the `observe` hook of a driver world.
 *
 * The plate holds one packed word per device pixel, row-major from the top-left: R | G << 10 | B << 20, each a
 * 10-bit linear radiance code. The display encoding is the lattice's own table.
 */
export class PlateLedger {
  #plate = null; #width = 0; #height = 0; #dirty = false;
  commits = 0; samples = 0;

  #boxes = null;

  /**
   * Records the next plate. Call from any handler; the pixels move at the next display opportunity.
   * `boxes` lists the device-pixel rectangles [x0, y0, x1, y1] the writer changed; without it every observer
   * is held once.
   */
  submit(plate, width, height, boxes = null) {
    const whole = this.#dirty && this.#boxes === null;   // an earlier whole-plate submission is still pending
    this.#plate = plate; this.#width = width; this.#height = height;
    this.#boxes = boxes && !whole ? (this.#dirty ? [...this.#boxes, ...boxes] : [...boxes]) : null;
    this.#dirty = true;
  }
  get pending() { return this.#dirty; }

  /** `feed` hook: a submitted plate holds the observers of its changed rectangles for one re-observation. */
  feed = (core) => {
    if (!this.#dirty || this.#width !== core.width || this.#height !== core.height) return;
    if (this.#boxes === null) core.invalidateAll();
    else for (const [x0, y0, x1, y1] of this.#boxes) core.invalidateRect(x0, y0, x1, y1);
  };

  /** `observe` hook: commits the plate values of the active observers. */
  observe = (core, count) => {
    if (!count) return;
    const plate = this.#plate;
    if (!plate || this.#width !== core.width || this.#height !== core.height) { core.observe(count); return; }
    const ptr = core.scratch(count * 12);
    const active = core.activeList();
    const out = new Uint32Array(core.memory.buffer, ptr, count * 3);
    for (let i = 0, o = 0; i < count; i++, o += 3) {
      out[o] = plate[active[i]] & 0x3FFFFFFF;   // radiance only: no sharp or multi flag
      out[o + 1] = 0;                           // no Layer 2 dependency and no plate sector
      out[o + 2] = 1 << 1;                      // one record read per observer
    }
    core.commitSamples(0, count, ptr);
    this.commits++; this.samples += count; this.#dirty = false; this.#boxes = null;
  };
}

/**
 * Layout feed: device-pixel rectangles (cards, panels, sheets) deposited as slabs of one material.
 * A rectangle resolves at the cell pitch of the lattice (2^cellShift device pixels); revision 00 defines no
 * rectangle entity, so a slab edge is an area-weighted cell edge. set() replaces the whole layout with sparse
 * differences: a rectangle that did not move emits zero deposits. The feed owns its layout and uses the core's
 * exchange entry, so a reflow of any size stays outside the boundary event log.
 */
export class LayoutFeed {
  #core; #live = new Map();
  deposits = 0;

  constructor(core) { this.#core = core; }

  #cells(rect) {
    const { columnsU, columnsV, cellShift } = this.#core.lattice();
    const b = 1 << cellShift, out = [];
    const x0 = Math.max(0, Math.round(rect.x)), y0 = Math.max(0, Math.round(rect.y));
    const x1 = Math.min(this.#core.width, Math.round(rect.x + rect.width)), y1 = Math.min(this.#core.height, Math.round(rect.y + rect.height));
    if (x1 <= x0 || y1 <= y0) return out;
    for (let cv = y0 >> cellShift; cv <= (y1 - 1) >> cellShift && cv < columnsV; cv++) {
      const oy = Math.min(y1, (cv + 1) * b) - Math.max(y0, cv * b);
      for (let cu = x0 >> cellShift; cu <= (x1 - 1) >> cellShift && cu < columnsU; cu++) {
        const ox = Math.min(x1, (cu + 1) * b) - Math.max(x0, cu * b);
        out.push([cu, cv, ox * oy * 256]);
      }
    }
    return out;
  }

  /** rects: iterable of { id, x, y, width, height, material = 0, slab = 3 } in device pixels. */
  set(rects) {
    const next = new Map();
    for (const r of rects) next.set(r.id, { x: Math.round(r.x), y: Math.round(r.y), width: Math.round(r.width), height: Math.round(r.height), material: r.material ?? 0, slab: r.slab ?? 3 });
    for (const [id, old] of this.#live) {
      const now = next.get(id);
      if (now && now.x === old.x && now.y === old.y && now.width === old.width && now.height === old.height
          && now.material === old.material && now.slab === old.slab) { next.set(id, old); continue; }
      for (const [cu, cv, area] of old.cells) { this.#core.exchangeCell(cu, cv, old.slab, old.material, area, 0, 0, -1); this.deposits++; }
    }
    for (const [id, now] of next) {
      if (now.cells) continue;
      now.cells = this.#cells(now);
      for (const [cu, cv, area] of now.cells) { this.#core.exchangeCell(cu, cv, now.slab, now.material, area, 0, 0, 1); this.deposits++; }
      void id;
    }
    this.#live = next;
  }

  /** Adopts the layout a restored surface already holds: records the rectangles and deposits nothing. */
  adopt(rects) {
    this.#live = new Map();
    for (const r of rects ?? []) {
      const now = { x: r.x, y: r.y, width: r.width, height: r.height, material: r.material ?? 0, slab: r.slab ?? 3 };
      now.cells = this.#cells(now);
      this.#live.set(r.id, now);
    }
  }

  /** The current layout as plain records (stored beside a persisted surface). */
  rects() { return [...this.#live].map(([id, r]) => ({ id, x: r.x, y: r.y, width: r.width, height: r.height, material: r.material, slab: r.slab })); }

  clear() { this.set([]); }
  get size() { return this.#live.size; }
}

/** Reads the device-pixel rectangles of the elements a page marks for the surface. */
export function layoutRects(root, driver, selector = '[data-liquidlight]') {
  const out = [];
  let n = 0;
  for (const el of root.querySelectorAll(selector)) {
    const r = el.getBoundingClientRect();
    const a = driver.toDevice(r.left, r.top), b = driver.toDevice(r.right, r.bottom);
    const material = Number(el.dataset?.liquidlightMaterial ?? 0), slab = Number(el.dataset?.liquidlightSlab ?? 3);
    out.push({ id: el.id || `ll-${n}`, x: a.x, y: a.y, width: b.x - a.x, height: b.y - a.y, material, slab });
    n++;
  }
  return out;
}

/**
 * Persistence of one sealed surface: the core's linear memory under a key, deflated when the platform has
 * CompressionStream. `store` is any object with async get(key) and set(key, value); browserStore() gives one
 * over IndexedDB. A stored surface is accepted only when the seal audit of the restored memory passes
 * (LiquidLightCore.restore refuses an altered memory).
 */
async function pipe(bytes, stream) {
  const out = new Blob([bytes]).stream().pipeThrough(stream);
  return new Uint8Array(await new Response(out).arrayBuffer());
}

export async function saveSurface(store, key, core, layout = []) {
  const snap = core.snapshot();
  const packed = typeof CompressionStream === 'function';
  const memory = packed ? await pipe(snap.memory, new CompressionStream('gzip')) : snap.memory;
  await store.set(key, { width: snap.width, height: snap.height, bytes: snap.memory.length, packed, memory, layout });
  return { bytes: snap.memory.length, stored: memory.length };
}

export async function loadSurface(store, key, width, height) {
  const rec = await store.get(key);
  if (!rec || rec.width !== width || rec.height !== height || !(rec.memory instanceof Uint8Array)) return null;
  const memory = rec.packed ? await pipe(rec.memory, new DecompressionStream('gzip')) : rec.memory;
  if (memory.length !== rec.bytes) return null;
  return { width, height, memory, layout: rec.layout ?? [] };
}

export function browserStore(name = 'liquidlight-surfaces') {
  const open = () => new Promise((resolve, reject) => {
    const req = globalThis.indexedDB.open(name, 1);
    req.onupgradeneeded = () => req.result.createObjectStore('surface');
    req.onsuccess = () => resolve(req.result);
    req.onerror = () => reject(req.error);
  });
  const run = async (mode, fn) => {
    const db = await open();
    try {
      return await new Promise((resolve, reject) => {
        const tx = db.transaction('surface', mode), req = fn(tx.objectStore('surface'));
        req.onsuccess = () => resolve(req.result ?? null);
        req.onerror = () => reject(req.error);
      });
    } finally { db.close(); }
  };
  return { get: (key) => run('readonly', (s) => s.get(key)), set: (key, value) => run('readwrite', (s) => s.put(value, key)) };
}

/**
 * A static surface world: a layout of slabs, a seal, and persistence. First visit: deposit the layout, observe
 * once, store the sealed memory when the surface comes to rest. A later visit with the same device-pixel size:
 * restore and present once with zero observation work. Layout changes (reflow) arrive as sparse deposit
 * differences; a change of size builds a new lattice.
 */
export function createSurfaceWorld({ rects, store = null, key = 'surface', options = undefined, materials = [] } = {}) {
  let feed = null, layoutDirty = true, stored = null, adopted = null;
  const keyOf = (w, h) => `${key}:${w}x${h}`;
  const world = {
    options,
    mount(core) {
      materials.forEach((m, i) => { if (m) core.setMaterial(i, m); });
      feed = new LayoutFeed(core); layoutDirty = true; stored = null;
    },
    restored(core) { feed = new LayoutFeed(core); feed.adopt(adopted); layoutDirty = false; },
    /** For driver.start({ restore }): looks the surface up for one device-pixel size. */
    async lookup(width, height) {
      if (!store) return null;
      const rec = await loadSurface(store, keyOf(width, height), width, height);
      adopted = rec?.layout ?? null;
      return rec;
    },
    /** Marks the layout for a re-read at the next display opportunity. */
    invalidate() { layoutDirty = true; stored = null; },
    feed(core, _time, driver) {
      if (!layoutDirty) return;
      layoutDirty = false;
      feed.set(typeof rects === 'function' ? rects(driver, core) : rects);
    },
    active() { return layoutDirty; },
    /** At rest: store the sealed surface once. The write is storage work, not display work. */
    rest(core) {
      if (!store || stored) return;
      stored = saveSurface(store, keyOf(core.width, core.height), core, feed.rects());
    },
    /** Resolves when the pending store write (if any) has finished. */
    get stored() { return stored; },
    get layout() { return feed; },
  };
  return world;
}
