// meter.mjs <instrument> digest N            the module's digest at date N and at arrival after the return
// meter.mjs <instrument> time W H k N...     one lane of k in this process: law a date, light a frame, at each date
import { readFileSync, readdirSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
const root = resolve(dirname(fileURLToPath(import.meta.url)), ".."), [name, what, ...rest] = process.argv.slice(2), site = join(root, "site", name);
const c = new WebAssembly.Instance(new WebAssembly.Module(readFileSync(join(site, readdirSync(site).find((f) => f.endsWith(".wasm")))))).exports;
c.cavity_open(64, 64, 16);
const seed = new Uint8Array(c.memory.buffer, c.cavity_ordered(), 128).slice(8, 24);
const order = () => new DataView(c.memory.buffer, c.cavity_order(), 128), answer = () => new DataView(c.memory.buffer, c.cavity_answer(), 128);
const mount = (w, h, j, k) => { if (c.cavity_mount(w, h, j, k, 3)) throw new Error("mount"); new Uint8Array(c.memory.buffer, c.cavity_order(), 128).set(seed, 8); const o = order(); o.setUint32(64, 1, true); o.setUint32(72, 12, true); o.setUint32(76, 5, true); };
const to = (d, ask) => { const o = order(); o.setBigInt64(0, BigInt(d), true); o.setUint32(68, ask, true); const a = performance.now(); c.cavity_law(); const b = performance.now(); const n = c.cavity_light(); return [b - a, performance.now() - b, n]; };
const digest = () => [16, 24].map((i) => answer().getBigUint64(i, true).toString(16).padStart(16, "0")).join("");
if (what === "digest") { mount(64, 64, 0, 1); to(+rest[0], 2); const a = digest(), f = answer().getUint32(4, true); to(0, 2); console.log(a, digest(), "faults", f + answer().getUint32(4, true)); }
else if (what === "time") {
  const [w, h, k, ...dates] = rest.map(Number); mount(w, h, 0, k); to(0, 1); to(1, 1);
  for (const d of dates) { to(d - 13, 1); let law = 0, light = 0, n = 0; for (let i = 0; i < 12; i++) { const t = to(d - 12 + i + 1, 1); law += t[0]; light += t[1]; n += t[2]; } console.log(`date ${d}: law ${(law / 12).toFixed(2)} ms a date, light ${(light / 12).toFixed(2)} ms a frame on lane 0 of ${k}, ${n / 12 | 0} observers changed, memory ${(c.memory.buffer.byteLength / 1e6).toFixed(0)} MB`); }
}
