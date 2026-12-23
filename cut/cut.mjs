// the cut: hands in as integers, bytes on glass. the clock, the shell and every number stand in the module.
const HEAD = 4096, LOG = 262144, SIGHT = HEAD + LOG;
const glass = document.getElementById("glass"), ink = glass.getContext("2d", { alpha: false });
const own = self.crossOriginIsolated === true && typeof SharedArrayBuffer === "function";
const code = await WebAssembly.compileStreaming(fetch(glass.dataset.law));
const cut = (await WebAssembly.instantiate(code)).exports;
const view = (p, n) => new Uint8Array(cut.memory.buffer, p, n);
const letters = new TextDecoder(), say = (p, n) => letters.decode(view(p, n));
const told = [];
for (const e of document.querySelectorAll("[data-t]")) told[e.dataset.t] = (s) => { e.firstChild.data = s; };
for (const e of document.querySelectorAll("[data-s]")) told[e.dataset.s] = (s) => { e.style.transform = s; };

const cores = navigator.hardwareConcurrency || 2, room = cut.cavity_sight_room(), PLATE = SIGHT + 2 * room;
const crew = [];
const dots = () => Math.min(devicePixelRatio, 2);          // observers a css pixel
let bus, I, B, image, here, W = 0, H = 0, number = 0, next = null, busy = true, k = 1;

// a lane whose script did not arrive is asked for again, a little later each time
function hire(j, word, wait = 250) {
  const w = crew[j] ??= new Worker(glass.dataset.lane, { type: "module" });
  w.onerror = () => { if (crew[j] === w) { w.terminate(); crew[j] = null; setTimeout(() => { if (word[1] === bus) hire(j, word, wait * 2); }, wait); } };
  w.postMessage(word);
}

async function surface(w, h, lanes) {
  busy = true; k = lanes;
  if (bus) { Atomics.store(I, 1, 1); Atomics.notify(I, 0); }
  if (w !== W || h !== H) { W = glass.width = w; H = glass.height = h; image = ink.createImageData(w, h); }
  number = 0;
  bus = new (own ? SharedArrayBuffer : ArrayBuffer)(PLATE + w * h * 4);
  I = new Int32Array(bus); B = new Uint8Array(bus); I[4] = room;
  cut.cavity_open(w, h, dots() * 16);
  if (own) for (let j = 0; j <= k; j++) hire(j, j ? [code, bus, 2, j - 1, k, w, h] : [code, bus, 1, 0, 1, w, h]);
  else here = await (await import(new URL(glass.dataset.lane, location.href))).lane(code, bus, 3, 0, 1, w, h, here?.c);
  busy = false;
}

function frame(ms) {
  requestAnimationFrame(frame);
  if (busy) return;
  if (Atomics.load(I, 2) !== (own ? k + 1 : 1) || Atomics.load(I, 416) !== number) return;
  for (let j = 0; j < k && own; j++) if (Atomics.load(I, 64 + 32 * j) !== number) return;
  if (next) { const n = next; next = null; surface(...n); return; }
  view(cut.cavity_answers(), 1536).set(B.subarray(256, 1792));
  const did = cut.cavity_cut(ms, k);
  if (did & 2) {
    const [x, y, r, b] = new Uint32Array(cut.memory.buffer, cut.cavity_rect(), 4), row = W * 4;
    image.data.set(B.subarray(PLATE + y * row, PLATE + b * row), y * row);
    ink.putImageData(image, 0, 0, x, y, r - x, b - y);
  }
  for (let i = cut.cavity_told(); i--;) { const n = cut.cavity_told_node(i); told[n]?.(say(cut.cavity_text(n), cut.cavity_text_n(n))); }
  if (did & 4) history.replaceState(null, "", `#q=${say(cut.cavity_link(), cut.cavity_link_write())}`);
  B.set(view(cut.cavity_ordered(), 128), 128);
  if (did & 1) B.set(view(cut.cavity_log(), LOG), HEAD);
  number = (number + 1) | 0;
  Atomics.store(I, 0, number); Atomics.notify(I, 0);
  if (here) here.run(number);
}

function arrive() {
  const s = new TextEncoder().encode(location.hash.slice(3));
  if (!location.hash.startsWith("#q=") || s.length > 5600) return;
  view(cut.cavity_link(), s.length).set(s);
  if (cut.cavity_arrive(s.length)) history.replaceState(null, "", location.pathname);
}

const on = (e) => +(e.target.closest?.("[data-n]")?.dataset.n ?? 1);
const hand = (phase) => (e) => {
  if (e.target.closest?.("a") || e.button > 0) return;
  if (!phase) { e.target.setPointerCapture?.(e.pointerId); e.preventDefault(); }
  const r = glass.getBoundingClientRect();
  cut.cavity_hand(e.pointerId, phase, on(e), (e.clientX - r.left) * dots(), (e.clientY - r.top) * dots());
};
addEventListener("pointerdown", hand(0), { passive: false });
addEventListener("pointermove", hand(1));
addEventListener("pointerup", hand(2));
addEventListener("pointercancel", hand(2));
addEventListener("keydown", (e) => {
  const key = { " ": 0, ArrowLeft: -1, ArrowRight: 1 }[e.key];
  if (key === undefined || (key === 0 && e.target.closest?.("a,button"))) return;
  e.preventDefault(); cut.cavity_key(key);
});
addEventListener("click", (e) => { if (e.detail) return; const n = on(e); if (n > 1) { cut.cavity_hand(-1, 0, n, 0, 0); cut.cavity_hand(-1, 2, n, 0, 0); } });
addEventListener("hashchange", arrive);

// one plane from edge to edge: on a phone its head stands under the status bar and its foot under the toolbar, so the
// document rests scrolled by half of what the browser covers. only the controls keep to the open part.
const plane = glass.parentElement, root = document.documentElement;
let rest = 0, still = 0;
function bleed() {
  const w = root.clientWidth, y = parseFloat(getComputedStyle(plane).minHeight), a = Math.min(screen.width, screen.height), b = Math.max(screen.width, screen.height), tall = y > w;
  const phone = CSS.supports("-webkit-touch-callout", "none") && !matchMedia("(display-mode:standalone)").matches;
  const all = navigator.maxTouchPoints > 0 && a && (phone || w === screen.width || w === screen.height) ? Math.ceil(tall ? w * b / a : w * a / b) : 0, panel = all > y ? all : 0;
  plane.style.setProperty("--panel", `${panel}px`);
  rest = panel && tall && phone ? Math.round((panel - y) / 2) : 0;
  settle();
}
const settle = () => { if ((visualViewport?.scale ?? 1) === 1 && Math.round(scrollY) !== rest) scrollTo(0, rest); };
bleed();
addEventListener("resize", bleed); addEventListener("pageshow", bleed); visualViewport?.addEventListener("resize", bleed);
addEventListener("scroll", () => { clearTimeout(still); still = setTimeout(settle, 480); }, { passive: true });

let begun = false;
new ResizeObserver(([e]) => {
  const d = devicePixelRatio > 2 ? null : e.devicePixelContentBoxSize?.[0];
  const w = d ? d.inlineSize : (e.contentRect.width * dots() + 0.5) | 0, h = d ? d.blockSize : (e.contentRect.height * dots() + 0.5) | 0;
  if (!w || !h || (begun && !next && w === W && h === H)) return;
  if (begun) { next = [w, h, k]; return; }
  begun = true;
  surface(w, h, own ? (cores > 8 ? 5 : cores > 6 ? 4 : 3) : 1).then(() => { arrive(); requestAnimationFrame(frame); });
}).observe(glass);
