// build.mjs <instrument>: one module, one lane script, one document. every file is named by its bytes.
import { execFile, execFileSync } from "node:child_process";
import { promisify } from "node:util";
import { createHash } from "node:crypto";
import { existsSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync, copyFileSync } from "node:fs";
import { basename, dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";

const root = resolve(dirname(fileURLToPath(import.meta.url)), ".."), name = process.argv[2] ?? "smoke";
const stack = process.env.STACK ?? join(root, "stack"), site = join(root, "site", name), out = join(root, ".build");
const find = (f) => [stack, join(stack, "liquidlight/native"), join(stack, "softshell/src"), join(stack, "qbit/native"), join(stack, "pbit/src"), join(stack, "softpoint/native")].map((d) => join(d, f)).find(existsSync);
const law = readdirSync(join(root, "native")).filter((f) => f.startsWith(`${name}_`) && f.endsWith(".c"));
const cavity = ["cavity.c", "cavity_dial.c", "cavity_lens.c", "cavity_link.c", "cavity_shell.c", "cavity_shim.c"];
const cores = ["liquidlight_core.c", "softshell_core.c", "qbit.c", "softpoint.c"].map(find);
const clang = process.env.WASM_CC ?? (existsSync("/opt/homebrew/opt/llvm/bin/clang") ? "/opt/homebrew/opt/llvm/bin/clang" : "clang");
const calls = [...readFileSync(join(root, "native/cavity.c"), "utf8").matchAll(/^CV_API .*?\b(cavity_\w+)\(/gm), ...readFileSync(join(root, "native/cavity_shell.c"), "utf8").matchAll(/^CV_API .*?\b(cavity_\w+)\(/gm)].map((m) => m[1]);
mkdirSync(out, { recursive: true });
const run = promisify(execFile);
const wasm = join(out, `${name}.wasm`);
// what runs every observer is built for speed, the rest for size: the whole instrument travels in one small module
const speed = { "liquidlight_core.c": "-Os", [`${name}_law.c`]: "-Os" }, target = ["--target=wasm32", "-msimd128", "-mbulk-memory", "-nostdlib"];
const objects = await Promise.all([...[...cavity, ...law].map((f) => join(root, "native", f)), ...cores].map(async (f) => {
  const o = join(out, `${name}-${basename(f, ".c")}.o`);
  await run(clang, [...target, speed[basename(f)] ?? "-Oz", "-fno-builtin", "-fno-vectorize", "-fno-slp-vectorize", "-std=c11", "-Wall", "-Wextra", "-Werror", "-ffp-contract=off", "-ffunction-sections", "-fdata-sections",
    "-DCOLONY_CAVITY_SHIM", "-DLL_SETTLED_ONLY", `-I${join(root, "native")}`, ...[...new Set(cores.map(dirname))].map((d) => `-I${d}`), "-c", f, "-o", o]).catch((e) => { console.error(e.stderr); process.exit(1); });
  return o;
}));
execFileSync(clang, [...target, ...objects, "-Wl,--no-entry", "-Wl,--gc-sections", "-Wl,--strip-all", "-Wl,-z,stack-size=1048576", ...calls.map((c) => `-Wl,--export=${c}`), "-o", wasm], { stdio: "inherit" });
const opt = process.env.WASM_OPT ?? "wasm-opt";                                                                  // binaryen, which says the same in fewer bytes
execFileSync(opt, ["-Os", "--enable-simd", "--enable-bulk-memory", "--enable-nontrapping-float-to-int", "--enable-sign-ext", "--enable-mutable-globals", wasm, "-o", wasm], { stdio: "inherit" });
const module = new WebAssembly.Module(readFileSync(wasm)), imports = WebAssembly.Module.imports(module);
const room = (await WebAssembly.instantiate(module)).exports.cavity_sight_room();                             // the bytes of a sight, so the page can lay out the bus
if (imports.length) throw new Error(`the module imports ${imports.map((i) => i.name)}`);

const named = (file, bytes) => { const [stem, ext] = file.split(/\.(?=[^.]+$)/); return `${stem}.${createHash("sha256").update(bytes).digest("hex").slice(0, 12)}.${ext}`; };
const slim = (s) => s.split("\n").map((l) => l.replace(/\s{2,}\/\/ .*$/, "").trim()).filter((l) => l && !l.startsWith("//")).join("\n");
rmSync(site, { recursive: true, force: true }); mkdirSync(site, { recursive: true });
const law_ = readFileSync(wasm), lane = Buffer.from(slim(readFileSync(join(root, "cut/lane.mjs"), "utf8")));
const lawName = named(`${name}.wasm`, law_), laneName = named("lane.mjs", lane);
writeFileSync(join(site, lawName), law_); writeFileSync(join(site, laneName), lane);
const bare = slim(readFileSync(join(root, `cut/${name}.html`), "utf8")).replaceAll("@LAW@", lawName).replaceAll("@LANE@", laneName).replace("@ROOM@", room).replace("@FONT@", readFileSync(join(root, "cut/budmax.woff2")).toString("base64")).replace("@CUT@", () => slim(readFileSync(join(root, "cut/cut.mjs"), "utf8")) + (process.env.METER ? "\nglobalThis.__c = { D, F, get I() { return I; }, lanes, get times() { return times; }, get page() { return page; } };" : ""));
const html = bare.replace("@KB@", Math.round((Buffer.byteLength(bare) + lane.length + law_.length) / 1000));      // the page says what the whole of it weighs
writeFileSync(join(site, "index.html"), html);
writeFileSync(join(site, "_headers"), `/*
  Cross-Origin-Opener-Policy: same-origin
  Cross-Origin-Embedder-Policy: require-corp
  X-Content-Type-Options: nosniff
  Referrer-Policy: strict-origin-when-cross-origin
/
  Cross-Origin-Resource-Policy: same-origin
  Cache-Control: no-cache
/index.html
  Cross-Origin-Resource-Policy: same-origin
/*.wasm
  Cross-Origin-Resource-Policy: same-origin
  Cache-Control: public, max-age=31536000, immutable
/*.mjs
  Cross-Origin-Resource-Policy: same-origin
  Cache-Control: public, max-age=31536000, immutable
/og.jpg
  Cache-Control: public, max-age=86400
  Cross-Origin-Resource-Policy: cross-origin
/og-*.png
  Cache-Control: public, max-age=31536000, immutable
  Cross-Origin-Resource-Policy: cross-origin
`);
const og = join(root, `cut/${name}.jpg`);
if (existsSync(og)) copyFileSync(og, join(site, "og.jpg"));
const plate = join(root, `cut/${name}.png`);
if (existsSync(plate)) {
  const file = named("og.png", readFileSync(plate)).replace("og.", "og-");
  if (!html.includes("/" + file)) throw new Error("preview URL and artwork differ");
  copyFileSync(plate, join(site, file));
}
const page = Buffer.byteLength(html);
console.log(`${name}: document ${page} B, lane ${lane.length} B, module ${law_.length} B, together ${page + lane.length + law_.length} B, imports 0, exports ${WebAssembly.Module.exports(module).length}`);
