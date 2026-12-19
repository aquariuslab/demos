/**
 * Instrument dock glyphs: five 24 x 24 geometric SVGs drawn with a 1.25 px stroke and
 * rendered 1:1 (24 CSS px), so the stroke stays exactly 1.25 px at every pixel ratio.
 * No glyph contains text. Each button is named by its aria-label only.
 *
 * State lives inside the glyph:
 *   - steppers (container, scale) swap or dim parts of their own drawing;
 *   - toggles (computer, pour, time) gain the single amber hairline tick (see styles.css).
 */

export type DockAction = "computer" | "container" | "scale" | "pour" | "time";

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

/** Isometric cube: the 3D computer view. */
const COMPUTER = open(
  `<path d="M12 3.6 L19.3 7.8 V16.2 L12 20.4 L4.7 16.2 V7.8 Z"/>` +
    `<path d="M4.7 7.8 L12 12 L19.3 7.8 M12 12 V20.4"/>`,
);

/** Container silhouettes; only the current form is displayed. */
const CONTAINER = open(
  `<g class="form form-tumbler"><path d="M6.6 5 L7.8 19 H16.2 L17.4 5"/><path d="M7.7 10.4 H16.3"/></g>` +
    `<g class="form form-goblet"><path d="M5.6 4.8 L10.1 17.4 H13.9 L18.4 4.8"/>` +
    `<path d="M10.1 17.4 L10.4 19.2 H13.6 L13.9 17.4"/><path d="M7.6 9 H16.4"/></g>` +
    `<g class="form form-bowl"><path d="M3.8 8.6 C4.2 14.7 7.6 17.4 12 17.4 C16.4 17.4 19.8 14.7 20.2 8.6"/>` +
    `<path d="M9.4 19.4 H14.6"/><path d="M5.4 11.6 H18.6"/></g>` +
    `<g class="form form-flask"><path d="M9.2 4.6 L5.3 19.2 H18.7 L14.8 4.6"/>` +
    `<path d="M8.6 4.6 H15.4"/><path d="M7.8 12 H16.2"/></g>` +
    `<g class="form form-open"><path class="ghost" d="M6.6 3.6 L7.8 17.2 H16.2 L17.4 3.6" stroke-dasharray="1.2 2.1"/>` +
    `<path d="M3 20 Q5.25 18.8 7.5 20 T12 20 T16.5 20 T21 20"/></g>`,
);

/** Four ascending bars: 1.00e15, 1.00e18, 1.00e21, 1.00e24 (expandable volume). */
const SCALE = open(
  `<path class="scale-b1" d="M5.5 19 V15.2"/>` +
    `<path class="scale-b2" d="M9.8 19 V11.8"/>` +
    `<path class="scale-b3" d="M14.2 19 V8.4"/>` +
    `<path class="scale-b4" d="M18.5 19 V5"/>`,
);

/** Tilted tumbler; the water surface stays level and runs over the lip. */
const POUR = open(
  `<path d="M9.76 2.66 L3.5 11.52 L8.56 15.76 L16.19 8.06"/>` +
    `<path d="M6.5 8.06 H16.19 C17.7 9.7 18.3 12.8 18.3 17.2"/>` +
    `<path d="M16.1 20.2 H20.5"/>`,
);

/** Clockwise arrow around clock hands; mirrored while time runs backward, bars while paused. */
const TIME = open(
  `<g class="time-arc"><path d="M16.5 6.64 A7 7 0 1 1 7.5 6.64"/><path d="M4.31 6.92 L7.5 6.64 L6.67 9.73"/></g>` +
    `<path class="time-hands" d="M12 8.8 V12 L14.4 13.4"/>` +
    `<path class="time-pause" d="M10.4 9.6 V14.4 M13.6 9.6 V14.4"/>`,
);

export const DOCK_BUTTONS: readonly DockButtonSpec[] = [
  { action: "computer", key: "v", shortcut: "V", kind: "toggle", label: "12-vessel aquarius computer", svg: COMPUTER },
  { action: "container", key: "c", shortcut: "C", kind: "stepper", label: "container form", svg: CONTAINER },
  { action: "scale", key: "s", shortcut: "S", kind: "stepper", label: "addressable scale and volume", svg: SCALE },
  { action: "pour", key: "t", shortcut: "T", kind: "toggle", label: "pour", svg: POUR },
  { action: "time", key: "r", shortcut: "R Space", kind: "toggle", label: "reverse time", svg: TIME },
];
