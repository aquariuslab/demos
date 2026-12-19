const open = (body: string): string =>
  `<svg viewBox="0 0 24 24" width="24" height="24" fill="none" stroke="currentColor" ` +
  `stroke-width="1.25" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true" focusable="false">` +
  body +
  `</svg>`;

/** Isometric cube: the 3D computer view. */
export const COMPUTER = open(
  `<path d="M12 3.6 L19.3 7.8 V16.2 L12 20.4 L4.7 16.2 V7.8 Z"/>` +
    `<path d="M4.7 7.8 L12 12 L19.3 7.8 M12 12 V20.4"/>`,
);

/** Clockwise arrow around clock hands; mirrored while time runs backward, bars while paused. */
export const TIME = open(
  `<g class="time-arc"><path d="M16.5 6.64 A7 7 0 1 1 7.5 6.64"/><path d="M4.31 6.92 L7.5 6.64 L6.67 9.73"/></g>` +
    `<path class="time-hands" d="M12 8.8 V12 L14.4 13.4"/>` +
    `<path class="time-pause" d="M10.4 9.6 V14.4 M13.6 9.6 V14.4"/>`,
);
export const SHAPE = [
  open('<circle cx="12" cy="12" r="6.6"/>'),
  open('<rect x="3" y="8" width="18" height="8" rx="4" transform="rotate(-22 12 12)"/>'),
];
