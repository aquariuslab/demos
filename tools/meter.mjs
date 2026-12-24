// meter.mjs <instrument> digest N            the module's digest at date N and at arrival after the return
// meter.mjs <instrument> link FILE...        a visit's link opened in the module, on the digest the visit left
// meter.mjs <instrument> deal W H K N        the page's own path twice in this process, N frames with hands on them: one lane, and K lanes that
//                                            come to each frame in any order or not at all and take each other's bands. both glasses show the same bytes
// meter.mjs <instrument> whole W H N         the same with one lane that is asked only what has changed, and one that draws everything every time
// meter.mjs <instrument> crew W H K N        the same with the lanes in threads of their own, each of which falls asleep at random for up to 12 ms, before a
//                                            frame or in the middle of reading it
// meter.mjs <instrument> time W H            one lane that draws every band: law a date, light a frame, at rest, in a pull, in a puff, as the lens turns
import { readFileSync, readdirSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { Worker, isMainThread, workerData } from "node:worker_threads";
if (!isMainThread) {                                                      // a lane of the crew
  globalThis.document ??= {};
  const { code, bus, role, j, k, W, H, seed } = workerData, { lane } = await import("../cut/lane.mjs"), e = (await WebAssembly.instantiate(code)).exports, I = new Int32Array(bus), bed = new Int32Array(new SharedArrayBuffer(4)), at = role & 1 ? 3 : 0;
  let rs = seed; const nap = () => { rs = (rs * 1103515245 + 12345) & 0x7fffffff; if (!at && (rs >>> 8) % 100 < 5) Atomics.wait(bed, 0, 0, (rs >>> 16) % 12); };
  const own = await lane(code, bus, role, j, k, W, H, { ...e, cavity_sight: (i) => { nap(); return e.cavity_sight(i); }, cavity_order: () => { nap(); return e.cavity_order(); } });
  for (let n = 0; ;) { Atomics.wait(I, at, n); nap(); if (I[1]) process.exit(0); n = Atomics.load(I, at); if (at) own.law(n); else own.light(n); }
}
const root = resolve(dirname(fileURLToPath(import.meta.url)), ".."), [name, what, ...rest] = process.argv.slice(2), site = join(root, "site", name);
const code = new WebAssembly.Module(readFileSync(join(site, readdirSync(site).find((f) => f.endsWith(".wasm")))));
let c = new WebAssembly.Instance(code).exports;

// the law alone, in one instance
let sight = 0;
const words = (at) => new DataView(c.memory.buffer, at(), 128), digest = () => [16, 24].map((i) => words(c.cavity_answer).getBigUint64(i, true).toString(16).padStart(16, "0")).join("");
const mount = () => { c.cavity_open(64, 64, 16, 0, 64, 0); if (c.cavity_mount(64, 64, 0, 1, 1)) throw new Error("mount"); new Uint8Array(c.memory.buffer, c.cavity_order(), 128).set(new Uint8Array(c.memory.buffer, c.cavity_called(), 128)); };
const to = (d, ask) => { const o = words(c.cavity_order); o.setBigInt64(0, BigInt(d), true); o.setUint32(68, ask, true); c.cavity_law(0); };

// the page's own path in one thread: a screen that keeps what it is given, a law lane and light lanes in any order
async function page(W, H, k, chance, crew) {
  globalThis.document ??= {};
  const { lane, pane } = await import(join(root, "cut/lane.mjs")), room = c.cavity_sight_room();
  const desk = new ArrayBuffer(4096), D = new Int32Array(desk), screen = new Uint32Array(W * H);
  D[144] = H / 14; D[145] = H * 0.8;
  const ink = { canvas: {}, createImageData: (w, h) => ({ data: new Uint8ClampedArray(w * h * 4) }), putImageData: (i, a, b, x, y, w, h) => { const s = new Uint32Array(i.data.buffer); for (let v = y; v < y + h; v++) screen.set(s.subarray(v * W + x, v * W + x + w), v * W + x); } };
  const glass = pane(ink, (await WebAssembly.instantiate(code)).exports, desk), bus = new SharedArrayBuffer(274432 + 4 * room + W * H * 8), I = new Int32Array(bus);
  I[4] = room; I[5] = Math.ceil(H / 64);
  let here;
  if (crew) for (let j = 0; j <= k; j++) new Worker(fileURLToPath(import.meta.url), { workerData: { code, bus, role: j ? 2 : 1, j: j ? j - 1 : 0, k: j ? k : 1, W, H, seed: 99 * +(process.env.SEED ?? 1) + j } });
  else {
    const law = await lane(code, bus, 1, 0, 1, W, H), all = [];
    for (let j = 0; j < k; j++) all.push(await lane(code, bus, 2, j, k, W, H));
    here = { law: law.law, light: (n) => { const come = all.map((l) => [chance(), l]).sort((a, b) => a[0] - b[0]); come.forEach(([, l], i) => { if (!i || chance() < 0.7) l.light(n); }); } };
  }
  glass.hear({ bus, w: W, h: H, k, dpr16: 32, kilo: 0, here });
  const put = (f, on, x, y) => { D[4 * f] = x * 256; D[4 * f + 1] = y * 256; if (on) { D[4 * f + 2] = 9 + f; D[128 + f] = on; D[4 * f + 3] = (D[4 * f + 3] + 1) & 15; } }, lift = (f) => { D[4 * f + 3] = (D[4 * f + 3] + 1) & 15; };
  return { D, I, screen, glass, put, lift, beat: (us) => { if (!glass.closed(crew ? 20000 : 0)) throw new Error("the frame did not close"); for (let i = 0; crew && I[416] !== I[3]; i++) { if (i > 9999) throw new Error("the law did not answer"); Atomics.wait(I, 7, 0, 2); } glass.beat(us); } };
}

if (what === "digest") { mount(); to(+rest[0], 2); const a = digest(), f = words(c.cavity_answer).getUint32(4, true); to(0, 2); console.log(a, digest(), "faults", f + words(c.cavity_answer).getUint32(4, true)); }
else if (what === "link") {
  let bad = 0;
  for (const file of rest) {
    const [link, want] = readFileSync(file, "utf8").trim().split("\n"), s = new TextEncoder().encode(link);
    c = new WebAssembly.Instance(code).exports;                          // a visitor comes to a page of his own
    c.cavity_open(64, 64, 16, 0, 64, 0);
    new Uint8Array(c.memory.buffer, c.cavity_link(), s.length).set(s);
    if (c.cavity_arrive(s.length)) throw new Error("the link does not open");
    // the visit's own date is its first word. it is walked to in the module as the page would walk to it
    mount();
    const o = words(c.cavity_order); o.setUint32(56, 1, true); o.setUint32(60, ++sight + 1000, true);
    const date = BigInt.asIntN(64, new BigUint64Array(Uint8Array.from(Buffer.from(link, "base64url")).buffer, 0, 6)[5]) - 500000000000000n;
    if (date < -100000n || date > 100000n) throw new Error(`date ${date}`);
    to(Number(date), 2);
    const got = digest(), ok = got === want && !words(c.cavity_answer).getUint32(4, true);
    bad += !ok; console.log(`${file.split("/").pop()}: date ${date}, ${got} ${ok ? "is the digest it left" : `is not ${want}  FAIL`}`);
  }
  process.exit(bad ? 1 : 0);
} else if (what === "deal" || what === "crew" || what === "whole") {
  if (what === "whole") rest.splice(2, 0, 1);
  const [W, H, K, N] = rest.map(Number); let rs = 7, us = 1e6, bad = 0, hands = 0;
  const chance = () => ((rs = (rs * 1103515245 + 12345) & 0x7fffffff) >>> 8) / 0x800000, both = [await page(W, H, 1, chance), await page(W, H, K, chance, what === "crew")], [one, many] = both, home = new Int32Array(128), half = N >> 1;
  for (let i = 0; i < N; i++) {
    us += 8333;
    for (const o of both) {
      if (i === 20) o.put(0, 9, 0, 0);                                    // the button is held, and let go
      if (i === 20 + (N >> 2)) o.lift(0);
      if (i === half) o.put(1, 1, W * 0.3, H * 0.3);                      // a finger turns the lens
      if (i > half && i < half + 24) o.put(1, 0, W * 0.3 + (i - half) * 6, H * 0.3);
      if (i === half + 24) o.lift(1);
      if (i === half + 40) o.put(2, 1, W * 0.5, H * 0.6);                 // a tap
      if (i === half + 44) o.lift(2);
      if (i === N - 40) o.D[148]++;                                       // the clock turns
      if (what === "whole" && o === many) o.I.fill(0, 2176, 2304);        // so no band is the lane's own
      o.beat(us);
    }
    for (let q = 0; q < H / 64; q++) { hands += i > 0 && home[q] !== many.I[2048 + q]; home[q] = many.I[2048 + q]; }
    let d = 0, x0 = W, x1 = 0, y0 = H, y1 = 0; for (let k = 0; k < W * H; k++) if (one.screen[k] !== many.screen[k]) { const x = k % W, y = (k - x) / W; d++; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
    if (d && bad++ < 8) console.log(`frame ${i}: ${d} observers differ, columns ${x0} to ${x1}, rows ${y0} to ${y1}, date ${one.I[448]}`);
  }
  console.log(`${W} by ${H}, ${N} frames, ${what === "whole" ? "only what has changed against everything" : `${K} lanes${what === "crew" ? " in threads that fall asleep" : ""} against one`}: ${bad} frames differ${what === "whole" ? "" : `, ${hands} bands changed hands`}${bad ? "  FAIL" : ""}`);
  process.exit(bad ? 1 : 0);
} else if (what === "time") {
  const [W, H] = rest.map(Number), o = await page(W, H, 1, () => 0); let us = 1e6;
  const go = (part, n, each) => { let light = 0, law = 0; for (let i = 0; i < n; i++) { each?.(i); us += 8333; o.beat(us); light += o.I[79] / n / 1000; law += o.I[430] / n / 1000; } if (part) console.log(`${part.padEnd(12)} light ${light.toFixed(2)} ms a frame, law ${law.toFixed(2)} ms a date`); };
  go("", 60); go("at rest", 120); o.put(0, 9, 0, 0); go("a pull", 200); o.lift(0); go("a puff", 160); o.put(1, 1, W * 0.3, H * 0.3); go("a turn", 60, (i) => o.put(1, 0, W * 0.3 + i * 4, H * 0.3));
}
