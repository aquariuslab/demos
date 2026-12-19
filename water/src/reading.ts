// The shared readout. One quiet line in the same corner on every
// aquarius surface: the native raster, the delivered cadence and the
// measured main-thread work per frame. A world at rest says so.
const SUP = "⁰¹²³⁴⁵⁶⁷⁸⁹";
export const SEP = "  ·  ";

export function power(exponent: number): string {
  return "10" + String(Math.trunc(exponent)).replace("-", "⁻").replace(/\d/g, d => SUP[+d]);
}

export function readout(width: number, height: number, fps: number, workMs: number,
  lead = "", paused = false): string {
  const parts = lead ? [lead] : [];
  if (width && height) parts.push(width + " × " + height);
  if (paused) parts.push("paused");
  else if (fps > 0) {
    parts.push(Math.round(fps) + " fps");
    if (workMs > 0) parts.push((workMs < .1 ? "<0.1" : workMs.toFixed(1)) + " ms cpu");
  } else parts.push("at rest");
  return parts.join(SEP);
}
