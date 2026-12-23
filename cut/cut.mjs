// the cut: hands in as integers, bytes on glass. the clock, the shell and every number stand in the module.
const HEAD = 4096, LOG = 262144, SIGHT = HEAD + LOG;
const $ = (s) => document.querySelector(s), glass = $("#glass"), plane = glass.parentElement, dock = $("#dock"), root = document.documentElement;
const ink = glass.getContext("2d", { alpha: false });
const own = self.crossOriginIsolated === true && typeof SharedArrayBuffer === "function";
const code = await WebAssembly.compileStreaming(fetch(glass.dataset.law));
const cut = (await WebAssembly.instantiate(code)).exports;
const view = (p, n) => new Uint8Array(cut.memory.buffer, p, n);
const letters = new TextDecoder(), say = (p, n) => letters.decode(view(p, n));
const told = [];
for (const [key, tell] of [["t", (e, s) => { e.textContent = s; }], ["s", (e, s) => { e.style.transform = s; }], ["v", (e, s) => { e.style.setProperty("--v", s); }], ["w", (e, s) => { e.dataset.is = s; }]])
  for (const e of document.querySelectorAll(`[data-${key}]`)) told[e.dataset[key]] = (s) => tell(e, s);

const cores = navigator.hardwareConcurrency || 2, room = cut.cavity_sight_room(), PLATE = SIGHT + 4 * room;
const lanes = own ? (cores > 7 ? 5 : cores > 5 ? 4 : cores > 3 ? 3 : 2) : 1, crew = [];
let bus, I, B, image, here, W = 0, H = 0, number = 0, next = null, busy = true, stale = true, scale = 1, frames = 0, rest = 0;
// observers a css pixel: two on a phone, and never more in all than 2,560 by 1,440
const dots = () => { const d = Math.min(devicePixelRatio, 2) * scale, r = glass.getBoundingClientRect(), n = r.width * r.height * d * d; return n > 3686400 ? d * Math.sqrt(3686400 / n) : d; };

// a lane whose script did not arrive is asked for again, a little later each time
function hire(j, word, wait = 250) {
  const w = crew[j] ??= new Worker(glass.dataset.lane, { type: "module" });
  w.onerror = () => { if (crew[j] === w) { w.terminate(); crew[j] = null; setTimeout(() => { if (word[1] === bus) hire(j, word, wait * 2); }, wait); } };
  w.postMessage(word);
}
// the rows clear of the browser's bars and of the dock
const open = () => { const d = dots(), t = glass.getBoundingClientRect().top; return [rest * d, (dock.getBoundingClientRect().top - t - 40) * d]; };

async function surface(w, h) {
  busy = true;
  if (bus) { Atomics.store(I, 1, 1); Atomics.notify(I, 0); Atomics.notify(I, 3); }
  W = w; H = h; image = null; number = 0; stale = true; frames = 0;
  bus = new (own ? SharedArrayBuffer : ArrayBuffer)(PLATE + w * h * 8);
  I = new Int32Array(bus); B = new Uint8Array(bus); I[4] = room;
  cut.cavity_open(w, h, dots() * 16, ...open(), +glass.dataset.kilo);
  if (own) for (let j = 0; j <= lanes; j++) hire(j, j ? [code, bus, 2, j - 1, lanes, w, h] : [code, bus, 1, 0, 1, w, h]);
  else here = await (await import(new URL(glass.dataset.lane, location.href))).lane(code, bus, 3, 0, 1, w, h, here?.c);
  busy = false;
}

function frame(ms) {
  requestAnimationFrame(frame);
  if (busy || Atomics.load(I, 2) !== (own ? lanes + 1 : 1)) return;
  for (let j = 0; j < lanes; j++) if (Atomics.load(I, 64 + 32 * j) !== number) return;
  if (next) { const n = next; next = null; surface(...n); return; }
  const law = Atomics.load(I, 416);
  view(cut.cavity_answers(), 1536).set(B.subarray(256, 1792));
  new Int32Array(cut.memory.buffer, cut.cavity_answers() + 1408, 1)[0] = law;
  const did = cut.cavity_cut(ms, lanes), shown = number & 1;
  for (let i = cut.cavity_told(); i--;) { const n = cut.cavity_told_node(i); told[n]?.(say(cut.cavity_text(n), cut.cavity_text_n(n))); }
  B.set(view(cut.cavity_ordered(), 128), 128);
  if (did & 1) stale = true;
  if (did & 4) {
    if (stale) { stale = false; B.set(view(cut.cavity_log(), LOG), HEAD); }
    B.set(view(cut.cavity_called(), 128), 1792);
    Atomics.store(I, 3, I[468]); Atomics.notify(I, 3);
    if (here) here.law(I[468]);
  }
  if (I[52]) {
    number = (number + 1) | 0;
    Atomics.store(I, 0, number); Atomics.notify(I, 0);
    if (here) here.light(number);
  }
  // the lanes are already at the next frame, on the other plate, while this one goes on the glass
  if (did & 2) {
    if (!image) { if (glass.width !== W || glass.height !== H) { glass.width = W; glass.height = H; } image = ink.createImageData(W, H); }
    const [x, y, r, b] = new Uint32Array(cut.memory.buffer, cut.cavity_rect(), 4), row = W * 4, at = PLATE + shown * W * H * 4;
    image.data.set(B.subarray(at + y * row, at + b * row), y * row);
    ink.putImageData(image, 0, 0, x, y, r - x, b - y);
  }
  // a slower machine draws a little coarser, and only once or twice
  if (++frames === 100 && scale > 0.6) { let t = 0; for (let j = 0; j < lanes; j++) t = Math.max(t, I[64 + 32 * j + 15]); if (t > 15000) { scale *= 0.8; begin(); } }
}

function arrive() {
  const s = new TextEncoder().encode(location.hash.slice(3));
  if (!location.hash.startsWith("#q=") || s.length > 5600) return;
  view(cut.cavity_link(), s.length).set(s);
  cut.cavity_arrive(s.length);
  history.replaceState(null, "", location.pathname);          // a visit is opened once. the address stays the address
}

// one plane from edge to edge: on a phone its head stands under the status bar and its foot under the toolbar, so the
// document rests scrolled by half of what the browser covers. only the controls keep to the open part.
function bleed() {
  const w = root.clientWidth, y = parseFloat(getComputedStyle(plane).minHeight), a = Math.min(screen.width, screen.height), b = Math.max(screen.width, screen.height), tall = y > w;
  const phone = CSS.supports("-webkit-touch-callout", "none") && !matchMedia("(display-mode:standalone)").matches;
  const all = navigator.maxTouchPoints > 0 && a && (phone || w === screen.width || w === screen.height) ? Math.ceil(tall ? w * b / a : w * a / b) : 0, panel = all > y ? all : 0;
  plane.style.setProperty("--panel", `${panel}px`);
  rest = panel && tall && phone ? Math.round((panel - y) / 2) : 0;
  settle();
  if (I) cut.cavity_clear(...open());
}
const settle = () => { if ((visualViewport?.scale ?? 1) === 1 && Math.round(scrollY) !== rest) scrollTo(0, rest); };
let still = 0;
bleed();
addEventListener("resize", bleed); addEventListener("pageshow", bleed); visualViewport?.addEventListener("resize", bleed);
addEventListener("scroll", () => { clearTimeout(still); still = setTimeout(settle, 480); }, { passive: true });

// what can be done is said once, a line at a time, and each line goes when a hand has been
const hint = $("#hint"), lines = hint.dataset.say.split("|");
let line = 0, since = 0;
function hinted() {
  if (performance.now() - since < 900 || !lines[line]) return;
  since = performance.now(); hint.style.opacity = 0;
  setTimeout(() => { if (lines[++line]) { hint.textContent = lines[line]; hint.style.opacity = 1; } else hint.remove(); }, 380);
}

const on = (e) => +(e.target.closest?.("[data-n]")?.dataset.n ?? 1);
const hand = (phase) => (e) => {
  if (e.target.closest?.("a") || e.button > 0) return;
  if (!phase) { e.target.setPointerCapture?.(e.pointerId); e.preventDefault(); }
  const r = glass.getBoundingClientRect(), d = dots();
  cut.cavity_hand(e.pointerId, phase, on(e), (e.clientX - r.left) * d, (e.clientY - r.top) * d);
  if (phase === 2) hinted();
};
addEventListener("pointerdown", hand(0), { passive: false });
addEventListener("pointermove", (e) => { for (const q of e.getCoalescedEvents?.().slice(-1) ?? []) e = q; hand(1)(e); });
addEventListener("pointerup", hand(2));
addEventListener("pointercancel", hand(2));
addEventListener("contextmenu", (e) => e.preventDefault());
addEventListener("wheel", (e) => { e.preventDefault(); cut.cavity_wheel(-e.deltaY * (e.deltaMode ? 16 : 1) * (e.ctrlKey ? 600 : 120)); }, { passive: false });
// space holds the button, r turns the clock, the arrows walk it a second either way
const press = (down) => (e) => {
  if (e.metaKey || e.ctrlKey || e.altKey) return;
  const b = e.target.closest?.("button"), go = e.key === " " || (e.key === "Enter" && b?.dataset.n === "9");
  if (go && (!b || b.dataset.n === "9")) { e.preventDefault(); if (!e.repeat) { cut.cavity_hand(-2, down ? 0 : 2, 9, 0, 0); $("[data-n='9']").classList.toggle("on", down); } return; }
  const key = { r: 0, ArrowLeft: -1, ArrowRight: 1 }[e.key];
  if (down && key !== undefined) { e.preventDefault(); cut.cavity_key(key); }
};
addEventListener("keydown", press(true)); addEventListener("keyup", press(false));
addEventListener("click", (e) => { if (e.detail) return; const n = on(e); if (n > 1 && n !== 9) { cut.cavity_hand(-1, 0, n, 0, 0); cut.cavity_hand(-1, 2, n, 0, 0); } });
addEventListener("hashchange", arrive);

let begun = false;
function begin(box) {
  const d = dots(), exact = d === devicePixelRatio && box?.devicePixelContentBoxSize?.[0], r = glass.getBoundingClientRect();
  const w = exact ? exact.inlineSize : Math.round(r.width * d), h = exact ? exact.blockSize : Math.round(r.height * d);
  if (!w || !h || (begun && !next && w === W && h === H)) return;
  if (begun) { next = [w, h]; return; }
  begun = true;
  surface(w, h).then(() => { arrive(); requestAnimationFrame(frame); });
}
new ResizeObserver(([e]) => begin(e)).observe(glass);
