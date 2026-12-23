// a lane: one zero-import instance that holds the world, or the light of any band of the glass. it copies bytes and nothing else.
// the bus in words: 0 the frame that is asked for, 1 the end, 2 the lanes that stand, 3 the date the law is asked for, 5 the bands of the
// frame that are drawn. a frame is closed when all of them are, whoever drew them, so a lane that comes late holds nobody up
const BAND = 64, DONE = 5, SPAN = 1024, HOME = 2048, DREW = 2176, TAKEN = 2304, COST = 2432, WHOLE = 2560, HERE = 2688, ORDER = 2048, HEAD = 12288, LOG = 262144, SIGHT = HEAD + LOG;
export async function lane(code, bus, role, j, k, w, h, c) {
  c ??= (await WebAssembly.instantiate(code)).exports;
  const I = new Int32Array(bus), B = new Uint8Array(bus), room = I[4], have = [0, 0], row = w * 4;
  const view = (p, n) => new Uint8Array(c.memory.buffer, p, n), slot = (n) => SIGHT + (n & 3) * room;
  const answer = (at, n) => { B.set(view(c.cavity_answer() + 4, 124), at + 4); Atomics.store(I, at >> 2, n); };
  if (c.cavity_mount(w, h, j, k, role)) throw new Error("the slab does not fit");
  let age = -1;
  const bands = Math.ceil(h / BAND);
  if (role & 2) for (let q = j; q < bands; q += k) I[HOME + q] = j;
  const load = (i, n) => { const s = slot(n); view(c.cavity_sight(i), I[8 + (n & 3)]).set(B.subarray(s, s + I[8 + (n & 3)])); have[i] = n; };
  Atomics.add(I, 2, 1); Atomics.notify(I, 2);
  return { c, I,
    // the law goes to its date and writes one sight
    law(n) {
      const t = performance.now();
      view(c.cavity_order(), 128).set(B.subarray(1792, 1920));
      if (I[463] !== age) { age = I[463]; view(c.cavity_log(), LOG).set(B.subarray(HEAD, SIGHT)); }
      c.cavity_law(0);
      const m = c.cavity_sight_n(); I[8 + (n & 3)] = m; B.set(view(c.cavity_sight(0), m), slot(n));
      c.cavity_spent((performance.now() - t) * 1000, 0);
      answer(1664, n);
    },
    // the light stands between two sights and writes what changed in its own rows, and nothing else
    light(n) {
      const t = performance.now(), plate = SIGHT + 4 * room + (n & 1) * h * row, order = c.cavity_order(), past = () => Atomics.load(I, 0) !== n;
      Atomics.store(I, HERE + j, n); Atomics.notify(I, HERE + j);
      view(order, 128).set(B.subarray(ORDER + (n & 1) * 128, ORDER + (n & 1) * 128 + 128));
      if (past()) return;                                                                  // it was read while the next was written
      const [p, q] = new Int32Array(c.memory.buffer, order + 80, 2);
      let a = have.indexOf(p), b = have.indexOf(q);
      if (a < 0) load(a = b ? 0 : 1, p);
      if (b < 0) { if (p === q) b = a; else load(b = 1 - a, q); }
      if (past()) { have.fill(0); return; }
      c.cavity_light_open(a, b);
      const draw = (q) => {
        if (Atomics.compareExchange(I, TAKEN + q, n - 1, n) !== n - 1) return;
        const from = performance.now(), whole = I[DREW + q] !== j + 1, o = c.cavity_light_band(q, whole);
        I[HOME + q] = j; I[DREW + q] = j + 1;
        if (o) {
          const [x, y, r, e, f] = new Uint32Array(c.memory.buffer, o, 5), m = (r - x) * 4, g = plate + y * row, wide = m > row / 2;
          if (wide) B.set(view(f - x * 4, (e - y) * row), g);                                // whole rows go in one piece
          else for (let v = 0; v < e - y; v++) B.set(view(f + v * row, m), g + v * row + x * 4);
          I.set(wide ? [0, y, w, e] : [x, y, r, e], SPAN + (n & 1) * 512 + 4 * q);
        }
        I[(whole ? WHOLE : COST) + q] = (performance.now() - from) * 1000;
        if (Atomics.add(I, DONE, 1) === bands - 1) Atomics.notify(I, DONE);
      };
      // its own bands from the first to the last. then the last one of whoever has the most before him, where that is sooner for both:
      // a fast core comes to hold more of them than a slow one, and no core waits. one who is not here by the time a band of his could
      // have been drawn is not waited for either
      for (let q = 0; q < bands; q++) if (I[HOME + q] === j) draw(q);
      for (;;) {
        const left = [], last = [];
        for (let q = 0; q < bands; q++) if (I[TAKEN + q] === n - 1) { const i = I[HOME + q]; left[i] = (left[i] ?? 0) + I[COST + q]; last[i] = q; }
        let i; for (const o in left) if (left[o] - I[COST + last[o]] > I[WHOLE + last[o]] && !(left[o] <= left[i])) i = o;
        i ??= Object.keys(left).find((o) => I[HERE + +o] !== n);
        if (i === undefined) break;
        const here = I[HERE + +i], late = I[WHOLE + last[i]] / 1000 - performance.now() + t;
        if (here !== n && late > 0 && left[i] - I[COST + last[i]] <= I[WHOLE + last[i]]) { Atomics.wait(I, HERE + +i, here, late); continue; }
        draw(last[i]);
      }
      c.cavity_light_close();
      c.cavity_spent(0, (performance.now() - t) * 1000);
      answer(256 + 128 * j, n);
    } };
}

// the glass. it holds the page's own instance: the clock, the shell, softpoint and every number. each beat it asks for the next
// frame and puts the one that closed on the screen, the places that changed and no others.
export function pane(ink, cut, desk) {
  const D = new Int32Array(desk), T = new Uint8Array(desk), mem = (p, n) => new Uint8Array(cut.memory.buffer, p, n), keys = [0, 0, 0];
  let I, B, W, H, image, here, k = 0, n = 0, stale;
  return {
    hear(m) {
      if (m.link) { mem(cut.cavity_link(), m.link.length).set(m.link); cut.cavity_arrive(m.link.length); return; }
      ({ w: W, h: H, k, here } = m); I = new Int32Array(m.bus); B = new Uint8Array(m.bus); n = 0; stale = true;
      ink.canvas.width = W; ink.canvas.height = H; image = ink.createImageData(W, H);
      cut.cavity_open(W, H, m.dpr16, D[144], D[145], m.kilo);
    },
    // whether the frame that was asked for is closed. a thread of its own may wait for it
    closed(ms) {
      const end = performance.now() + ms, is = (at, v) => {
        for (let u; ms && (u = Atomics.load(I, at)) !== v;) { const left = end - performance.now(); if (left <= 0) break; Atomics.wait(I, at, u, left); }
        return Atomics.load(I, at) === v;
      };
      return !!I && is(2, k + 1) && is(DONE, Math.ceil(H / BAND));
    },
    beat(us) {
      const law = Atomics.load(I, 416), p = cut.cavity_plane(), shown = n;
      mem(cut.cavity_answers(), 1536).set(B.subarray(256, 1792));
      new Int32Array(cut.memory.buffer, cut.cavity_answers() + 1408, 1)[0] = law;
      mem(p, 256).set(T.subarray(0, 256)); mem(p + 512, 64).set(T.subarray(512, 576));
      cut.cavity_clear(D[144], D[145]);
      const by = Atomics.exchange(D, 146, 0); if (by) cut.cavity_wheel(by);
      for (let i = 0; i < 3; i++) for (; keys[i] !== D[147 + i]; keys[i]++) cut.cavity_key(i - 1);
      const did = cut.cavity_cut(us, k);
      T.set(mem(p + 256, 256), 256);
      for (let i = cut.cavity_told(); i--;) { const q = cut.cavity_told_node(i), m = cut.cavity_text_n(q); T.set(mem(cut.cavity_text(q), m), 1024 + 96 * q); D[176 + q] = m; Atomics.add(D, 160 + q, 1); }
      D[154] = cut.cavity_rate();
      if (did & 1) stale = true;
      if (did & 4) {
        if (stale) { stale = false; B.set(mem(cut.cavity_log(), LOG), HEAD); }
        B.set(mem(cut.cavity_called(), 128), 1792);
        Atomics.store(I, 3, I[468]); Atomics.notify(I, 3);
        here?.law(I[468]);
      }
      if (did & 2) { n++; B.set(mem(cut.cavity_ordered(), 128), ORDER + (n & 1) * 128); I[DONE] = 0; Atomics.store(I, 0, n); Atomics.notify(I, 0); here?.light(n); }
      // the lanes are already at the next frame, on the other plate, while this one goes on the glass
      const at = SPAN + (shown & 1) * 512, row = W * 4, plate = SIGHT + 4 * I[4] + (shown & 1) * H * row, put = (b) => ink.putImageData(image, 0, 0, b[0], b[1], b[2] - b[0], b[3] - b[1]);
      const area = (b) => (b[2] - b[0]) * (b[3] - b[1]);
      let box;
      for (let q = at; q < at + 4 * H / BAND; q += 4) {
        const b = I.slice(q, q + 4), [x, y, r, e] = b;
        if (!r) continue;
        I[q + 2] = 0;
        const step = r - x === W ? e * row : row;
        for (let v = y * row; v < e * row; v += step) image.data.set(B.subarray(plate + v + x * 4, plate + (step === row ? v + r * 4 : step)), v + x * 4);
        const both = box && [Math.min(box[0], x), box[1], Math.max(box[2], r), e];
        if (both && area(both) < area(box) + area(b) + 40000) box = both; else { if (box) put(box); box = b; }
      }
      if (box) put(box);
    } };
}

if (typeof document === "undefined") {
  let c, face, open = false, beat = 0, half = 0, seen = 0;
  const next = new MessageChannel(), now = () => performance.timeOrigin + performance.now();
  // the glass keeps to the screen. the page's own beat wakes it, so no clock is trusted with it, and where the screen has two beats to
  // one of the page a clock stands in for the second. seen is when the screen shows what is asked for now
  const run = (D, F) => {
    const p = D[150] / 1000, on = () => D[255] !== beat;
    if (D[151]) Atomics.wait(D, 151, 1, 200);
    else if (face.closed(60)) {
      if (!on()) { const more = ++half < D[155], t = more ? F[76] + half * p - now() : 3 * p * D[155]; if (t > 0) Atomics.wait(D, 255, beat, t); }
      if (on()) { beat = D[255]; half = 0; }
      seen = Math.max(seen, F[76] + half * p, now() - 2 * p);
      face.beat((seen * 1000) % 4294967296);
    }
    next.port2.postMessage(0);                                                             // last, so that what was drawn leaves before it
  };
  onmessage = async ({ data }) => {
    if (data.canvas) {
      const { code, canvas, desk } = data, ink = canvas.getContext("2d", { alpha: false });
      face = WebAssembly.instantiate(code).then((m) => (face = pane(ink, m.exports, desk)));
      const D = new Int32Array(desk), F = new Float64Array(desk);
      next.port1.onmessage = () => run(D, F);
      return;
    }
    if (face) { (await face).hear(data); if (data.bus && !open) { open = true; next.port2.postMessage(0); } return; }
    const [code, bus, role, j, k, w, h] = data, own = await lane(code, bus, role, j, k, w, h, c), { I } = own, at = role & 1 ? 3 : 0;
    c = own.c;
    for (let n = 0; ;) {
      Atomics.wait(I, at, n);
      if (I[1]) return;
      n = Atomics.load(I, at);
      if (at) own.law(n); else own.light(n);
    }
  };
  postMessage(0);
}
