// a lane: one zero-import instance that holds the world, or the light of its own rows. it copies bytes and nothing else.
const HEAD = 4096, LOG = 262144, SIGHT = HEAD + LOG;
export async function lane(code, bus, role, j, k, w, h, c) {
  c ??= (await WebAssembly.instantiate(code)).exports;
  const I = new Int32Array(bus), B = new Uint8Array(bus), room = I[4], PLATE = SIGHT + 4 * room, have = [0, 0];
  const plate = w * h * 4;
  const view = (p, n) => new Uint8Array(c.memory.buffer, p, n), slot = (n) => SIGHT + (n & 3) * room;
  const answer = (at, n) => { B.set(view(c.cavity_answer() + 4, 124), at + 4); Atomics.store(I, at >> 2, n); };
  if (c.cavity_mount(w, h, j, k, role)) throw new Error("the slab does not fit");
  let age = -1;
  const load = (i, n) => { const s = slot(n); view(c.cavity_sight(i), I[8 + (n & 3)]).set(B.subarray(s, s + I[8 + (n & 3)])); have[i] = n; };
  Atomics.add(I, 2, 1);
  return { c, I,
    // the law goes to its date and writes one sight
    law(n) {
      const t = performance.now(), i = role & 2 ? n & 1 : 0;
      view(c.cavity_order(), 128).set(B.subarray(1792, 1920));
      if (I[463] !== age) { age = I[463]; view(c.cavity_log(), LOG).set(B.subarray(HEAD, SIGHT)); }
      c.cavity_law(i);
      if (role & 2) have[i] = n;
      else { const m = c.cavity_sight_n(); I[8 + (n & 3)] = m; B.set(view(c.cavity_sight(0), m), slot(n)); }
      c.cavity_spent((performance.now() - t) * 1000, 0);
      answer(1664, n);
    },
    // the light stands between two sights and writes its own rows
    light(n) {
      const t = performance.now(), p = I[52], q = I[53];
      view(c.cavity_order(), 128).set(B.subarray(128, 256));
      let a = have.indexOf(p), b = have.indexOf(q);
      if (a < 0) load(a = b ? 0 : 1, p);
      if (b < 0) { if (p === q) b = a; else load(b = 1 - a, q); }
      c.cavity_light(a, b);
      for (let s; (s = c.cavity_span());) { const [f, g, m] = new Uint32Array(c.memory.buffer, s, 3); B.set(view(f, m), PLATE + (n & 1) * plate + g); }
      c.cavity_spent(0, (performance.now() - t) * 1000);
      answer(256 + 128 * j, n);
    } };
}
if (typeof document === "undefined") {
  let c;
  onmessage = async ({ data: [code, bus, role, j, k, w, h] }) => {
    const own = await lane(code, bus, role, j, k, w, h, c), { I } = own, at = role & 1 ? 3 : 0;
    c = own.c;
    for (let n = 0; ;) {
      Atomics.wait(I, at, n);
      if (I[1]) return;
      n = Atomics.load(I, at);
      if (at) own.law(n); else own.light(n);
    }
  };
}
