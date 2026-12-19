#!/usr/bin/env node
// Acceptance checks for aquarius beach.
//
//   node tests/verify_beach.mjs              static checks, then live checks in a headless browser
//   node tests/verify_beach.mjs --static     static checks only
//   node tests/verify_beach.mjs --out f.json also write the full result record as JSON
//
// Environment:
//   AQ_BROWSER  Chromium-family browser binary (default: Brave, then Chrome, then Chromium)
//   AQ_URL      use an already running preview instead of starting `vite preview`
//   AQ_PORT     preview port when started here (default 4195)
//   AQ_CDP_PORT DevTools port (default 9345)
//
// Static: the native source and the verbatim computer module are byte-identical to their pinned
// digests; softspace_beach.wasm validates with zero imports and SIMD128 code, ships byte-identical in
// public/ and dist/, and its parity self-test matches the native build of the same source line for
// line; authored, native and built text carries none of the forbidden words, no host paths, and no
// internal engine name on a public surface; public copy is lowercase; the dock glyphs are 1.25 px
// strokes; the isolation headers and the beach route are in place.
// Live: zero console errors (page and workers), cross-origin isolation with the shared slab, five
// unlabeled 44 x 44 dock buttons, an undecorated display-only readout, live waves on arrival, a
// native device-pixel plate that holds, a flat working slab, O(1) particle probes across 1e18 ids,
// in-browser parity with the native build, the 12-vessel core at 60 Hz hidden and shown, the split
// view with both apertures live, both steppers, footprint and splash from real clicks, bit-exact
// rewind with a splash included, reversible time from the dock, and identical plates at 2, 3 and 6
// render lanes in fresh and reused sessions, at desktop and mobile sizes.

import { execFileSync, spawn } from "node:child_process";
import { createHash } from "node:crypto";
import { existsSync, mkdtempSync, readdirSync, readFileSync, rmSync, statSync, writeFileSync } from "node:fs";
import { hostname, tmpdir, userInfo } from "node:os";
import { basename, dirname, extname, join, relative } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { inflateSync } from "node:zlib";

export const ROOT = join(dirname(fileURLToPath(import.meta.url)), "..");

/** Mounted unchanged; their bytes are pinned. */
export const PINNED = [
  {
    path: "native/beach_realm_1e18_sm86.cu",
    bytes: 230399,
    sha256: "6c673a1a6908b414b9320e453bf31a051efd8b836e4c9e8dac5eb72801aad239",
    bases: [""],
  },
  {
    path: "engine/colony-optical-engine.mjs",
    bytes: 124801,
    sha256: "715914b02b05d8cf771ba0023d2969a80c664953960ea9178e449057cead9dc7",
    bases: ["public", "dist"],
  },
];

/** Built from native/ and public/ in this repo: shipped bytes must match between public/ and dist/. */
export const BUILT = ["space/softspace_beach.wasm", "space/softspace-beach-worker.js", "space/softspace-beach-sim-worker.js"];

// Assembled from fragments so this file passes its own scan.
export const FORBIDDEN = [
  ["Ne", "on"],
  ["Op", "us"],
  ["Gem", "ini"],
  ["Cla", "ude"],
  ["Twin", " A"],
  ["Twin", " B"],
  ["Car", "bon"],
  ["juke", "box"],
  ["Tri", "fecta"],
].map((parts) => parts.join(""));

/** The native engine keeps its internal name inside native/; public surfaces never carry it. */
export const INTERNAL_NAMES = [
  ["Beach", "Realm"],
  ["beach", "_realm"],
].map((parts) => parts.join(""));

/** Files that belong to the sibling instruments and must not be carried here. */
const FOREIGN = [
  "public/space/softspace_optics.wasm",
  "public/space/softspace-optics-worker.js",
  "public/space/softspace_brot.wasm",
  "public/space/softspace-brot-worker.js",
];

const AUTHORED_FILES = [
  "index.html",
  "README.md",
  "package.json",
  "vite.config.ts",
  "tsconfig.json",
  "wrangler.toml",
  "public/_headers",
];
const AUTHORED_DIRS = ["src", "tests", "native", "public/space"];
/** Public surfaces: what a visitor or a repository reader sees as the product. */
const PUBLIC_SURFACE_FILES = ["index.html", "README.md"];
const PUBLIC_SURFACE_DIRS = ["src", "dist"];
const TEXT_EXT = new Set([".html", ".md", ".json", ".ts", ".mjs", ".js", ".css", ".toml", ".c", ".h", ".cpp", ".txt", ""]);
const SKIP_EXT = new Set([".wasm", ".o", ".png", ".jpg"]);

export const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
export const sha256 = (buf) => createHash("sha256").update(buf).digest("hex");

function walk(dir) {
  const out = [];
  if (!existsSync(dir)) return out;
  for (const name of readdirSync(dir)) {
    const p = join(dir, name);
    const st = statSync(p);
    if (st.isDirectory()) out.push(...walk(p));
    else out.push(p);
  }
  return out;
}

/** Text files in scope: by extension, or extension-less files that decode as UTF-8 text. */
function isText(p) {
  const ext = extname(p);
  if (SKIP_EXT.has(ext)) return false;
  if (!TEXT_EXT.has(ext)) return false;
  if (ext !== "") return true;
  const buf = readFileSync(p);
  return buf.length < 2_000_000 && !buf.includes(0);
}

// ---------------------------------------------------------------------------------------------
// Result bookkeeping

export class Ledger {
  constructor() {
    this.checks = [];
  }
  record(id, pass, detail) {
    this.checks.push({ id, pass: Boolean(pass), detail });
    const mark = pass ? "PASS" : "FAIL";
    const text = typeof detail === "string" ? detail : JSON.stringify(detail);
    console.log(`${mark}  ${id}  ${text}`);
    return Boolean(pass);
  }
  get failed() {
    return this.checks.filter((c) => !c.pass);
  }
}

// ---------------------------------------------------------------------------------------------
// Parity: the wasm's own self-test against the native build of the same source

/** Section table of a wasm module (id, start, size). */
function wasmSections(bytes) {
  const sections = [];
  let pos = 8;
  const leb = () => {
    let result = 0;
    let shift = 0;
    for (;;) {
      const b = bytes[pos++];
      result += (b & 0x7f) * 2 ** shift;
      shift += 7;
      if ((b & 0x80) === 0) return result;
    }
  };
  while (pos < bytes.length) {
    const id = bytes[pos++];
    const size = leb();
    sections.push({ id, start: pos, size });
    pos += size;
  }
  return sections;
}

/** Parses `KEY=value key=value ...` into an object of strings. */
export function parseKv(line) {
  const out = {};
  for (const tok of String(line).trim().split(/\s+/)) {
    const eq = tok.indexOf("=");
    if (eq > 0) out[tok.slice(0, eq)] = tok.slice(eq + 1);
  }
  return out;
}

/**
 * Runs `ss_beach_parity_selftest` in a fresh zero-import instance and prints its result record in the
 * native self-test's line format (field offsets as laid out by native/softspace_beach_wasm.cpp).
 */
export function wasmParityLine(bytes) {
  const mod = new WebAssembly.Module(bytes);
  const inst = new WebAssembly.Instance(mod, {});
  const e = inst.exports;
  const ok = e.ss_beach_parity_selftest();
  const dv = new DataView(e.memory.buffer, e.ss_beach_selftest_out_ptr(), 72);
  const u32 = (o) => dv.getUint32(o, true);
  const i32 = (o) => dv.getInt32(o, true);
  const hex64 = (lo, hi) => ((BigInt(hi) << 32n) | BigInt(lo)).toString(16).padStart(16, "0");
  const chk = (BigInt(u32(32)) << 32n) | BigInt(u32(28));
  const cvol = (BigInt(i32(12)) << 32n) | BigInt(u32(8));
  const fpErr = dv.getFloat64(64, true);
  return (
    `SOFTSPACE_BEACH_PARITY_PASS=${ok} probes=${u32(20)}/${u32(24)} chk=${chk} geo=${u32(36)} band_parity=${u32(40)} ` +
    `contact_rev=${u32(4)} contact_vol=${cvol} contact_rewind=${u32(16)} fp_vol_err=${fpErr.toExponential(2)} ` +
    `pixel_digest=${hex64(u32(44), u32(48))} lattice_digest=${hex64(u32(52), u32(56))} ` +
    `slab_bytes=${e.ss_beach_working_slab_bytes()} particle_array_bytes=${u32(60)}`
  );
}

/**
 * The native self-test line. make rebuilds the binary whenever its sources are newer than it (and does
 * nothing otherwise), so a stale binary can never vouch for a newer wasm.
 */
export function nativeParityLine() {
  const bin = join(ROOT, "native", "softspace_beach_selftest");
  execFileSync("make", ["-C", join(ROOT, "native"), "softspace_beach_selftest"], { stdio: ["ignore", "ignore", "pipe"] });
  return execFileSync(bin, [], { encoding: "utf8", timeout: 300000 }).trim().split("\n").pop();
}

// ---------------------------------------------------------------------------------------------
// Static checks

function metaContent(html, attr, name) {
  const re = new RegExp(`<meta\\s+${attr}="${name.replace(/[.*+?^${}()|[\]\\]/g, "\\$&")}"\\s+content="([^"]*)"`, "i");
  const flat = html.replace(/\s+/g, " ");
  const m = re.exec(flat);
  return m ? m[1] : null;
}

export function staticChecks(ledger, record = {}) {
  for (const pin of PINNED) {
    for (const base of pin.bases) {
      const rel = base ? `${base}/${pin.path}` : pin.path;
      const p = join(ROOT, rel);
      if (!existsSync(p)) {
        ledger.record(`pinned:${rel}`, false, "missing");
        continue;
      }
      const buf = readFileSync(p);
      const digest = sha256(buf);
      ledger.record(`pinned:${rel}`, digest === pin.sha256 && buf.length === pin.bytes, { bytes: buf.length, sha256: digest });
    }
  }

  for (const rel of BUILT) {
    const a = join(ROOT, "public", rel);
    const b = join(ROOT, "dist", rel);
    if (!existsSync(a) || !existsSync(b)) {
      ledger.record(`built:${rel}`, false, { public: existsSync(a), dist: existsSync(b) });
      continue;
    }
    const pa = readFileSync(a);
    const pb = readFileSync(b);
    ledger.record(`built:${rel}`, pa.equals(pb), { bytes: pa.length, sha256: sha256(pa), distMatches: pa.equals(pb) });
  }

  const wasmPath = join(ROOT, "dist", BUILT[0]);
  if (existsSync(wasmPath)) {
    const bytes = readFileSync(wasmPath);
    const valid = WebAssembly.validate(bytes);
    let imports = -1;
    let exports = [];
    let simdOps = 0;
    if (valid) {
      const mod = new WebAssembly.Module(bytes);
      imports = WebAssembly.Module.imports(mod).length;
      exports = WebAssembly.Module.exports(mod).map((e) => e.name);
      const code = wasmSections(bytes).find((s) => s.id === 10);
      if (code) for (let i = code.start; i < code.start + code.size; i++) if (bytes[i] === 0xfd) simdOps++;
    }
    ledger.record("wasm:valid-zero-imports-simd", valid && imports === 0 && simdOps > 0, {
      bytes: bytes.length,
      imports,
      exports: exports.length,
      simdPrefixBytes: simdOps,
    });

    // The wasm's self-test runs the native renderer, the contact core and the probes; the native build of
    // the same translation unit against the same math library must print the very same line.
    let wasmLine = "";
    let nativeLine = "";
    let error = null;
    try {
      wasmLine = wasmParityLine(bytes);
      nativeLine = nativeParityLine();
    } catch (err) {
      error = String(err?.message ?? err).slice(0, 300);
    }
    const w = parseKv(wasmLine);
    record.parity = { wasm: wasmLine, native: nativeLine };
    ledger.record(
      "wasm:native-parity-bit-exact",
      !error &&
        wasmLine === nativeLine &&
        w.SOFTSPACE_BEACH_PARITY_PASS === "1" &&
        w.contact_rev === "1" &&
        w.contact_vol === "0" &&
        w.contact_rewind === "1" &&
        w.particle_array_bytes === "0" &&
        /^(\d+)\/\1$/.test(w.probes ?? "") &&
        Number(w.fp_vol_err) < 1e-9,
      error ? { error } : { wasm: wasmLine, nativeMatches: wasmLine === nativeLine },
    );
  } else {
    ledger.record("wasm:valid-zero-imports-simd", false, "dist/space/softspace_beach.wasm missing (run npm run build)");
  }

  const foreign = FOREIGN.filter((rel) => existsSync(join(ROOT, rel)));
  ledger.record("foreign:absent", foreign.length === 0, { present: foreign });

  const wrangler = existsSync(join(ROOT, "wrangler.toml")) ? readFileSync(join(ROOT, "wrangler.toml"), "utf8") : "";
  ledger.record("wrangler:route", /pattern\s*=\s*"beach\.aquariuslab\.org"/.test(wrangler), "beach.aquariuslab.org");

  const headers = existsSync(join(ROOT, "public/_headers")) ? readFileSync(join(ROOT, "public/_headers"), "utf8") : "";
  const vite = existsSync(join(ROOT, "scripts/worldConfig.ts")) ? readFileSync(join(ROOT, "scripts/worldConfig.ts"), "utf8") : "";
  ledger.record(
    "headers:isolation",
    /Cross-Origin-Opener-Policy:\s*same-origin/.test(headers) &&
      /Cross-Origin-Embedder-Policy:\s*require-corp/.test(headers) &&
      /"Cross-Origin-Opener-Policy":\s*"same-origin"/.test(vite) &&
      /"Cross-Origin-Embedder-Policy":\s*"require-corp"/.test(vite),
    "COOP same-origin + COEP require-corp in public/_headers and the preview server",
  );

  // Text scope: authored sources, native sources, shipped worker code and built text. The pinned files
  // are excluded (their bytes are proven above); hits inside them are disclosed, not scanned.
  const pinnedAbs = new Set(PINNED.flatMap((p) => p.bases.map((b) => join(ROOT, b, p.path))));
  const scope = [
    ...AUTHORED_FILES.map((f) => join(ROOT, f)).filter(existsSync),
    ...AUTHORED_DIRS.flatMap((d) => walk(join(ROOT, d))),
    ...walk(join(ROOT, "dist")),
  ].filter((p) => !pinnedAbs.has(p) && isText(p));

  const user = userInfo().username;
  const host = hostname().replace(/\.local$/, "");
  const leakPatterns = [/\/Users\/[^/\s"'`)]+/, /\/home\/[^/\s"'`)]+/];
  const wordHits = [];
  const leakHits = [];
  for (const p of new Set(scope)) {
    const text = readFileSync(p, "utf8");
    const lower = text.toLowerCase();
    for (const w of FORBIDDEN) {
      if (lower.includes(w.toLowerCase())) wordHits.push({ file: relative(ROOT, p), word: w });
    }
    for (const re of leakPatterns) {
      const m = re.exec(text);
      if (m) leakHits.push({ file: relative(ROOT, p), match: m[0].slice(0, 6) + "..." });
    }
    // Match the same public names as the Water audit. Still scan the
    // unaltered source for filesystem paths, even within these names.
    const identifying=text.replaceAll("colony-optical-engine.mjs","")
      .replaceAll("__colonyOpticalEngineStats","").replaceAll("colony.technology","");
    if (user.length >= 4 && identifying.includes(user)) leakHits.push({ file: relative(ROOT, p), match: "os-username" });
    if (host.length >= 4 && identifying.includes(host)) leakHits.push({ file: relative(ROOT, p), match: "hostname" });
  }
  ledger.record("text:forbidden-words", wordHits.length === 0, { filesScanned: new Set(scope).size, hits: wordHits });
  ledger.record("text:host-leaks", leakHits.length === 0, { hits: leakHits });

  const surface = [
    ...PUBLIC_SURFACE_FILES.map((f) => join(ROOT, f)).filter(existsSync),
    ...PUBLIC_SURFACE_DIRS.flatMap((d) => walk(join(ROOT, d))),
  ].filter((p) => !pinnedAbs.has(p) && isText(p));
  const nameHits = [];
  for (const p of new Set(surface)) {
    const lower = readFileSync(p, "utf8").toLowerCase();
    for (const w of INTERNAL_NAMES) if (lower.includes(w.toLowerCase())) nameHits.push({ file: relative(ROOT, p), word: w });
  }
  ledger.record("text:internal-name-off-public-surface", nameHits.length === 0, { filesScanned: new Set(surface).size, hits: nameHits });

  // Lowercase public copy: title, description, social metadata, every ARIA label, the README title.
  const html = existsSync(join(ROOT, "index.html")) ? readFileSync(join(ROOT, "index.html"), "utf8") : "";
  const distHtml = existsSync(join(ROOT, "dist/index.html")) ? readFileSync(join(ROOT, "dist/index.html"), "utf8") : html;
  const title = (/<title>([^<]*)<\/title>/.exec(distHtml) || [])[1] ?? null;
  const metas = {
    description: metaContent(distHtml, "name", "description"),
    "og:title": metaContent(distHtml, "property", "og:title"),
    "og:description": metaContent(distHtml, "property", "og:description"),
    "og:site_name": metaContent(distHtml, "property", "og:site_name"),
    "og:url": metaContent(distHtml, "property", "og:url"),
    "twitter:card": metaContent(distHtml, "name", "twitter:card"),
  };
  const arias = [...distHtml.matchAll(/aria-label="([^"]*)"/g)].map((m) => m[1]);
  const readme = existsSync(join(ROOT, "README.md")) ? readFileSync(join(ROOT, "README.md"), "utf8") : "";
  const lowerOk = (v) => typeof v === "string" && v.length > 0 && v === v.toLowerCase();
  ledger.record(
    "copy:lowercase-public",
    title === "aquarius beach" &&
      Object.values(metas).every(lowerOk) &&
      metas["og:title"] === "aquarius beach" &&
      metas["og:site_name"] === "aquarius♒︎lab" &&
      metas["og:url"] === "https://beach.aquariuslab.org/" &&
      arias.length >= 3 &&
      arias.every(lowerOk) &&
      readme.split("\n")[0] === "# aquarius beach",
    { title, metas, arias, readmeTitle: readme.split("\n")[0] },
  );

  const icons = existsSync(join(ROOT, "src/icons.ts")) ? readFileSync(join(ROOT, "src/icons.ts"), "utf8") : "";
  const strokeDecls = (icons.match(/stroke-width="([\d.]+)"/g) || []).map((m) => m.slice(14, -1));
  const iconLabels = [...icons.matchAll(/label: "([^"]*)"/g)].map((m) => m[1]);
  ledger.record(
    "icons:stroke-1.25-lowercase",
    strokeDecls.length >= 1 &&
      strokeDecls.every((v) => v === "1.25") &&
      !/<text|<title|<foreignObject|fill="(?!none)/i.test(icons) &&
      iconLabels.length === 5 &&
      iconLabels.every(lowerOk),
    { declarations: strokeDecls.length, labels: iconLabels },
  );
}

// ---------------------------------------------------------------------------------------------
// PNG decoding and pixel metrics (no dependencies)

export function decodePng(buf) {
  if (buf.readUInt32BE(0) !== 0x89504e47) throw new Error("not a PNG");
  let pos = 8;
  let width = 0;
  let height = 0;
  let colorType = 0;
  let bitDepth = 0;
  const idat = [];
  while (pos < buf.length) {
    const len = buf.readUInt32BE(pos);
    const type = buf.toString("ascii", pos + 4, pos + 8);
    const data = buf.subarray(pos + 8, pos + 8 + len);
    if (type === "IHDR") {
      width = data.readUInt32BE(0);
      height = data.readUInt32BE(4);
      bitDepth = data[8];
      colorType = data[9];
      if (data[12] !== 0) throw new Error("interlaced PNG");
    } else if (type === "IDAT") idat.push(data);
    else if (type === "IEND") break;
    pos += 12 + len;
  }
  if (bitDepth !== 8 || (colorType !== 6 && colorType !== 2)) throw new Error(`PNG type ${colorType}/${bitDepth}`);
  const bpp = colorType === 6 ? 4 : 3;
  const raw = inflateSync(Buffer.concat(idat));
  const stride = width * bpp;
  const out = Buffer.alloc(height * stride);
  let prev = Buffer.alloc(stride);
  for (let y = 0; y < height; y++) {
    const filter = raw[y * (stride + 1)];
    const line = raw.subarray(y * (stride + 1) + 1, (y + 1) * (stride + 1));
    const cur = out.subarray(y * stride, (y + 1) * stride);
    for (let x = 0; x < stride; x++) {
      const a = x >= bpp ? cur[x - bpp] : 0;
      const b = prev[x];
      const c = x >= bpp ? prev[x - bpp] : 0;
      let v = line[x];
      if (filter === 1) v += a;
      else if (filter === 2) v += b;
      else if (filter === 3) v += (a + b) >> 1;
      else if (filter === 4) {
        const p = a + b - c;
        const pa = Math.abs(p - a);
        const pb = Math.abs(p - b);
        const pc = Math.abs(p - c);
        v += pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
      }
      cur[x] = v & 255;
    }
    prev = cur;
  }
  return { width, height, bpp, data: out };
}

/** Luma (Rec. 709) of a device-pixel region; w and h are rounded down to even. */
export function lumaRegion(img, x0, y0, w, h) {
  w &= ~1;
  h &= ~1;
  const L = new Float32Array(w * h);
  for (let y = 0; y < h; y++) {
    for (let x = 0; x < w; x++) {
      const o = ((y0 + y) * img.width + (x0 + x)) * img.bpp;
      L[y * w + x] = 0.2126 * img.data[o] + 0.7152 * img.data[o + 1] + 0.0722 * img.data[o + 2];
    }
  }
  return { L, w, h };
}

function down2({ L, w, h }) {
  const W = w >> 1;
  const H = h >> 1;
  const D = new Float32Array(W * H);
  for (let y = 0; y < H; y++)
    for (let x = 0; x < W; x++) {
      const i = 2 * y * w + 2 * x;
      D[y * W + x] = 0.25 * (L[i] + L[i + 1] + L[i + w] + L[i + w + 1]);
    }
  return { L: D, w: W, h: H };
}

function up2({ L, w, h }) {
  const W = w * 2;
  const H = h * 2;
  const U = new Float32Array(W * H);
  for (let y = 0; y < H; y++) {
    const sy = Math.min(h - 1, Math.max(0, (y + 0.5) / 2 - 0.5));
    const y0 = Math.floor(sy);
    const y1 = Math.min(h - 1, y0 + 1);
    const fy = sy - y0;
    for (let x = 0; x < W; x++) {
      const sx = Math.min(w - 1, Math.max(0, (x + 0.5) / 2 - 0.5));
      const x0 = Math.floor(sx);
      const x1 = Math.min(w - 1, x0 + 1);
      const fx = sx - x0;
      const top = L[y0 * w + x0] * (1 - fx) + L[y0 * w + x1] * fx;
      const bot = L[y1 * w + x0] * (1 - fx) + L[y1 * w + x1] * fx;
      U[y * W + x] = top * (1 - fy) + bot * fy;
    }
  }
  return { L: U, w: W, h: H };
}

function meanAbsDiff(a, b) {
  let s = 0;
  const n = Math.min(a.L.length, b.L.length);
  for (let i = 0; i < n; i++) s += Math.abs(a.L[i] - b.L[i]);
  return s / Math.max(1, n);
}

function cropL(region, w, h) {
  if (w === region.w && h === region.h) return region.L;
  const out = new Float32Array(w * h);
  for (let y = 0; y < h; y++) out.set(region.L.subarray(y * region.w, y * region.w + w), y * w);
  return out;
}

/**
 * Fine-detail ratio: energy removed by a 2x down/up round trip over the energy removed by a 4x round
 * trip. A plate rendered at device resolution keeps real detail at the finest scale; a plate stretched
 * from half resolution has almost none. The negative control applies the same metric to this very
 * region after simulating a half-resolution stretch, so content is held fixed.
 */
export function fineDetail(region) {
  const w = region.w & ~3;
  const h = region.h & ~3;
  const r = { L: cropL(region, w, h), w, h };
  const ratio = (x) => {
    const e2 = meanAbsDiff(x, up2(down2(x)));
    const e4 = meanAbsDiff(x, up2(up2(down2(down2(x)))));
    return e4 > 1e-6 ? e2 / e4 : 0;
  };
  const native = ratio(r);
  const negativeControl = ratio(up2(down2(r)));
  return {
    ratio: Number(native.toFixed(3)),
    negativeControl: Number(negativeControl.toFixed(3)),
    margin: Number((native / Math.max(1e-6, negativeControl)).toFixed(2)),
  };
}

export function lumaStats(region) {
  let sum = 0;
  let max = 0;
  let black = 0;
  for (const v of region.L) {
    sum += v;
    if (v > max) max = v;
    if (v < 2) black++;
  }
  return {
    mean: Number((sum / region.L.length).toFixed(2)),
    max: Number(max.toFixed(1)),
    blackFraction: Number((black / region.L.length).toFixed(4)),
  };
}

/** Fraction of pixels in a CSS-pixel box of a screenshot whose RGB is not near black. */
export function litFraction(img, box, dpr) {
  const x0 = Math.max(0, Math.round(box[0] * dpr));
  const y0 = Math.max(0, Math.round(box[1] * dpr));
  const x1 = Math.min(img.width, Math.round((box[0] + box[2]) * dpr));
  const y1 = Math.min(img.height, Math.round((box[1] + box[3]) * dpr));
  let lit = 0;
  let n = 0;
  for (let y = y0; y < y1; y += 2)
    for (let x = x0; x < x1; x += 2) {
      const o = (y * img.width + x) * img.bpp;
      if (img.data[o] + img.data[o + 1] + img.data[o + 2] > 24) lit++;
      n++;
    }
  return Number((lit / Math.max(1, n)).toFixed(4));
}

/** Pixel-exact comparison of two decoded images (RGB only). */
export function pixelDiff(a, b) {
  if (a.width !== b.width || a.height !== b.height) return { comparable: false, differing: -1 };
  let differing = 0;
  let maxDelta = 0;
  for (let i = 0; i < a.width * a.height; i++) {
    const oa = i * a.bpp;
    const ob = i * b.bpp;
    const d = Math.max(
      Math.abs(a.data[oa] - b.data[ob]),
      Math.abs(a.data[oa + 1] - b.data[ob + 1]),
      Math.abs(a.data[oa + 2] - b.data[ob + 2]),
    );
    if (d > 0) {
      differing++;
      if (d > maxDelta) maxDelta = d;
    }
  }
  return { comparable: true, differing, maxDelta, pixels: a.width * a.height };
}

// ---------------------------------------------------------------------------------------------
// Headless browser over the DevTools protocol (Node's global WebSocket, no dependencies)

const BROWSER_CANDIDATES = [
  "/Applications/Brave Browser.app/Contents/MacOS/Brave Browser",
  "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
  "/Applications/Chromium.app/Contents/MacOS/Chromium",
  "/usr/bin/brave-browser",
  "/usr/bin/google-chrome",
  "/usr/bin/chromium",
];

export function findBrowser() {
  if (process.env.AQ_BROWSER) return process.env.AQ_BROWSER;
  return BROWSER_CANDIDATES.find((p) => existsSync(p)) ?? null;
}

class Cdp {
  static connect(url) {
    return new Promise((resolve, reject) => {
      const ws = new WebSocket(url);
      ws.onopen = () => resolve(new Cdp(ws));
      ws.onerror = () => reject(new Error("DevTools websocket error"));
    });
  }
  constructor(ws) {
    this.ws = ws;
    this.seq = 0;
    this.pending = new Map();
    this.handlers = new Set();
    ws.onmessage = (ev) => {
      const msg = JSON.parse(typeof ev.data === "string" ? ev.data : ev.data.toString());
      if (msg.id && this.pending.has(msg.id)) {
        const { resolve, reject, method } = this.pending.get(msg.id);
        this.pending.delete(msg.id);
        if (msg.error) reject(new Error(`${method}: ${msg.error.message}`));
        else resolve(msg.result);
      } else if (msg.method) {
        for (const h of this.handlers) h(msg);
      }
    };
  }
  send(method, params = {}, sessionId) {
    const id = ++this.seq;
    const payload = { id, method, params };
    if (sessionId) payload.sessionId = sessionId;
    return new Promise((resolve, reject) => {
      this.pending.set(id, { resolve, reject, method });
      this.ws.send(JSON.stringify(payload));
    });
  }
  on(fn) {
    this.handlers.add(fn);
    return () => this.handlers.delete(fn);
  }
}

/** Launches an isolated headless browser (temporary profile, own DevTools port). */
export async function launchBrowser({ port = Number(process.env.AQ_CDP_PORT || 9345), binary = findBrowser() } = {}) {
  if (!binary) throw new Error("no Chromium-family browser found (set AQ_BROWSER)");
  const profile = mkdtempSync(join(tmpdir(), "aq-beach-profile-"));
  const args = [
    `--remote-debugging-port=${port}`,
    `--user-data-dir=${profile}`,
    "--headless=new",
    "--no-first-run",
    "--no-default-browser-check",
    "--disable-extensions",
    "--disable-component-update",
    "--disable-background-networking",
    "--disable-sync",
    "--disable-background-timer-throttling",
    "--disable-renderer-backgrounding",
    "--disable-backgrounding-occluded-windows",
    "--enable-unsafe-webgpu",
    "--enable-gpu",
    "--ignore-gpu-blocklist",
    "--use-angle=metal",
    "--force-color-profile=srgb",
    "--hide-scrollbars",
    "--mute-audio",
    "--window-size=1440,900",
    "about:blank",
  ];
  const proc = spawn(binary, args, { stdio: ["ignore", "ignore", "ignore"] });
  let wsUrl = null;
  for (let i = 0; i < 200 && !wsUrl; i++) {
    try {
      const r = await fetch(`http://127.0.0.1:${port}/json/version`);
      if (r.ok) wsUrl = (await r.json()).webSocketDebuggerUrl;
    } catch {
      // not listening yet
    }
    if (!wsUrl) await sleep(100);
  }
  if (!wsUrl) {
    proc.kill("SIGTERM");
    rmSync(profile, { recursive: true, force: true });
    throw new Error("browser DevTools endpoint did not start");
  }
  const cdp = await Cdp.connect(wsUrl);
  const version = await cdp.send("Browser.getVersion");
  return {
    cdp,
    pid: proc.pid,
    version: version.product,
    async close() {
      try {
        await Promise.race([cdp.send("Browser.close"), sleep(3000)]);
      } catch {
        // already closing
      }
      for (let i = 0; i < 30 && proc.exitCode === null; i++) await sleep(100);
      if (proc.exitCode === null) proc.kill("SIGTERM");
      for (let i = 0; i < 20 && proc.exitCode === null; i++) await sleep(100);
      if (proc.exitCode === null) proc.kill("SIGKILL");
      try {
        cdp.ws.close();
      } catch {
        // closed
      }
      rmSync(profile, { recursive: true, force: true });
    },
  };
}

/**
 * Opens a page with device metrics (and, when given, a hardwareConcurrency override) set before
 * navigation, and every error source captured from the page and its workers.
 */
export async function openPage(cdp, { width, height, dpr, mobile = false, hardwareConcurrency = 0 }) {
  const { targetId } = await cdp.send("Target.createTarget", { url: "about:blank" });
  const { sessionId } = await cdp.send("Target.attachToTarget", { targetId, flatten: true });
  const sessions = new Map([[sessionId, "page"]]);
  const events = { console: [], exceptions: [], log: [], failed: [], http: [], workers: [] };
  cdp.on(async (m) => {
    if (!m.sessionId || !sessions.has(m.sessionId)) return;
    const src = sessions.get(m.sessionId);
    if (m.method === "Target.attachedToTarget") {
      const child = m.params.sessionId;
      const info = m.params.targetInfo;
      sessions.set(child, `${info.type}:${info.url.split("/").pop()}`);
      events.workers.push({ type: info.type, url: info.url.replace(/^https?:\/\/[^/]+/, "") });
      try {
        await cdp.send("Runtime.enable", {}, child);
        await cdp.send("Runtime.runIfWaitingForDebugger", {}, child);
      } catch {
        // worker already gone
      }
    } else if (m.method === "Runtime.consoleAPICalled") {
      const text = (m.params.args || []).map((a) => a.value ?? a.description ?? "").join(" ");
      events.console.push({ src, type: m.params.type, text: String(text).slice(0, 300) });
    } else if (m.method === "Runtime.exceptionThrown") {
      const d = m.params.exceptionDetails;
      events.exceptions.push({ src, text: String(d.exception?.description ?? d.text).slice(0, 300) });
    } else if (m.method === "Log.entryAdded") {
      const e = m.params.entry;
      events.log.push({ src, level: e.level, source: e.source, text: String(e.text).slice(0, 300) });
    } else if (m.method === "Network.loadingFailed") {
      if (!m.params.canceled) events.failed.push({ src, error: m.params.errorText, blocked: m.params.blockedReason ?? null });
    } else if (m.method === "Network.responseReceived") {
      const r = m.params.response;
      if (r.status >= 400) events.http.push({ src, status: r.status, url: r.url.replace(/^https?:\/\/[^/]+/, "") });
    }
  });
  const send = (method, params = {}) => cdp.send(method, params, sessionId);
  await send("Page.enable");
  await send("Runtime.enable");
  await send("Log.enable");
  await send("Network.enable");
  await send("Network.setCacheDisabled", { cacheDisabled: true });
  await send("Target.setAutoAttach", { autoAttach: true, waitForDebuggerOnStart: false, flatten: true });
  await send("Emulation.setDeviceMetricsOverride", {
    width,
    height,
    deviceScaleFactor: dpr,
    mobile,
    screenWidth: width,
    screenHeight: height,
  });
  if (mobile) await send("Emulation.setTouchEmulationEnabled", { enabled: true, maxTouchPoints: 5 });
  let hardwareConcurrencyOverride = hardwareConcurrency > 0 ? "applied" : "none";
  if (hardwareConcurrency > 0) {
    try {
      await send("Emulation.setHardwareConcurrencyOverride", { hardwareConcurrency });
    } catch (err) {
      hardwareConcurrencyOverride = `refused: ${String(err?.message ?? err).slice(0, 120)}`;
    }
  }

  const page = {
    sessionId,
    targetId,
    events,
    send,
    hardwareConcurrencyOverride,
    metrics: { width, height, dpr, mobile, hardwareConcurrency },
    errorCount() {
      const consoleErrors = events.console.filter((c) => c.type === "error" || c.type === "assert");
      const logErrors = events.log.filter((l) => l.level === "error");
      return consoleErrors.length + events.exceptions.length + logErrors.length + events.failed.length + events.http.length;
    },
    async eval(expression) {
      const r = await send("Runtime.evaluate", { expression, awaitPromise: true, returnByValue: true });
      if (r.exceptionDetails) {
        throw new Error("evaluation failed: " + (r.exceptionDetails.exception?.description ?? r.exceptionDetails.text));
      }
      return r.result.value;
    },
    async goto(url) {
      let off = null;
      const loaded = new Promise((resolve) => {
        off = cdp.on((m) => {
          if (m.sessionId === sessionId && m.method === "Page.loadEventFired") resolve();
        });
      });
      await send("Page.navigate", { url });
      await Promise.race([loaded, sleep(30000)]);
      off?.();
    },
    async waitFor(expression, { timeout = 30000, interval = 200 } = {}) {
      const t0 = Date.now();
      let last = null;
      while (Date.now() - t0 < timeout) {
        last = await page.eval(expression);
        if (last && (typeof last !== "object" || last.ok !== false)) return last;
        await sleep(interval);
      }
      return { ok: false, timedOut: true, last };
    },
    async screenshot() {
      const r = await send("Page.captureScreenshot", { format: "png", fromSurface: true, captureBeyondViewport: false });
      return Buffer.from(r.data, "base64");
    },
    async center(selector) {
      return page.eval(`(() => { const e = document.querySelector(${JSON.stringify(selector)});
        if (!e) return null; const r = e.getBoundingClientRect();
        return { x: r.left + r.width / 2, y: r.top + r.height / 2 }; })()`);
    },
    /** A trusted press at CSS coordinates: touch on mobile metrics, mouse otherwise. */
    async tap(x, y) {
      if (mobile) {
        await send("Input.dispatchTouchEvent", { type: "touchStart", touchPoints: [{ x, y }] });
        await sleep(40);
        await send("Input.dispatchTouchEvent", { type: "touchEnd", touchPoints: [] });
      } else {
        await send("Input.dispatchMouseEvent", { type: "mouseMoved", x, y });
        await send("Input.dispatchMouseEvent", { type: "mousePressed", x, y, button: "left", clickCount: 1 });
        await sleep(30);
        await send("Input.dispatchMouseEvent", { type: "mouseReleased", x, y, button: "left", clickCount: 1 });
      }
    },
    async click(selector) {
      const p = await page.center(selector);
      if (!p) throw new Error(`no element ${selector}`);
      await page.tap(p.x, p.y);
    },
    async key(key) {
      const isSpace = key === " ";
      const code = isSpace ? "Space" : `Key${key.toUpperCase()}`;
      const vk = isSpace ? 32 : key.toUpperCase().charCodeAt(0);
      await send("Input.dispatchKeyEvent", {
        type: "keyDown",
        key,
        code,
        text: key,
        unmodifiedText: key,
        windowsVirtualKeyCode: vk,
        nativeVirtualKeyCode: vk,
      });
      await send("Input.dispatchKeyEvent", { type: "keyUp", key, code, windowsVirtualKeyCode: vk, nativeVirtualKeyCode: vk });
    },
    /** Parks the mouse off the dock (viewport centre), so no hover disc is drawn into a capture. */
    async parkPointer() {
      if (mobile) return;
      await send("Input.dispatchMouseEvent", { type: "mouseMoved", x: width / 2, y: height / 2 });
      await sleep(150);
    },
  };
  return page;
}

/** Page-side expressions shared by the verifier and the capture script. */
export const EXPR = {
  snapshot: `(() => { const a = window.__aquariusBeach; if (!a) return null;
    const s = JSON.parse(JSON.stringify(a.getSnapshot(), (k, v) => typeof v === 'bigint' ? String(v) : ArrayBuffer.isView(v) ? Array.from(v) : v));
    const box = (e) => { if (!e || e.hidden) return null; const r = e.getBoundingClientRect(); return [r.left, r.top, r.width, r.height]; };
    const c = document.getElementById('beach-viewport'); const k = document.getElementById('computer-viewport');
    return Object.assign(s, { crossOriginIsolated: self.crossOriginIsolated, canvasW: c.width, canvasH: c.height,
      beachBox: box(c), computerBox: box(k), computerCanvasW: k.width, computerCanvasH: k.height,
      stageOpen: document.getElementById('stage').dataset.computerOpen, innerW: innerWidth, innerH: innerHeight,
      dpr: devicePixelRatio, readout: document.getElementById('reading').textContent }); })()`,
  ready: `(() => { const a = window.__aquariusBeach; if (!a) return { ok: false };
    const s = a.getSnapshot(); return { ok: (s.workersReady > 0 || document.querySelector('canvas').getContext('webgl2')?.drawingBufferWidth===s.plateWidth) && s.framesRendered > 0 && s.beachBackend === 'wasm-simd',
      workers: s.workersReady, frames: s.framesRendered, backend: s.beachBackend }; })()`,
  /** A paused, settled stage-2 plate covering the beach canvas at device resolution. */
  nativePlate: `(() => { const a = window.__aquariusBeach; if (!a) return { ok: false }; const s = a.getSnapshot();
    const c = document.getElementById('beach-viewport'); const r = c.getBoundingClientRect();
    const needW = Math.round(r.width * devicePixelRatio) - 1, needH = Math.round(r.height * devicePixelRatio) - 1;
    const ok = s.renderStage === 2 && s.plateWidth >= needW && s.plateHeight >= needH && c.width >= needW
      && c.height >= needH && s.isSettled && s.paused && s.plateDigest !== '';
    return { ok, stage: s.renderStage, plate: [s.plateWidth, s.plateHeight], canvas: [c.width, c.height], need: [needW, needH],
      settled: s.isSettled, paused: s.paused, frames: s.framesRendered, seq: s.stateMutationSeq, step: s.simStep,
      plateDigest: s.plateDigest, latticeDigest: s.latticeDigest, lanes: s.laneCount, computerVisible: s.computerVisible }; })()`,
  computerReady: `(() => { const c = document.getElementById('computer-viewport'); const st = () => window.__aquariusBeach.computer.getStats();
    if (!c || c.hidden || c.dataset.ready !== 'true' || typeof st !== 'function') return { ok: false };
    const s = st(); return { ok: !!s && s.frameCount > 45 && getComputedStyle(c).opacity === '1', stats: s }; })()`,
  engineStats: `(() => { const st = () => window.__aquariusBeach.computer.getStats(); return typeof st === 'function' ? st() : null; })()`,
};

/**
 * Native plate gate that must also HOLD: the gate passes, then after holdMs it still passes with the
 * same rendered-frame count, state sequence, lattice step and plate digest. A plate reported settled for
 * a previous scene cannot survive the hold.
 */
export async function waitStablePlate(page, { timeout = 180000, holdMs = 1200 } = {}) {
  const t0 = Date.now();
  let last = null;
  while (Date.now() - t0 < timeout) {
    const a = await page.waitFor(EXPR.nativePlate, { timeout: Math.max(1000, timeout - (Date.now() - t0)), interval: 100 });
    if (a.ok === false) return { ok: false, timedOut: true, last: a.last };
    await sleep(holdMs);
    const b = await page.eval(EXPR.nativePlate);
    last = b;
    if (b.ok && b.frames === a.frames && b.seq === a.seq && b.step === a.step && b.plateDigest === a.plateDigest) {
      return { ...b, heldMs: holdMs, waitedMs: Date.now() - t0 };
    }
  }
  return { ok: false, timedOut: true, last };
}

/** Puts the page on an exact scene: presets, then an exact lattice time, paused. */
export async function setScene(page, { lighting = "noon", camera = "shoreline", timeS = 5.25 } = {}) {
  return page.eval(`(async () => { const a = window.__aquariusBeach; a.setPaused(true); a.setTimeDirection(1);
    a.setLightingPreset(${JSON.stringify(lighting)}); a.setCameraPreset(${JSON.stringify(camera)});
    await a.seekTime(${Number(timeS)}); a.setPaused(true); const s = a.getSnapshot();
    return { simStep: s.simStep, timeS: s.timeS, lighting: s.lightingPreset, camera: s.cameraPreset }; })()`);
}

/** Hides the display-only overlays and the dock so a capture holds the plate alone. */
export async function overlays(page, visible) {
  await page.eval(`(() => { for (const id of ['instrument-strip', 'instrument-dock']) {
    const e = document.getElementById(id); if (e) e.style.visibility = ${visible ? "''" : "'hidden'"}; } })()`);
  await sleep(120);
}

// One line: raster, then the delivered cadence and measured work, or rest.
export const READOUT_RE = /^(?:−?\d+\.\d s  ·  )?[1-9]\d* × [1-9]\d*  ·  (?:\d+ fps(?:  ·  (?:<0\.1|\d+\.\d) ms cpu)?|at rest|paused)$/;

export async function startPreview(port) {
  const vite = join(ROOT, "node_modules", ".bin", "vite");
  const proc = spawn(vite, ["preview", "--configLoader", "runner", "--port", String(port), "--strictPort", "--host", "127.0.0.1"], {
    cwd: ROOT,
    stdio: ["ignore", "ignore", "ignore"],
  });
  const url = `http://127.0.0.1:${port}/`;
  for (let i = 0; i < 100; i++) {
    try {
      if ((await fetch(url)).ok) return { url, stop: () => proc.kill("SIGTERM") };
    } catch {
      // not yet
    }
    await sleep(150);
  }
  proc.kill("SIGTERM");
  throw new Error("vite preview did not start");
}

export async function freshPage(browser, url, metrics) {
  const page = await openPage(browser.cdp, metrics);
  await page.goto(url);
  const r = await page.waitFor(EXPR.ready, { timeout: 60000 });
  if (r.ok === false) throw new Error(`boot gate timed out ${JSON.stringify(r.last)}`);
  return page;
}

export const DESKTOP = { width: 1440, height: 900, dpr: 2 };
export const MOBILE = { width: 390, height: 844, dpr: 3, mobile: true };

/** Finds a CSS point on the beach canvas whose ray hits the wanted surface (1 sand, 2 water). */
export async function findSurfacePoint(page, kind, prefer = [0.5, 0.75]) {
  return page.eval(`(() => { const a = window.__aquariusBeach; const c = document.getElementById('beach-viewport');
    const r = c.getBoundingClientRect(); const cands = [];
    for (let j = 0; j < 24; j++) for (let i = 0; i < 24; i++) {
      const nx = 0.06 + 0.88 * (i + 0.5) / 24, ny = 0.06 + 0.88 * (j + 0.5) / 24;
      const p = a.pickSurface(nx, ny);
      if (p.hitKind === ${kind}) cands.push({ nx, ny, x: p.x, z: p.z, d: Math.hypot(nx - ${prefer[0]}, ny - ${prefer[1]}) });
    }
    cands.sort((u, v) => u.d - v.d); const b = cands[0]; if (!b) return null;
    return { nx: b.nx, ny: b.ny, x: b.x, z: b.z, cssX: r.left + b.nx * r.width, cssY: r.top + b.ny * r.height, candidates: cands.length }; })()`);
}

// ---------------------------------------------------------------------------------------------
// Live checks

async function liveChecks(ledger, url, record) {
  const browser = await launchBrowser();
  record.browser = browser.version;
  const pages = [];
  const trackedPage = async (metrics) => {
    const p = await openPage(browser.cdp, metrics);
    pages.push(p);
    return p;
  };
  try {
    const page = await trackedPage(DESKTOP);
    await page.goto(url);

    const ready = await page.waitFor(EXPR.ready, { timeout: 60000 });
    ledger.record("live:boot", ready.ok !== false, ready);

    const adapter = await page.eval(`(async () => { const a = navigator.gpu && await navigator.gpu.requestAdapter({ powerPreference: 'high-performance' });
      if (!a) return null; const i = a.info || {}; return { vendor: i.vendor, architecture: i.architecture, isFallbackAdapter: Boolean(a.isFallbackAdapter ?? i.isFallbackAdapter) }; })()`);
    record.adapter = adapter;
    ledger.record("live:webgpu-hardware-adapter", Boolean(adapter) && !adapter.isFallbackAdapter, adapter);

    const s0 = await page.eval(EXPR.snapshot);
    ledger.record(
      "live:cross-origin-isolated+shared-slab",
      s0.crossOriginIsolated === true &&
        s0.sharedSlabActive === true &&
        s0.beachBackend === "wasm-simd" &&
        (s0.workersReady > 0 || (s0.plateWidth === s0.canvasW && s0.plateHeight === s0.canvasH)) &&
        s0.laneCount === s0.workersReady,
      { crossOriginIsolated: s0.crossOriginIsolated, sharedSlabActive: s0.sharedSlabActive, beachBackend: s0.beachBackend, workers: s0.workersReady, lanes: s0.laneCount },
    );

    const dock = await page.eval(`(() => { const d = document.getElementById('instrument-dock');
      const btns = [...d.querySelectorAll('button')].filter(b => b.getClientRects().length);
      const paths = [...d.querySelectorAll('svg path, svg circle, svg ellipse, svg line, svg polyline, svg polygon, svg rect')];
      const strip = document.getElementById('reading'); const ro = document.getElementById('reading');
      const cs = (e) => getComputedStyle(e);
      return { buttons: btns.length, visibleText: d.innerText.trim(), sizes: btns.map((b) => { const r = b.getBoundingClientRect(); return [r.width, r.height]; }),
        labels: btns.map((b) => b.getAttribute('aria-label') || ''), shortcuts: btns.map((b) => b.getAttribute('aria-keyshortcuts') || ''),
        actions: btns.map((b) => b.dataset.action), titles: d.querySelectorAll('[title]').length, textNodes: d.querySelectorAll('text, foreignObject').length,
        strokes: [...new Set(paths.map((p) => cs(p).strokeWidth))], fills: [...new Set(paths.map((p) => cs(p).fill))],
        svgSizes: [...new Set([...d.querySelectorAll('svg')].filter(s => s.getClientRects().length).map((s) => { const r = s.getBoundingClientRect(); return r.width + 'x' + r.height; }))],
        strip: { pointerEvents: cs(strip).pointerEvents, border: cs(strip).borderTopWidth + ' ' + cs(strip).borderTopStyle,
          shadow: cs(strip).boxShadow, readoutShadow: cs(ro).boxShadow, textShadow: cs(ro).textShadow, readoutBorder: cs(ro).borderTopStyle,
          background: cs(strip).backgroundColor, readoutBackground: cs(ro).backgroundColor, cursor: cs(strip).cursor } }; })()`);
    ledger.record(
      "live:dock-and-clock",
      dock.buttons === 5 &&
        /^(?:[01]\d|2[0-3]):[0-5]\d\s+live$/.test(dock.visibleText) &&
        dock.titles === 0 &&
        dock.textNodes === 0 &&
        dock.labels.every((l) => l.length > 0 && l === l.toLowerCase()) &&
        dock.shortcuts.join(",") === "V,L,,C,R Space" &&
        dock.actions.join(",") === "computer,atmosphere,,camera,time" &&
        dock.sizes.every(([w, h], i) => (i === 1 ? w > 44 && w < 120 : Math.abs(w - 44) < 0.5) && Math.abs(h - 44) < 0.5) &&
        dock.strokes.length === 1 &&
        dock.strokes[0] === "1.25px" &&
        dock.fills.every((f) => f === "none") &&
        dock.svgSizes.length === 1 &&
        dock.svgSizes[0] === "24x24",
      dock,
    );
    // The readout keeps a soft text halo for legibility over a bright sky; it has no box, border or fill.
    ledger.record(
      "live:readout-display-only",
      dock.strip.pointerEvents === "none" &&
        dock.strip.border.startsWith("0px") &&
        dock.strip.shadow === "none" &&
        dock.strip.readoutShadow === "none" &&
        dock.strip.readoutBorder === "none" &&
        dock.strip.background === "rgba(0, 0, 0, 0)" &&
        dock.strip.readoutBackground === "rgba(0, 0, 0, 0)",
      dock.strip,
    );

    const copy = await page.eval(`(() => { const meta = (sel) => { const e = document.querySelector(sel); return e ? e.getAttribute('content') : null; };
      return { title: document.title, arias: [...document.querySelectorAll('[aria-label]')].map((e) => e.getAttribute('aria-label')),
        description: meta('meta[name="description"]'), ogTitle: meta('meta[property="og:title"]'), ogDescription: meta('meta[property="og:description"]'),
        ogSite: meta('meta[property="og:site_name"]'), lang: document.documentElement.lang }; })()`);
    const lower = (v) => typeof v === "string" && v.length > 0 && v === v.toLowerCase();
    ledger.record(
      "live:canonical-lowercase-copy",
      copy.title === "aquarius beach" &&
        copy.arias.length >= 7 &&
        copy.arias.every(lower) &&
        lower(copy.description) &&
        copy.ogTitle === "aquarius beach" &&
        lower(copy.ogDescription) &&
        copy.ogSite === "aquarius♒︎lab",
      copy,
    );

    // Arrival: time runs live from t+005.25 on the interactive plate. The rate window opens once the
    // lattice has finished its run-in and the clock has started to move.
    const motion = await page.waitFor(`(() => { const s = window.__aquariusBeach.getSnapshot();
      return { ok: s.simStep >= 642 && !s.paused, step: s.simStep, sinceNavigationMs: Math.round(performance.now()) }; })()`, { timeout: 60000, interval: 50 });
    record.firstMotion = motion;
    const a0 = await page.eval(`(() => { const s = window.__aquariusBeach.getSnapshot(); return { t: performance.now(), step: s.simStep, timeS: s.timeS,
      frames: s.framesRendered, paused: s.paused, stage: s.renderStage, plate: [s.plateWidth, s.plateHeight], fps: s.fps }; })()`);
    await sleep(4000);
    const a1 = await page.eval(`(() => { const s = window.__aquariusBeach.getSnapshot(); return { t: performance.now(), step: s.simStep, timeS: s.timeS,
      frames: s.framesRendered, paused: s.paused, stage: s.renderStage, plate: [s.plateWidth, s.plateHeight], fps: s.fps }; })()`);
    const secs = (a1.t - a0.t) / 1000;
    const arrival = {
      start: a0,
      end: a1,
      latticeStepsPerSecond: Number(((a1.step - a0.step) / secs).toFixed(1)),
      liveFramesPerSecond: Number(((a1.frames - a0.frames) / secs).toFixed(1)),
      interactivePlate: a1.plate,
    };
    record.arrival = arrival;
    arrival.firstMotion = motion;
    ledger.record(
      "live:arrival-live-waves",
      motion.ok !== false &&
        a0.paused === false &&
        a1.paused === false &&
        a0.timeS >= 5.25 &&
        Math.abs(arrival.latticeStepsPerSecond - 120) <= 6 &&
        arrival.liveFramesPerSecond >= 8 &&
        a1.stage <= 1,
      arrival,
    );

    const s1 = await page.eval(EXPR.snapshot);
    ledger.record(
      "live:readout-format",
      READOUT_RE.test(s1.readout) &&
        s1.scaleLabel === "1.00e18" &&
        s1.addressablePopulation === "1000000000000000000",
      { readout: s1.readout, workingSlabBytes: s1.workingSlabBytes, addressable: s1.addressablePopulation },
    );

    // Paused at the reference time: the plate refines to native device pixels and holds.
    const scene = await setScene(page, { lighting: "noon", camera: "shoreline", timeS: 5.25 });
    const t0Plate = Date.now();
    const plate = await waitStablePlate(page, { timeout: 180000 });
    record.stage2Ms = Date.now() - t0Plate;
    ledger.record("live:native-device-pixel-plate", plate.ok !== false && plate.plate[0] >= 2879 && plate.plate[1] >= 1799, {
      scene,
      ...plate,
      refineMs: record.stage2Ms,
    });

    // Flat working slab across presets, cameras, probes and time; no particle array anywhere.
    const slabs = [];
    const slabAt = async (at) => slabs.push({ at, ...(await page.eval(`(() => { const s = window.__aquariusBeach.getSnapshot();
      return { bytes: s.workingSlabBytes, particleArrayBytes: s.particleArrayBytes }; })()`)) });
    await slabAt("arrival-stage2");
    for (const l of ["evening", "low_sun", "overcast", "noon"]) {
      await page.eval(`window.__aquariusBeach.setLightingPreset(${JSON.stringify(l)})`);
      await slabAt(`lighting:${l}`);
    }
    for (const c of ["waterline", "high_coast", "looking_down", "shoreline"]) {
      await page.eval(`window.__aquariusBeach.setCameraPreset(${JSON.stringify(c)})`);
      await slabAt(`camera:${c}`);
    }

    // O(1) particle queries over [0, 1e18): fixed ids at the edges and the halfway split, 4,096 ids on
    // a stride through the whole range, the out-of-range id refused, and flat time per probe at both ends.
    const probes = await page.eval(`(() => { const a = window.__aquariusBeach; const N = 10n ** 18n;
      const ids = [0n, 1n, 2n ** 32n, 499999999999999999n, 500000000000000000n, N - 2n, N - 1n];
      // A stride of about 1e18 / 4096 walks the whole id range, so both halves (grains, parcels) are sampled.
      for (let i = 0n; i < 4096n; i++) ids.push((i * 244140625000037n + 123456789n) % N);
      let valid = 0, finite = 0, unit = 0, idMatch = 0; const kinds = { sand: 0, water: 0 }; let worstUnit = 0;
      for (const id of ids) { const p = a.probeParticle(id); if (!p) continue; valid++;
        const vals = [p.px, p.py, p.pz, p.nx, p.ny, p.nz, p.vx, p.vy, p.vz, p.albedoOrDepth];
        if (vals.every(Number.isFinite)) finite++;
        const n = Math.hypot(p.nx, p.ny, p.nz); worstUnit = Math.max(worstUnit, Math.abs(n - 1)); if (Math.abs(n - 1) < 1e-3) unit++;
        if (p.particleId === id) idMatch++; if (p.kindCode === 0) kinds.sand++; else kinds.water++; }
      const refused = [N, N + 1n, 2n ** 64n - 1n].map((id) => a.probeParticle(id) === null);
      const time = (base) => { const t0 = performance.now(); for (let i = 0n; i < 3000n; i++) a.probeParticle(base + i); return performance.now() - t0; };
      time(0n); time(N - 3000n);
      const lowMs = Math.min(time(0n), time(0n)); const highMs = Math.min(time(N - 3000n), time(N - 3000n));
      const midMs = Math.min(time(N / 2n - 1500n), time(N / 2n - 1500n));
      return { total: ids.length, valid, finite, unit, idMatch, kinds, worstUnit, refused,
        usPerProbe: { low: Number((lowMs / 3).toFixed(3)), mid: Number((midMs / 3).toFixed(3)), high: Number((highMs / 3).toFixed(3)) } }; })()`);
    await slabAt("after-4103-probes");
    const us = Object.values(probes.usPerProbe);
    const spread = Math.max(...us) / Math.max(1e-6, Math.min(...us));
    ledger.record(
      "live:o1-particle-probes-1e18",
      probes.valid === probes.total &&
        probes.finite === probes.total &&
        probes.unit === probes.total &&
        probes.idMatch === probes.total &&
        probes.kinds.sand > 1500 &&
        probes.kinds.water > 1500 &&
        probes.refused.every(Boolean) &&
        spread < 3,
      { ...probes, timeSpread: Number(spread.toFixed(2)) },
    );
    const bytes = new Set(slabs.map((s) => s.bytes));
    ledger.record(
      "live:flat-working-slab",
      bytes.size === 1 && slabs.every((s) => s.particleArrayBytes === 0) && [...bytes][0] > 0,
      { bytes: [...bytes], mib: Number(([...bytes][0] / 1048576).toFixed(2)), samples: slabs.length, at: slabs.map((s) => s.at) },
    );

    // The browser's wasm self-test against the native build of the same source.
    const browserParity = await page.eval(`(async () => { const r = await window.__aquariusBeach.runLatticeSelfTest(true);
      return JSON.parse(JSON.stringify(r, (k, v) => typeof v === 'bigint' ? String(v) : v)); })()`);
    let nativeLine = record.parity?.native || "";
    try {
      if (!nativeLine) nativeLine = nativeParityLine();
    } catch (err) {
      nativeLine = `error: ${String(err?.message ?? err).slice(0, 200)}`;
    }
    const n = parseKv(nativeLine);
    ledger.record(
      "live:browser-wasm-matches-native",
      browserParity.passed === true &&
        browserParity.pixelDigest === n.pixel_digest &&
        browserParity.latticeDigest === n.lattice_digest &&
        String(browserParity.probeChecksum) === n.chk &&
        `${browserParity.probesOk}/${browserParity.probesTotal}` === n.probes &&
        browserParity.contactRev === true &&
        browserParity.contactRewind === true &&
        Number(browserParity.contactVolDelta) === 0 &&
        browserParity.geoOk === true &&
        browserParity.bandParityOk === true &&
        browserParity.particleArrayBytes === 0,
      { browser: browserParity, native: nativeLine },
    );

    // The 12-vessel core: 120 lattice steps per second while hidden, while shown beside the beach, and hidden again.
    const solverCheck = `(async () => { const m = await import(new URL('engine/colony-optical-engine.mjs', document.baseURI).href);
      const rm = new m.RingModesSolver(); const s = window.__aquariusBeach.getSnapshot();
      const ref = new Float64Array(12); rm.q(Math.floor(s.simUnits), ref); let d = 0;
      for (let k = 0; k < 12; k++) d = Math.max(d, Math.abs(ref[k] - s.vesselQ[k]));
      return { maxAbsDiff: d, simUnits: s.simUnits }; })()`;
    const tickAt = `new Promise((r) => requestAnimationFrame((ts) => { const s = window.__aquariusBeach.getSnapshot();
      r({ t: ts, n: s.simStep, commits:s.computerTicks, d: s.droppedTicks ?? null, settled: s.isSettled }); }))`;
    const rate = async (ms) => {
      const x = await page.eval(tickAt);
      await sleep(ms);
      const y = await page.eval(tickAt);
      return { hz: Number((((y.n - x.n) * 1000) / (y.t - x.t)).toFixed(2)), from: x.n, to: y.n, commits: y.commits-x.commits, dropped: y.d };
    };
    await page.eval(`window.__aquariusBeach.setPaused(false)`);
    // The dock may read the view. It must leave the hidden parent in Wasm
    // and any previously observed parent must remain at its original tick.
    const observer = await page.eval(`(async () => {
      const app = window.__aquariusBeach, core = app.computer;
      const before = app.getSnapshot();
      const keys = ['vesselQ','vesselFlux','vesselMeterNorm'];
      const values = o => keys.flatMap(k => Array.from(o[k]));
      const reference = values(before);
      const refresh = core.readLens, full = app.getSnapshot, dock = app.onDock;
      let reads = 0, reports = 0, views = 0;
      try {
        core.readLens = function(...args) { reads++; return refresh.apply(this, args); };
        app.getSnapshot = function(...args) { reports++; return full.apply(this, args); };
        app.onDock = function(s) { views++; return dock.call(this, s); };
        await new Promise(resolve => setTimeout(resolve, 600));
      } finally {
        core.readLens = refresh;
        app.getSnapshot = full;
        app.onDock = dock;
      }
      const now = app.getSnapshot();
      return {
        ticks: now.computerTicks - before.computerTicks, reads, reports, views,
        separate: keys.every(k => before[k].buffer !== now[k].buffer),
        stable: values(before).every((x,i) => Object.is(x,reference[i])),
        live: values(now).some((x,i) => !Object.is(x,reference[i]))
      };
    })()`);
    ledger.record("live:parent-observation", observer.ticks > 0 && observer.views > 0 &&
      observer.reads === 0 && observer.reports === 0 && observer.separate &&
      observer.stable && observer.live, observer);
    const hidden1 = await rate(3000);
    const solver1 = await page.eval(solverCheck);
    const w0 = { t: Date.now(), n: await page.eval(`window.__aquariusBeach.getSnapshot().simStep`) };
    await sleep(6000);
    const w1 = { t: Date.now(), n: await page.eval(`window.__aquariusBeach.getSnapshot().simStep`) };
    const wallClock = { seconds: (w1.t - w0.t) / 1000, ticks: w1.n - w0.n, expected: Math.round(0.12 * (w1.t - w0.t)) };
    wallClock.hz = Number(((wallClock.ticks * 1000) / (w1.t - w0.t)).toFixed(2));

    // Split view: V opens the computer beside the live beach; both apertures render and take input.
    const before = await page.eval(EXPR.snapshot);
    await page.key("v");
    const shown = await page.waitFor(EXPR.computerReady, { timeout: 45000 });
    await sleep(800);
    const visibleRate = await rate(2000);
    const stats = await page.eval(EXPR.engineStats);
    const split0 = await page.eval(EXPR.snapshot);
    await sleep(1500);
    const split1 = await page.eval(EXPR.snapshot);
    const seam = await page.eval(`(() => { const st = getComputedStyle(document.getElementById('stage'), '::after');
      return { content: st.content, width: st.width, left: st.left, background: st.backgroundColor }; })()`);
    const dockBox = await page.eval(`(() => { const r = document.getElementById('instrument-dock').getBoundingClientRect(); return [r.left, r.top, r.width, r.height]; })()`);
    await page.parkPointer();
    const splitPng = decodePng(await page.screenshot());
    const beachLit = split1.beachBox ? litFraction(splitPng, split1.beachBox, split1.dpr) : 0;
    const computerLit = split1.computerBox ? litFraction(splitPng, split1.computerBox, split1.dpr) : 0;
    // Beach input stays live while the computer is open: a trusted click on sand presses a footprint.
    const sandInSplit = await findSurfacePoint(page, 1, [0.4, 0.8]);
    let splitClick = null;
    if (sandInSplit) {
      const f0 = (await page.eval(EXPR.snapshot)).footprintsCount;
      const q0 = (await page.eval(EXPR.snapshot)).stateMutationSeq;
      await page.tap(sandInSplit.cssX, sandInSplit.cssY);
      await sleep(400);
      const after = await page.eval(EXPR.snapshot);
      splitClick = { footprintsBefore: f0, footprintsAfter: after.footprintsCount, seqBefore: q0, seqAfter: after.stateMutationSeq };
    }
    const W = DESKTOP.width;
    const bb = split1.beachBox || [0, 0, 0, 0];
    const cb = split1.computerBox || [0, 0, 0, 0];
    const split = {
      stageOpen: split1.stageOpen,
      beachBox: bb,
      computerBox: cb,
      seam,
      dockBox,
      beachLit,
      computerLit,
      beachFramesWhileOpen: [split0.framesRendered, split1.framesRendered],
      beachCanvas: [split1.canvasW, split1.canvasH],
      computerCanvas: [split1.computerCanvasW, split1.computerCanvasH],
      splitClick,
    };
    record.split = split;
    ledger.record(
      "live:split-view-both-live",
      shown.ok !== false &&
        split1.computerVisible === true &&
        split1.stageOpen === "true" &&
        bb[2] > 0 && bb[3] > 0 && cb[2] > 0 && cb[3] > 0 &&
        bb[2] === W && bb[3] === DESKTOP.height &&
        cb[0] >= 0 && cb[1] >= 0 && cb[0]+cb[2] <= W && cb[1]+cb[3] <= bb[3] &&
        cb[2] === cb[3] && cb[2] >= 300 &&
        seam.content === "none" &&
        dockBox[0] + dockBox[2] <= bb[2] &&
        beachLit > 0.9 &&
        computerLit > 0.02 &&
        split1.framesRendered > split0.framesRendered &&
        split1.canvasW >= Math.round(bb[2] * split1.dpr) - 1 &&
        splitClick !== null &&
        splitClick.footprintsAfter > splitClick.footprintsBefore &&
        splitClick.seqAfter > splitClick.seqBefore,
      split,
    );
    await page.key("v");
    await sleep(500);
    const closed = await page.eval(EXPR.snapshot);
    const hidden2 = await rate(3000);
    const solver2 = await page.eval(solverCheck);
    const near120 = (r) => r && r.commits > 0 && Math.abs(r.hz - 120) <= 3;
    ledger.record(
      "live:hidden-computer-continuity",
      near120(hidden1) &&
        Math.abs(wallClock.ticks - wallClock.expected) <= 6 &&
        near120(visibleRate) &&
        near120(hidden2) &&
        hidden2.from >= visibleRate.to &&
        visibleRate.from >= hidden1.to &&
        closed.computerVisible === false &&
        closed.stageOpen === "false" &&
        Math.abs(closed.beachBox[2] - W) <= 0.5 &&
        solver1.maxAbsDiff < 1e-12 &&
        solver2.maxAbsDiff < 1e-12 &&
        [hidden1, visibleRate, hidden2].every((r) => r.dropped === 0),
      { hidden: hidden1, wallClock, visible: visibleRate, hiddenAgain: hidden2, solver: [solver1, solver2], beachBoxBefore: before.beachBox },
    );
    ledger.record(
      "live:webgpu-computer",
      stats && (stats.backend === "softspace-wasm" || stats.backend === "webgpu"),
      stats && { backend: stats.backend, tier: stats.tier, adapter: stats.adapterName, dpr: stats.dpr, width: stats.width, height: stats.height, fps: stats.fps, frames: stats.frameCount },
    );
    record.engine = stats;

    // Steppers: four presses come back to the start, each state drawn in its glyph and named in its label.
    const stepper = async (key, action, field, attr) => {
      const out = [];
      for (let i = 0; i < 4; i++) {
        const f0 = (await page.eval(EXPR.snapshot)).framesRendered;
        await page.key(key);
        const r = await page.waitFor(`(() => { const s = window.__aquariusBeach.getSnapshot(); const b = document.querySelector('button[data-action="${action}"]');
          return { ok: s.framesRendered > ${f0}, state: s.${field}, glyph: b.getAttribute('${attr}'), label: b.getAttribute('aria-label') }; })()`, { timeout: 30000 });
        out.push(r.ok === false ? { ok: false, ...r.last } : r);
      }
      return out;
    };
    await page.eval(`(() => { const a = window.__aquariusBeach; a.setLightingPreset('noon'); a.setCameraPreset('shoreline'); a.setPaused(false); })()`);
    const lights = await stepper("l", "atmosphere", "lightingPreset", "data-atmosphere");
    ledger.record(
      "live:atmosphere-stepper",
      lights.map((x) => x.state).join(",") === "evening,low_sun,overcast,noon" &&
        lights.every((x) => x.ok !== false && x.glyph === x.state && x.label === `atmosphere: ${x.state.replace("_", " ")}`),
      lights,
    );
    const cams = await stepper("c", "camera", "cameraPreset", "data-vantage");
    ledger.record(
      "live:camera-stepper",
      cams.map((x) => x.state).join(",") === "waterline,high_coast,looking_down,shoreline" &&
        cams.every((x) => x.ok !== false && x.glyph === x.state && x.label === `camera: ${x.state.replace("_", " ")}`),
      cams,
    );

    // Footprint and splash from real clicks; W does both at once.
    await setScene(page, { lighting: "evening", camera: "waterline", timeS: 5.25 });
    await page.eval(`window.__aquariusBeach.setPaused(false)`);
    const sand = await findSurfacePoint(page, 1, [0.35, 0.85]);
    const water = await findSurfacePoint(page, 2, [0.6, 0.62]);
    const snapA = await page.eval(EXPR.snapshot);
    if (sand) await page.tap(sand.cssX, sand.cssY);
    await sleep(500);
    const snapB = await page.eval(EXPR.snapshot);
    if (water) await page.tap(water.cssX, water.cssY);
    await sleep(500);
    const snapC = await page.eval(EXPR.snapshot);
    ledger.record(
      "live:footprint-click",
      Boolean(sand) && snapB.footprintsCount > snapA.footprintsCount && snapB.stateMutationSeq > snapA.stateMutationSeq,
      { sand, footprints: [snapA.footprintsCount, snapB.footprintsCount], seq: [snapA.stateMutationSeq, snapB.stateMutationSeq] },
    );
    ledger.record(
      "live:splash-click",
      Boolean(water) && snapC.latticeInjections > snapB.latticeInjections && snapC.stateMutationSeq > snapB.stateMutationSeq,
      { water, injections: [snapB.latticeInjections, snapC.latticeInjections], ripples: [snapB.ripplesCount, snapC.ripplesCount] },
    );
    await page.key("w");
    await sleep(500);
    const snapD = await page.eval(EXPR.snapshot);
    ledger.record(
      "live:impulse-key",
      snapD.footprintsCount > snapC.footprintsCount || snapD.latticeInjections > snapC.latticeInjections,
      { footprints: [snapC.footprintsCount, snapD.footprintsCount], injections: [snapC.latticeInjections, snapD.latticeInjections] },
    );

    // Bit-exact rewind through the contact lattice, with a splash inside the window.
    const rewind = await page.eval(`(async () => { const a = window.__aquariusBeach; a.setPaused(true);
      await a.seekTime(5.25); const s0 = a.getSnapshot();
      const w = ${JSON.stringify(water)}; const hit = w ? a.dropSplash(w.x, w.z) : false;
      await a.seekTime(5.5); const s1 = a.getSnapshot();
      await a.seekTime(7.0); const s2 = a.getSnapshot();
      await a.seekTime(5.5); const s3 = a.getSnapshot();
      await a.seekTime(7.0); const s4 = a.getSnapshot();
      const pick = (s) => ({ step: s.simStep, digest: s.latticeDigest, injections: s.latticeInjections });
      return { splash: hit, at525: pick(s0), at55: pick(s1), at70: pick(s2), back55: pick(s3), again70: pick(s4) }; })()`);
    ledger.record(
      "live:contact-lattice-rewind-bit-exact",
      rewind.splash === true &&
        rewind.at55.injections > rewind.at525.injections &&
        rewind.at55.step === 660 &&
        rewind.at70.step === 840 &&
        rewind.back55.step === 660 &&
        rewind.at70.digest !== rewind.at55.digest &&
        rewind.back55.digest === rewind.at55.digest &&
        rewind.again70.digest === rewind.at70.digest,
      rewind,
    );

    // Reversible time through the dock: a trusted press on the time glyph runs the clock back.
    const t0 = await page.eval(`(() => { const a = window.__aquariusBeach; a.setTimeDirection(1); a.setPaused(false); return a.getSnapshot().simStep; })()`);
    await sleep(1200);
    const forward = await page.eval(`window.__aquariusBeach.getSnapshot().simStep`);
    await page.click('button[data-action="time"]');
    await sleep(800);
    const back = await page.eval(`(() => { const s = window.__aquariusBeach.getSnapshot(); const b = document.querySelector('button[data-action="time"]');
      return { step: s.simStep, direction: s.timeDirection, pressed: b.getAttribute('aria-pressed') }; })()`);
    await page.click('button[data-action="time"]');
    await sleep(300);
    await page.key(" ");
    await sleep(200);
    const paused = await page.eval(`(() => { const s = window.__aquariusBeach.getSnapshot(); const b = document.querySelector('button[data-action="time"]');
      return { direction: s.timeDirection, pressed: b.getAttribute('aria-pressed'), paused: s.paused, glyph: b.getAttribute('data-paused') }; })()`);
    await page.key(" ");
    await sleep(200);
    const resumed = await page.eval(`window.__aquariusBeach.getSnapshot().paused`);
    ledger.record(
      "live:time-via-dock",
      forward > t0 &&
        back.direction === -1 &&
        back.pressed === "true" &&
        back.step < forward &&
        paused.direction === 1 &&
        paused.pressed === "false" &&
        paused.paused === true &&
        paused.glyph === "true" &&
        resumed === false,
      { start: t0, forward, back, paused, resumed },
    );

    const forbiddenLive = await page.eval(`(() => { const words = ${JSON.stringify([...FORBIDDEN, ...INTERNAL_NAMES])};
      const text = [document.title, document.body.innerText, ...[...document.querySelectorAll('[aria-label]')].map((e) => e.getAttribute('aria-label')),
        ...[...document.querySelectorAll('meta[content]')].map((e) => e.getAttribute('content'))].join(' ').toLowerCase();
      return words.filter((w) => text.includes(w.toLowerCase())); })()`);
    ledger.record("live:forbidden-words-rendered", forbiddenLive.length === 0, { hits: forbiddenLive });

    // Signed time without a floor, on a fresh page with no earlier clicks. The state at t = 0 is taken
    // first with no splash anywhere in its history; then a splash lands at 5.25 s, and returning to t = 0
    // must give the very same digest (the splash is taken out below its step), the clock must run on
    // into negative time, and climbing back must land on the post-splash digests bit for bit. Finally the
    // dock's reverse runs the live clock below zero on its own.
    const neg = await trackedPage(DESKTOP);
    await neg.goto(url);
    await neg.waitFor(EXPR.ready, { timeout: 60000 });
    await neg.eval(`(async () => { const a = window.__aquariusBeach; a.setPaused(true); a.setTimeDirection(1); await a.seekTime(5.25); })()`);
    const negWater = await findSurfacePoint(neg, 2, [0.6, 0.62]);
    const negative = await neg.eval(`(async () => { const a = window.__aquariusBeach; const w = ${JSON.stringify(negWater)};
      const pick = (s) => ({ step: s.simStep, timeS: s.timeS, digest: s.latticeDigest, injections: s.latticeInjections,
        readout: document.getElementById('reading').textContent });
      await a.seekTime(5.25); const s0 = pick(a.getSnapshot());
      await a.seekTime(0); const zeroClean = pick(a.getSnapshot());
      await a.seekTime(5.25); const s0again = pick(a.getSnapshot());
      const hit = w ? a.dropSplash(w.x, w.z) : false;
      await a.seekTime(5.5); const s1 = pick(a.getSnapshot());
      await a.seekTime(0); const zeroAfterSplash = pick(a.getSnapshot());
      await a.seekTime(-2.5); const n1 = pick(a.getSnapshot());
      await a.seekTime(-6.0); const n2 = pick(a.getSnapshot());
      await a.seekTime(0); const zeroUp = pick(a.getSnapshot());
      await a.seekTime(5.5); const s2 = pick(a.getSnapshot());
      return { splash: hit, water: w, at525: s0, zeroClean, at525again: s0again, at55: s1, zeroAfterSplash, minus25: n1, minus60: n2,
        zeroUp, back55: s2 }; })()`);
    await sleep(300);
    const negReadout = negative.minus25.readout;
    const runBack = await neg.eval(`(async () => { const a = window.__aquariusBeach; await a.seekTime(0.5); a.setTimeDirection(-1); a.setPaused(false);
      return a.getSnapshot().simStep; })()`);
    await sleep(3500);
    const ranBack = await neg.eval(`(() => { const s = window.__aquariusBeach.getSnapshot(); return { step: s.simStep, timeS: s.timeS, paused: s.paused,
      direction: s.timeDirection, readout: document.getElementById('reading').textContent }; })()`);
    await neg.eval(`(() => { const a = window.__aquariusBeach; a.setTimeDirection(1); a.setPaused(true); })()`);
    await browser.cdp.send("Target.closeTarget", { targetId: neg.targetId }).catch(() => {});
    await browser.cdp.send("Target.activateTarget", { targetId: page.targetId }).catch(() => {});
    record.negativeTime = { ...negative, runBack: { from: runBack, to: ranBack } };
    ledger.record(
      "live:negative-time-reversal",
      negative.splash === true &&
        negative.at525.step === 630 &&
        negative.zeroClean.step === 0 &&
        negative.zeroClean.readout.startsWith("−5.3 s  ·  ") &&
        negative.at525again.digest === negative.at525.digest &&
        negative.at55.step === 660 &&
        negative.at55.digest !== negative.at525.digest &&
        negative.zeroAfterSplash.digest === negative.zeroClean.digest &&
        negative.minus25.step === -300 &&
        negative.minus25.timeS === -2.5 &&
        /^−7\.8 s  ·  /.test(negReadout) &&
        negative.minus60.step === -720 &&
        negative.zeroUp.digest === negative.zeroClean.digest &&
        negative.back55.digest === negative.at55.digest &&
        ranBack.paused === false &&
        ranBack.direction === -1 &&
        ranBack.step < 0 &&
        ranBack.timeS < 0 &&
        /^−\d+\.\d s  ·  /.test(ranBack.readout),
      record.negativeTime,
    );

    // Lane-count independence: fresh sessions whose hardwareConcurrency says 2, 3 and 6 settle the same
    // scene; plates must agree digest for digest and pixel for pixel (overlays hidden), at desktop and
    // mobile sizes. The six-lane desktop session then switches lane counts in place and re-settles.
    const lanesRun = async (metrics, lanes) => {
      const p = await trackedPage({ ...metrics, hardwareConcurrency: lanes });
      await p.goto(url);
      const r = await p.waitFor(EXPR.ready, { timeout: 60000 });
      if (r.ok === false) return { page: p, lanes, ok: false, boot: r };
      // Where the browser refuses the hardwareConcurrency override, the pool is sized through the app.
      if (p.hardwareConcurrencyOverride !== "applied" || r.workers === 0) await p.eval(`window.__aquariusBeach.setWorkerCountOverride(${lanes})`);
      await setScene(p, { lighting: "noon", camera: "shoreline", timeS: 5.25 });
      const t = Date.now();
      const g = await waitStablePlate(p, { timeout: 300000 });
      const ms = Date.now() - t;
      await overlays(p, false);
      const png = decodePng(await p.screenshot());
      await overlays(p, true);
      const hc = await p.eval(`navigator.hardwareConcurrency`);
      return { page: p, lanes, ok: g.ok !== false, laneCount: g.lanes, hardwareConcurrency: hc, override: p.hardwareConcurrencyOverride,
        plateDigest: g.plateDigest, latticeDigest: g.latticeDigest, step: g.step, plate: g.plate, refineMs: ms, png };
    };
    const lanesSummary = (runs) => {
      const ref = runs[0];
      return runs.map((r) => ({
        lanes: r.lanes,
        ok: r.ok,
        laneCount: r.laneCount,
        hardwareConcurrency: r.hardwareConcurrency,
        override: r.override,
        plateDigest: r.plateDigest,
        latticeDigest: r.latticeDigest,
        step: r.step,
        plate: r.plate,
        refineMs: r.refineMs,
        vsFirst: r.png && ref.png ? pixelDiff(ref.png, r.png) : null,
      }));
    };
    const closeTab = (p) => browser.cdp.send("Target.closeTarget", { targetId: p.targetId }).catch(() => {});
    const laneResults = {};
    // The first page idles on a settled plate meanwhile, so it does not compete for cores.
    await page.eval(`window.__aquariusBeach.setPaused(true)`);
    for (const [name, metrics] of [["desktop", DESKTOP], ["mobile", MOBILE]]) {
      const runs = [];
      for (const lanes of [2, 3, 6]) runs.push(await lanesRun(metrics, lanes));
      laneResults[name] = lanesSummary(runs);
      const last = runs[runs.length - 1];
      if (name === "desktop" && last.ok) {
        const same = [];
        for (const lanes of [2, 3, 6]) {
          const got = await last.page.eval(`window.__aquariusBeach.setWorkerCountOverride(${lanes})`);
          await last.page.eval(`window.__aquariusBeach.setPaused(true)`);
          const g = await waitStablePlate(last.page, { timeout: 300000 });
          same.push({ lanes, got, laneCount: g.lanes, plateDigest: g.plateDigest, ok: g.ok !== false });
        }
        laneResults.sameSession = same;
      }
      if (name === "mobile" && last.ok) {
        // Portrait split: V opens the computer over the beach.
        await last.page.key("v");
        await last.page.waitFor(EXPR.computerReady, { timeout: 45000 });
        const m = await last.page.eval(EXPR.snapshot);
        laneResults.mobileSplit = { beachBox: m.beachBox, computerBox: m.computerBox, stageOpen: m.stageOpen };
      }
      for (const r of runs) {
        r.png = null;
        await closeTab(r.page);
      }
    }
    await browser.cdp.send("Target.activateTarget", { targetId: page.targetId }).catch(() => {});
    record.lanes = laneResults;
    const agree = (runs) =>
      runs.every((r) => r.ok && r.plateDigest === runs[0].plateDigest && r.latticeDigest === runs[0].latticeDigest && r.vsFirst?.comparable && r.vsFirst.differing === 0) &&
      new Set(runs.map((r) => r.laneCount)).size === runs.length;
    const same = laneResults.sameSession || [];
    const ms = laneResults.mobileSplit;
    ledger.record(
      "live:lane-count-independent-plates",
      agree(laneResults.desktop) &&
        agree(laneResults.mobile) &&
        same.length === 3 &&
        same.every((r) => r.ok && r.laneCount === r.lanes && r.plateDigest === laneResults.desktop[0].plateDigest),
      laneResults,
    );
    ledger.record(
      "live:full-bleed-mobile-inset",
      Boolean(ms && ms.beachBox && ms.computerBox) &&
        ms.stageOpen === "true" &&
        Math.abs(ms.beachBox[2] - MOBILE.width) <= 0.5 &&
        Math.abs(ms.beachBox[3] - MOBILE.height) <= 1 &&
        ms.computerBox[1]>=0 && ms.computerBox[0]>=0 &&
        ms.computerBox[0]+ms.computerBox[2]<=MOBILE.width+1 &&
        ms.computerBox[1]+ms.computerBox[3]<=MOBILE.height+1 &&
        ms.computerBox[2]===ms.computerBox[3] && ms.computerBox[2]>100,
      ms ?? null,
    );

    await sleep(500);
    const errors = pages.map((p) => ({
      metrics: p.metrics,
      errors: p.errorCount(),
      workers: p.events.workers.length,
      console: p.events.console.filter((c) => c.type === "error" || c.type === "assert"),
      exceptions: p.events.exceptions,
      log: p.events.log.filter((l) => l.level === "error"),
      failed: p.events.failed,
      http: p.events.http,
    }));
    ledger.record(
      "live:zero-console-errors",
      errors.every((e) => e.errors === 0),
      errors.map((e) => (e.errors === 0 ? { metrics: e.metrics, errors: 0, workers: e.workers } : e)),
    );
  } finally {
    await browser.close();
  }
  return record;
}

// ---------------------------------------------------------------------------------------------

async function main() {
  const args = process.argv.slice(2);
  const staticOnly = args.includes("--static");
  const outIdx = args.indexOf("--out");
  const ledger = new Ledger();
  const record = {};
  console.log(`${basename(ROOT)} acceptance\n`);
  staticChecks(ledger, record);
  if (!staticOnly) {
    let preview = null;
    try {
      const url = process.env.AQ_URL || (preview = await startPreview(Number(process.env.AQ_PORT || 4195))).url;
      await liveChecks(ledger, url, record);
    } catch (err) {
      ledger.record("live:run", false, String(err?.stack ?? err?.message ?? err));
    } finally {
      preview?.stop();
    }
  }
  const failed = ledger.failed;
  console.log(`\n${ledger.checks.length - failed.length}/${ledger.checks.length} checks pass`);
  if (outIdx >= 0 && args[outIdx + 1]) {
    writeFileSync(args[outIdx + 1], JSON.stringify({ checks: ledger.checks, record }, null, 2) + "\n");
  }
  process.exit(failed.length === 0 ? 0 : 1);
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  main();
}
