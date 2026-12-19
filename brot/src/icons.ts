/**
 * Instrument dock glyphs: five 24 x 24 geometric SVGs drawn with a 1.25 px stroke and
 * rendered 1:1 (24 CSS px), so the stroke stays exactly 1.25 px at every pixel ratio.
 * No glyph contains text. Each button is named by its aria-label only.
 *
 * State lives inside the glyph:
 *   - family: only the active family's silhouette is drawn;
 *   - landmark: one nested frame per depth tier is drawn in full;
 *   - palette: the prism's active output ray is drawn in full;
 *   - the toggles (computer, time) gain the single amber hairline tick (see styles.css).
 *
 * The family silhouettes are traced from their parametric boundaries at load, so every
 * curve is the real one: the main cardioid c(t) = e^{it}/2 - e^{2it}/4 with its period-2
 * disc, the deltoid of the anti-holomorphic set, and the main component c = w - w^3 of z^3 + c.
 */

export type DockAction = "computer" | "family" | "landmark" | "palette" | "time";

export interface DockButtonSpec {
  readonly action: DockAction;
  /** Keyboard shortcut, lowercase `KeyboardEvent.key`. */
  readonly key: string;
  /** Shortcut as announced through aria-keyshortcuts. */
  readonly shortcut: string;
  readonly kind: "toggle" | "stepper";
  readonly label: string;
  readonly svg: string;
}

const open = (body: string): string =>
  `<svg viewBox="0 0 24 24" width="24" height="24" fill="none" stroke="currentColor" ` +
  `stroke-width="1.25" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true" focusable="false">` +
  body +
  `</svg>`;

type Point = readonly [number, number];

const TAU = 2 * Math.PI;
const num = (v: number): string => String(Math.round(v * 100) / 100);

/** Polyline through samples of a parametric curve; at 24 px the 0.3 px facets read as a smooth line. */
function trace(at: (t: number) => Point, t0: number, t1: number, n: number, closed: boolean): string {
  let d = "";
  const last = closed ? n - 1 : n;
  for (let i = 0; i <= last; i++) {
    const [x, y] = at(t0 + ((t1 - t0) * i) / n);
    d += `${i === 0 ? "M" : "L"}${num(x)} ${num(y)}`;
  }
  return closed ? `${d}Z` : d;
}

const circle = (cx: number, cy: number, r: number, cls = ""): string =>
  `<circle${cls ? ` class="${cls}"` : ""} cx="${num(cx)}" cy="${num(cy)}" r="${num(r)}"/>`;

const path = (d: string, cls = ""): string => `<path${cls ? ` class="${cls}"` : ""} d="${d}"/>`;

/** Main cardioid plus the period-2 disc |c + 1| = 1/4, through a complex-plane-to-glyph map. */
function mandelbrotOutline(map: (re: number, im: number) => Point, cls = ""): string {
  const cardioid = trace(
    (t) => map(Math.cos(t) / 2 - Math.cos(2 * t) / 4, Math.sin(t) / 2 - Math.sin(2 * t) / 4),
    0,
    TAU,
    96,
    true,
  );
  const [cx, cy] = map(-1, 0);
  const [ex, ey] = map(-0.75, 0);
  return path(cardioid, cls) + circle(cx, cy, Math.hypot(ex - cx, ey - cy), cls);
}

/** Mandelbrot: real axis horizontal, cusp to the right. */
const MANDELBROT = mandelbrotOutline((re, im) => [12 + (re + 0.5) * 10.4, 12 - im * 10.4]);

/** Orbit-density families are shown upright: -Re at the top, so the period-2 disc is the head. */
const upright = (scale: number) => (re: number, im: number): Point => [12 - im * scale, 12 + (re + 0.5) * scale];

/** Buddhabrot: the orbit density of the same set, shown upright with the period-2 disc as the head. */
const BUDDHABROT = mandelbrotOutline(upright(10.4));

/** Nebulabrot: the upright figure inside one ghost halo, the glow of its three escape bands. */
const NEBULABROT = mandelbrotOutline(upright(8.4)) + `<ellipse class="ghost" cx="12" cy="12" rx="8.3" ry="10.3"/>`;

/** Burning Ship: hull and three masts, upright. */
const BURNING_SHIP = path("M3.8 14.6 H20.2 L17.3 19.2 H6.7 Z") + path("M8.6 14.6 V9.2 M12 14.6 V4.4 M15.4 14.6 V7.6");

/** Live Julia: a two-armed spiral, point-symmetric about the origin like every quadratic Julia set. */
const JULIA_ARM = (phase: number) => (t: number): Point => {
  const r = 1.55 * t;
  return [12 + r * Math.cos(t + phase), 12 - r * Math.sin(t + phase)];
};
const JULIA = path(trace(JULIA_ARM(0), 0, 1.72 * Math.PI, 72, false)) + path(trace(JULIA_ARM(Math.PI), 0, 1.72 * Math.PI, 72, false));

/** Tricorn: the deltoid x = 2cos t + cos 2t, y = 2sin t - sin 2t, one cusp pointing up. */
const TRICORN = path(
  trace(
    (t) => {
      const x = 2 * Math.cos(t) + Math.cos(2 * t);
      const y = 2 * Math.sin(t) - Math.sin(2 * t);
      // Rotate so the t = 0 cusp points up, then scale the radius-3 cusps to 8.6 px.
      return [12 + y * 2.87, 12 - x * 2.87];
    },
    0,
    TAU,
    120,
    true,
  ),
);

/**
 * Multibrot z^3 + c: main component c = w - w^3 with w = (e^{it}/3)^{1/2}, cusps at +-0.385, and its
 * two period-2 components centred where c^3 + c = 0 (c = +-i), attached at +-0.770i.
 */
const MULTIBROT = (() => {
  const s = 7.1;
  const main = trace(
    (t) => {
      const m = Math.sqrt(1 / 3);
      const wr = m * Math.cos(t / 2);
      const wi = m * Math.sin(t / 2);
      // w^3 = |w|^3 e^{3it/2}
      const m3 = m * m * m;
      const cr = wr - m3 * Math.cos((3 * t) / 2);
      const ci = wi - m3 * Math.sin((3 * t) / 2);
      return [12 + cr * s, 12 - ci * s];
    },
    0,
    2 * TAU,
    144,
    true,
  );
  return path(main) + circle(12, 12 - s, 0.23 * s) + circle(12, 12 + s, 0.23 * s);
})();

/** Newton on P^1 for z^3 - 1: three basin boundaries meeting at the origin, one root in each basin. */
const NEWTON = (() => {
  let roots = "";
  let rays = "";
  for (let k = 0; k < 3; k++) {
    const b = Math.PI / 2 + (k * TAU) / 3;
    rays += `M${num(12 + 1.7 * Math.cos(b))} ${num(12 - 1.7 * Math.sin(b))}L${num(12 + 9 * Math.cos(b))} ${num(12 - 9 * Math.sin(b))}`;
    const a = b + Math.PI / 3;
    roots += circle(12 + 6.3 * Math.cos(a), 12 - 6.3 * Math.sin(a), 1.7);
  }
  return path(rays) + roots;
})();

const form = (family: string, body: string): string => `<g class="form form-${family}">${body}</g>`;

const FAMILY = open(
  form("mandelbrot", MANDELBROT) +
    form("nebulabrot", NEBULABROT) +
    form("buddhabrot", BUDDHABROT) +
    form("burning_ship", BURNING_SHIP) +
    form("julia", JULIA) +
    form("tricorn", TRICORN) +
    form("multibrot", MULTIBROT) +
    form("newton", NEWTON),
);

/** Isometric cube: the 3D computer view. */
const COMPUTER = open(
  `<path d="M12 3.6 L19.3 7.8 V16.2 L12 20.4 L4.7 16.2 V7.8 Z"/>` + `<path d="M4.7 7.8 L12 12 L19.3 7.8 M12 12 V20.4"/>`,
);

/** Viewfinder: corner brackets, then one nested frame per depth tier (1e2, 1e13, 1e30). */
const LANDMARK = open(
  path("M4 8.6 V4 H8.6 M15.4 4 H20 V8.6 M20 15.4 V20 H15.4 M8.6 20 H4 V15.4") +
    path("M7.9 7.9 H16.1 V16.1 H7.9 Z", "depth-1") +
    path("M10.3 10.3 H13.7 V13.7 H10.3 Z", "depth-2") +
    circle(12, 12, 0.3, "depth-3"),
);

/** Prism: one ray enters, four leave; the active palette's ray is drawn in full. */
const PALETTE = open(
  path("M10 4.4 L3.4 17.6 H16.6 Z") +
    path("M1.6 13.6 L6.7 11") +
    path("M13.3 11 L21.2 7.6", "ray ray-0") +
    path("M13.3 11 L21.4 11", "ray ray-1") +
    path("M13.3 11 L21.2 14.4", "ray ray-2") +
    path("M13.3 11 L20.4 17.6", "ray ray-3"),
);

/** Clockwise arrow around clock hands; mirrored while time runs backward, bars while paused. */
const TIME = open(
  `<g class="time-arc"><path d="M16.5 6.64 A7 7 0 1 1 7.5 6.64"/><path d="M4.31 6.92 L7.5 6.64 L6.67 9.73"/></g>` +
    `<path class="time-hands" d="M12 8.8 V12 L14.4 13.4"/>` +
    `<path class="time-pause" d="M10.4 9.6 V14.4 M13.6 9.6 V14.4"/>`,
);

export const DOCK_BUTTONS: readonly DockButtonSpec[] = [
  { action: "computer", key: "v", shortcut: "V", kind: "toggle", label: "12-vessel aquarius computer", svg: COMPUTER },
  { action: "family", key: "f", shortcut: "F", kind: "stepper", label: "fractal family", svg: FAMILY },
  { action: "landmark", key: "l", shortcut: "L", kind: "stepper", label: "deep landmark", svg: LANDMARK },
  { action: "palette", key: "p", shortcut: "P", kind: "stepper", label: "palette", svg: PALETTE },
  { action: "time", key: "r", shortcut: "R Space", kind: "toggle", label: "reverse time", svg: TIME },
];
