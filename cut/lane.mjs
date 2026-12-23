// a lane: one zero-import instance that holds the world, or the light of its own rows. it copies bytes and nothing else.
const HEAD = 4096, LOG = 262144, SIGHT = HEAD + LOG;
export async function lane(code, bus, role, j, k, w, h, c) {
  c ??= (await WebAssembly.instantiate(code)).exports;
  const I = new Int32Array(bus), B = new Uint8Array(bus), at = 256 + 128 * (role & 1 ? 11 : j), room = I[4], PLATE = SIGHT + 2 * room;
  const view = (p, n) => new Uint8Array(c.memory.buffer, p, n), slot = (n) => SIGHT + (n & 1) * room;
  if (c.cavity_mount(w, h, j, k, role)) throw new Error("the slab does not fit");
  let age = -1;
  Atomics.add(I, 2, 1);
  return { c, I, run(n) {
    view(c.cavity_order(), 128).set(B.subarray(128, 256));
    const t = performance.now();
    if (role & 1) {
      if (I[47] !== age) { age = I[47]; view(c.cavity_log(), LOG).set(B.subarray(HEAD, SIGHT)); }
      c.cavity_law();
      if (role === 1) { const m = c.cavity_sight_n(); I[6 + (n & 1)] = m; B.set(view(c.cavity_sight(), m), slot(n)); }
      c.cavity_spent((performance.now() - t) * 1000, 0);
    } else if (n > 1) { const s = slot(n - 1); view(c.cavity_sight(), I[6 + ((n - 1) & 1)]).set(B.subarray(s, s + I[6 + ((n - 1) & 1)])); }
    if (role & 2 && (role & 1 || n > 1)) {
      const u = performance.now();
      c.cavity_light();
      c.cavity_spent(role & 1 ? (u - t) * 1000 : 0, (performance.now() - u) * 1000);
      for (let s; (s = c.cavity_span());) { const [p, q, m] = new Uint32Array(c.memory.buffer, s, 3); B.set(view(p, m), PLATE + q); }
    }
    B.set(view(c.cavity_answer() + 4, 124), at + 4);
    if (role === 3) B.copyWithin(256, at, at + 128);
    Atomics.store(I, at >> 2, n);
  } };
}
if (typeof document === "undefined") {
  let c;
  onmessage = async ({ data: [code, bus, role, j, k, w, h] }) => {
    const own = await lane(code, bus, role, j, k, w, h, c);
    c = own.c;
    for (let n = 0; ;) {
      Atomics.wait(own.I, 0, n);
      if (own.I[1]) return;
      n = Atomics.load(own.I, 0);
      own.run(n);
    }
  };
}
