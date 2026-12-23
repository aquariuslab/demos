// the page: fingers in as places, letters out. the clock, the shell and every number stand in the module, on the thread of the glass.
const $ = (s) => document.querySelector(s), glass = $("#glass"), plane = glass.parentElement, dock = $("#dock"), quick = $("#quick"), root = document.documentElement;
const own = self.crossOriginIsolated === true && typeof SharedArrayBuffer === "function" && !!glass.transferControlToOffscreen, room = +glass.dataset.room;
// the desk: softpoint's 512 bytes and the control each finger came down on, a few words, and what the shell has said. it is written here and read there, and no message passes
const desk = new (own ? SharedArrayBuffer : ArrayBuffer)(4096), D = new Int32Array(desk), T = new Uint8Array(desk), F = new Float64Array(desk);
const letters = new TextDecoder(), seen = [], told = [];
for (const [key, tell] of [["t", (e, s) => { e.textContent = s; }], ["s", (e, s) => { e.style.transform = s; }], ["v", (e, s) => { e.style.setProperty("--v", s); }], ["w", (e, s) => { e.dataset.is = s; }]])
  for (const e of document.querySelectorAll(`[data-${key}]`)) told[e.dataset[key]] = (s) => tell(e, s);

const code = await WebAssembly.compileStreaming(fetch(glass.dataset.law)), cores = Math.max(navigator.hardwareConcurrency || 2, CSS.supports("-webkit-touch-callout", "none") && Math.min(screen.width, screen.height) < 500 ? 6 : 2), lanes = own ? Math.min(Math.max(cores - 2, 2), 10) : 1;
// a thread whose script did not arrive is asked for again, a little later each time
const hire = (wait = 250) => new Promise((ok) => { const w = new Worker(glass.dataset.lane, { type: "module" }); w.onmessage = () => ok(w); w.onerror = () => { w.terminate(); setTimeout(() => hire(wait * 2).then(ok), wait); }; });
let I, face, crew, here, W = 0, H = 0, scale = 1, rest = 0, page = 1e3 / 60, times = 1, slow = 0;
if (own) {
  [face, ...crew] = await Promise.all([...Array(lanes + 2)].map(() => hire()));
  const canvas = glass.transferControlToOffscreen();
  face.postMessage({ code, canvas, desk }, [canvas]);
} else {
  const { lane, pane } = await import(new URL(glass.dataset.lane, location.href)), p = pane(glass.getContext("2d", { alpha: false }), (await WebAssembly.instantiate(code)).exports, desk);
  face = { p, lane, postMessage: (m) => p.hear(m) };
}

// every pixel the screen has, up to as many as a 4k screen has
const dots = () => { const d = devicePixelRatio * scale, r = glass.getBoundingClientRect(), n = r.width * r.height * d * d; return Math.min(d, n > 8294400 ? d * Math.sqrt(8294400 / n) : d, 8192 / Math.max(r.width, r.height)); };
// the rows clear of the browser's bars and of the dock
const open = () => { const d = dots(), t = glass.getBoundingClientRect().top; D[144] = rest * d; D[145] = (dock.getBoundingClientRect().top - t - 40) * d; };

async function surface(w, h) {
  if (I) { Atomics.store(I, 1, 1); Atomics.notify(I, 0); Atomics.notify(I, 3); }
  const bus = new (own ? SharedArrayBuffer : ArrayBuffer)(274432 + 4 * room + w * h * 8);
  W = w; H = h; I = new Int32Array(bus); I[4] = room; I[5] = Math.ceil(h / 64); open();
  const word = { bus, w, h, k: lanes, dpr16: dots() * 16, kilo: +glass.dataset.kilo };
  if (own) { face.postMessage(word); crew.forEach((c, j) => c.postMessage(j ? [code, bus, 2, j - 1, lanes, w, h] : [code, bus, 1, 0, 1, w, h])); }
  else { const [a, b] = await Promise.all([1, 2].map((role, i) => face.lane(code, bus, role, 0, 1, w, h, here?.[i].c))); here = [a, b]; word.here = { law: a.law, light: b.light }; face.p.hear(word); }
}

let since0 = 0, count = 0;
function frame(ms) {
  requestAnimationFrame(frame);
  F[76] = performance.timeOrigin + ms; Atomics.add(D, 255, 1); Atomics.notify(D, 255);
  if (count++ % 32 === 0) {
    const p = (ms - since0) / 32;
    if (since0 && p < 40) page = p < page || p > page * 1.5 ? p : page;
    since0 = ms; D[150] = page * 1000 / times; D[155] = times;
    // a machine that for two seconds cannot draw half of what its screen can show draws a little coarser, once or twice
    slow = count > 300 && D[154] && D[154] * page / times < 450 && !document.hidden ? slow + 1 : 0;
    if (slow > 3 && scale > 0.6) { scale *= 0.8; count = 1; slow = 0; begin(); }
  }
  for (const n in told) { const v = Atomics.load(D, 160 + +n); if (v !== seen[n]) { seen[n] = v; told[n](letters.decode(T.slice(1024 + 96 * n, 1024 + 96 * n + D[176 + +n]))); } }
  if (!own && face.p.closed(0)) face.p.beat((ms * 1000) % 4294967296);
}
// safari asks a page for sixty frames a second whatever its screen can do. a scroll is carried by the screen itself, so where one is
// seen to pass more places a second than the page has frames, the screen is the faster. the glass keeps to the screen, and a
// scroll no one sees keeps the screen awake. it stands in the middle: at the head of the page safari would lay a bar over the glass
function sense() {
  const passed = new Set(), from = performance.now(), go = (y) => quick.scrollTo({ top: y, behavior: "smooth" });
  const look = () => {
    const t = performance.now() - from;
    passed.add(quick.scrollTop);
    if (t < 600) { setTimeout(look); return; }
    if (passed.size * page < 1.25 * t || times > 1) return;
    times = 2; quick.className = "on";
    let up = 0; setInterval(() => { if (!document.hidden) go((up ^= 1) * 9000); }, 260);
  };
  go(9000); setTimeout(() => go(0), 300); look();
}
if (own && "GestureEvent" in self) setTimeout(sense, 1500);
const hides = () => { Atomics.store(D, 151, +document.hidden); Atomics.notify(D, 151); };
addEventListener("visibilitychange", hides); hides();

function arrive() {
  const link = new TextEncoder().encode(location.hash.slice(3));
  if (!location.hash.startsWith("#q=") || link.length > 5600) return;
  face.postMessage({ link });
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
  open();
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

// softpoint: the page writes where each finger is, as often as the browser tells it: a place, a name, and a word whose lowest bit
// says it is down. the glass asks once a frame, and what a finger gives is the difference of its two ends, so nothing is lost between
const on = (e) => +(e.target.closest?.("[data-n]")?.dataset.n ?? 1);
const put = (name, n, x, y, pad) => {
  let f = 0;
  while (f < 64 && !(D[f + 3] & 1 && D[f + 2] === name)) f += 4;
  if (f > 63) {
    if (n < 0) return;
    for (f = 0; f < 64 && (D[f + 3] & 1 || (D[f + 3] ^ D[f + 67]) & 15);) f += 4;
    if (f > 63) return;
    D[f + 2] = name; D[128 + f / 4] = n;
  }
  D[f] = x; D[f + 1] = y;
  Atomics.store(D, f + 3, ((D[f + 3] + (D[f + 3] & 1 ? 0 : 1)) & 15) | Math.min(pad, 4095) << 4);
};
const lift = (name) => { for (let f = 0; f < 64; f += 4) if (D[f + 3] & 1 && D[f + 2] === name) Atomics.store(D, f + 3, (D[f + 3] & 65520) | ((D[f + 3] + 1) & 15)); };
const at = (e, n) => { const r = glass.getBoundingClientRect(), d = dots() * 256; put(e.pointerId, n, (e.clientX - r.left) * d, (e.clientY - r.top) * d, e.width * d / 128); };
addEventListener("pointerdown", (e) => {
  if (e.target.closest?.("a") || e.button > 0) return;
  e.target.setPointerCapture?.(e.pointerId); e.preventDefault(); at(e, on(e));
}, { passive: false });
addEventListener("pointermove", (e) => { if (e.buttons) at(e, -1); });
for (const gone of ["pointerup", "pointercancel"]) addEventListener(gone, (e) => { lift(e.pointerId); if (!e.target.closest?.("a")) hinted(); });
addEventListener("contextmenu", (e) => e.preventDefault());
addEventListener("wheel", (e) => { e.preventDefault(); Atomics.add(D, 146, -e.deltaY * (e.deltaMode ? 16 : 1) * (e.ctrlKey ? 600 : 120)); }, { passive: false });
// space holds the button, r turns the clock, the arrows walk it a second either way
const press = (down) => (e) => {
  if (e.metaKey || e.ctrlKey || e.altKey) return;
  const b = e.target.closest?.("button"), go = e.key === " " || (e.key === "Enter" && b?.dataset.n === "9");
  if (go && (!b || b.dataset.n === "9")) { e.preventDefault(); if (!e.repeat) { down ? put(-2, 9, 0, 0, 0) : lift(-2); $("[data-n='9']").classList.toggle("on", down); } return; }
  const key = { ArrowLeft: 0, r: 1, ArrowRight: 2 }[e.key];
  if (down && key !== undefined) { e.preventDefault(); Atomics.add(D, 147 + key, 1); }
};
addEventListener("keydown", press(true)); addEventListener("keyup", press(false));
addEventListener("click", (e) => { if (e.detail) return; const n = on(e); if (n > 1 && n !== 9) { put(-1, n, 0, 0, 0); lift(-1); } });
addEventListener("hashchange", arrive);

let begun = false;
async function begin(box) {
  const d = dots(), exact = d === devicePixelRatio && box?.devicePixelContentBoxSize?.[0], r = glass.getBoundingClientRect();
  const w = exact ? exact.inlineSize : Math.round(r.width * d), h = exact ? exact.blockSize : Math.round(r.height * d);
  if (!w || !h || (w === W && h === H)) return;
  await surface(w, h);
  if (!begun) { begun = true; arrive(); requestAnimationFrame(frame); }
}
new ResizeObserver(([e]) => begin(e)).observe(glass);
