/**
 * Instrument dock glyphs: five 24 x 24 geometric SVGs drawn with a 1.25 px stroke and
 * rendered 1:1 (24 CSS px), so the stroke stays exactly 1.25 px at every pixel ratio.
 * No glyph contains text. Each button is named by its aria-label only.
 *
 * State lives inside the glyph:
 *   - atmosphere: the sun climbs, sets or hides behind a cloud above one fixed horizon;
 *   - camera: an eye and its sightline wedge stand over one fixed beach profile, at the
 *     height and pitch of the current vantage;
 *   - the toggles (computer, time) gain the single amber hairline tick (see styles.css);
 *   - the splash glyph is a momentary action and carries no state.
 */

export type DockAction = "computer" | "atmosphere" | "camera" | "impulse" | "time";

export interface DockButtonSpec {
  readonly action: DockAction;
  /** Keyboard shortcut, lowercase `KeyboardEvent.key`. */
  readonly key: string;
  /** Shortcut as announced through aria-keyshortcuts. */
  readonly shortcut: string;
  readonly kind: "toggle" | "stepper" | "action";
  /** Lowercase accessible name; steppers append their current state. */
  readonly label: string;
  readonly svg: string;
}

type Point = readonly [number, number];

const DEG = Math.PI / 180;
const num = (v: number): string => String(Math.round(v * 100) / 100);
const pt = ([x, y]: Point): string => `${num(x)} ${num(y)}`;

const open = (body: string): string =>
  `<svg viewBox="0 0 24 24" width="24" height="24" fill="none" stroke="currentColor" ` +
  `stroke-width="1.25" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true" focusable="false">` +
  body +
  `</svg>`;

const path = (d: string, cls = ""): string => `<path${cls ? ` class="${cls}"` : ""} d="${d}"/>`;
const circle = (cx: number, cy: number, r: number, cls = ""): string =>
  `<circle${cls ? ` class="${cls}"` : ""} cx="${num(cx)}" cy="${num(cy)}" r="${num(r)}"/>`;
const group = (cls: string, body: string): string => `<g class="${cls}">${body}</g>`;

/** Short radial strokes around a centre, at the given angles (degrees, 0 = right, 90 = up). */
function rays(cx: number, cy: number, r0: number, r1: number, anglesDeg: readonly number[]): string {
  let d = "";
  for (const a of anglesDeg) {
    const c = Math.cos(a * DEG);
    const s = Math.sin(a * DEG);
    d += `M${pt([cx + r0 * c, cy - r0 * s])}L${pt([cx + r1 * c, cy - r1 * s])}`;
  }
  return path(d);
}

/** Isometric cube: the 12-vessel aquarius computer, as on every aquarius instrument. */
const COMPUTER = open(
  `<path d="M12 3.6 L19.3 7.8 V16.2 L12 20.4 L4.7 16.2 V7.8 Z"/>` + `<path d="M4.7 7.8 L12 12 L19.3 7.8 M12 12 V20.4"/>`,
);

// ---------------------------------------------------------------------------------------------
// Atmosphere: noon -> evening -> low sun -> overcast over one horizon at y = 18.

const HORIZON_Y = 18;

/**
 * Cloud outline from three lobes resting on one base line: the upper envelope of the circles,
 * joined at their exact intersections, closed by the base. Arc flags follow from the angles.
 */
function cloud(lobes: readonly (readonly [number, number, number])[], baseY: number): string {
  const meet = (a: readonly [number, number, number], b: readonly [number, number, number]): Point => {
    const [x0, y0, r0] = a;
    const [x1, y1, r1] = b;
    const dx = x1 - x0;
    const dy = y1 - y0;
    const d = Math.hypot(dx, dy);
    const along = (r0 * r0 - r1 * r1 + d * d) / (2 * d);
    const h = Math.sqrt(Math.max(0, r0 * r0 - along * along));
    const mx = x0 + (along * dx) / d;
    const my = y0 + (along * dy) / d;
    // Of the two intersections, the upper one (smaller y) lies on the outline.
    const p: Point = [mx + (h * -dy) / d, my + (h * dx) / d];
    const q: Point = [mx - (h * -dy) / d, my - (h * dx) / d];
    return p[1] < q[1] ? p : q;
  };
  const arc = (l: readonly [number, number, number], from: Point, to: Point): string => {
    const [cx, cy, r] = l;
    const a0 = Math.atan2(from[1] - cy, from[0] - cx);
    const a1 = Math.atan2(to[1] - cy, to[0] - cx);
    // Clockwise on screen (y down) is increasing angle: SVG sweep-flag 1.
    const span = (((a1 - a0) % (2 * Math.PI)) + 2 * Math.PI) % (2 * Math.PI);
    return `A${num(r)} ${num(r)} 0 ${span > Math.PI ? 1 : 0} 1 ${pt(to)}`;
  };
  const first = lobes[0];
  const last = lobes[lobes.length - 1];
  const start: Point = [first[0], baseY];
  const end: Point = [last[0], baseY];
  let d = `M${pt(start)}`;
  let from = start;
  for (let i = 0; i < lobes.length; i++) {
    const to = i + 1 < lobes.length ? meet(lobes[i], lobes[i + 1]) : end;
    d += arc(lobes[i], from, to);
    from = to;
  }
  return `${d}Z`;
}

const SKY_NOON = group(
  "sky sky-noon",
  circle(12, 8.4, 2.6) + rays(12, 8.4, 4.1, 5.6, [0, 45, 90, 135, 180, 225, 270, 315]),
);

const SKY_EVENING = group(
  "sky sky-evening",
  circle(12, 13.2, 2.6) + rays(12, 13.2, 4.1, 5.4, [0, 45, 90, 135, 180]) + path("M10.6 20.4 H13.4"),
);

const SKY_LOW_SUN = group(
  "sky sky-low_sun",
  path(`M8.4 ${HORIZON_Y} A3.6 3.6 0 0 1 15.6 ${HORIZON_Y}`) +
    rays(12, HORIZON_Y, 5.1, 6.4, [45, 90, 135]) +
    path("M9.4 20.4 H14.6 M10.7 22.4 H13.3"),
);

const SKY_OVERCAST = group(
  "sky sky-overcast",
  path(
    cloud(
      [
        [8.4, 12.6, 2.4],
        [12.2, 10.4, 3.3],
        [15.9, 12.2, 2.8],
      ],
      15,
    ),
  ),
);

const ATMOSPHERE = open(path(`M3.5 ${HORIZON_Y} H20.5`) + SKY_NOON + SKY_EVENING + SKY_LOW_SUN + SKY_OVERCAST);

// ---------------------------------------------------------------------------------------------
// Camera vantage: a viewfinder showing where the horizon and the waterline fall in the picture.
// Pitching down lifts the horizon; a low eye flattens the waterline; a high eye steepens it.

/** Viewfinder corner marks around the picture area x 3.5..20.5, y 5..19. */
const FRAME = { x0: 3.5, y0: 5, x1: 20.5, y1: 19, arm: 3.4 } as const;
const INNER = { x0: 6.2, x1: 17.8, y1: 16.6 } as const;

/** Horizon at height `h`; the waterline runs from the left at `shoreY` down to `shoreX` on the bottom. */
function vantage(cls: string, h: number, shoreY: number, shoreX: number): string {
  return group(
    `vantage vantage-${cls}`,
    path(`M${num(INNER.x0)} ${num(h)}H${num(INNER.x1)}M${num(INNER.x0)} ${num(shoreY)}L${num(shoreX)} ${num(INNER.y1)}`),
  );
}

const CAMERA = open(
  path(
    `M${FRAME.x0} ${FRAME.y0 + FRAME.arm}V${FRAME.y0}H${FRAME.x0 + FRAME.arm}` +
      `M${FRAME.x1 - FRAME.arm} ${FRAME.y0}H${FRAME.x1}V${FRAME.y0 + FRAME.arm}` +
      `M${FRAME.x1} ${FRAME.y1 - FRAME.arm}V${FRAME.y1}H${FRAME.x1 - FRAME.arm}` +
      `M${FRAME.x0 + FRAME.arm} ${FRAME.y1}H${FRAME.x0}V${FRAME.y1 - FRAME.arm}`,
  ) +
    vantage("shoreline", 11.6, 12.9, 12.6) +
    vantage("waterline", 12.4, 13.7, 15.8) +
    vantage("high_coast", 9.2, 10.6, 11.0) +
    vantage("looking_down", 7.8, 9.1, 9.4),
);

// ---------------------------------------------------------------------------------------------
// Splash and footprint: one drop falling into two ripple rings.

/** Teardrop: tip at (12, 3.6), round body of radius 2.9 centred at (12, 9.4), tangent sides. */
const DROP = (() => {
  const cx = 12;
  const cy = 9.4;
  const r = 2.9;
  const tipY = 3.6;
  const d = cy - tipY;
  const beta = Math.acos(r / d);
  const tx = r * Math.sin(beta);
  const ty = cy - r * Math.cos(beta);
  return path(`M${num(cx)} ${num(tipY)}L${num(cx + tx)} ${num(ty)}A${num(r)} ${num(r)} 0 1 1 ${num(cx - tx)} ${num(ty)}Z`);
})();

const IMPULSE = open(
  DROP + `<ellipse cx="12" cy="17.6" rx="3.4" ry="1.15"/>` + `<ellipse cx="12" cy="17.6" rx="7.6" ry="2.6"/>`,
);

/** Clockwise arrow around clock hands; mirrored while time runs backward, bars while paused. */
const TIME = open(
  `<g class="time-arc"><path d="M16.5 6.64 A7 7 0 1 1 7.5 6.64"/><path d="M4.31 6.92 L7.5 6.64 L6.67 9.73"/></g>` +
    `<path class="time-hands" d="M12 8.8 V12 L14.4 13.4"/>` +
    `<path class="time-pause" d="M10.4 9.6 V14.4 M13.6 9.6 V14.4"/>`,
);

export const DOCK_BUTTONS: readonly DockButtonSpec[] = [
  { action: "computer", key: "v", shortcut: "V", kind: "toggle", label: "12-vessel aquarius computer", svg: COMPUTER },
  { action: "atmosphere", key: "l", shortcut: "L", kind: "stepper", label: "atmosphere", svg: ATMOSPHERE },
  { action: "camera", key: "c", shortcut: "C", kind: "stepper", label: "camera", svg: CAMERA },
  { action: "impulse", key: "w", shortcut: "W", kind: "action", label: "splash and footprint", svg: IMPULSE },
  { action: "time", key: "r", shortcut: "R Space", kind: "toggle", label: "reverse time, or drag to scrub", svg: TIME },
];
