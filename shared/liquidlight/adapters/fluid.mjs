// fluid.mjs: liquidlight adapter for colonytech/fluid.
//
// fluid requires the stage (it has no standalone boot). Stage 1 supplies the display object; fluid's physics
// clock takes its time from the display timestamp, so the callback time stays in the performance.now() domain.
// Stage 2 feeds every committed parcel into Layer 1 through fluid's own projection.

import { seam, installStage, CellFeed, cellOf, areaQ8 } from './shared.mjs';

export const ADAPTER = Object.freeze({
  id: 'fluid',
  target: 'colonytech/fluid',
  seams: [
    seam('src/main.js', '7', 'const stage = window.__aquariusStage: the stage is mandatory', true),
    seam('src/main.js', '112', 'wake(): display.request(canvas, tick) while no worker grant is outstanding', true),
    seam('src/main.js', '116', 'cancel(): display.cancel(raf)', true),
    seam('src/main.js', '222', 'stage.acquire() resolves the program record (program.bytes.observe, program.bytes.section)', true),
    seam('src/main.js', '245', 'the entry registers "fluid" with the stage', true),
    seam('src/main.js', '60-61', 'frame.count, frame.ids, frame.xyz (3 floats per parcel) and optic.project(x, y, z)', true),
    seam('src/lens.js', '41', 'lens cutaway putImageData runs from a worker reply; move it into the frame', true),
  ],
  keepGreen: ['tests/clock.mjs (display timestamps from 24 Hz to 1000 Hz drive fluid_request)'],
  status: 'stage 1 and stage 2 executed here against a consumer and a frame shaped like the listed call sites; fluid itself was not rebuilt or run',
});

/** Stage 1. `acquire` is the site's loader for fluid's program record. */
export function installFluidStage(windowLike, display, options = {}) {
  return installStage(windowLike, display, options);
}

/**
 * Stage 2. `project(x, y, z)` is fluid's optic.project: it returns { u, v } in [0, 1] (or null off screen).
 * `depthOf(x, y, z)` gives the depth fraction in [0, 1); without it every parcel lands in the middle slab.
 */
export function createFluidFeed(core, { project, depthOf = null, material = 1, footprint = 6, capacity = 1 << 16, journal = false } = {}) {
  const feed = new CellFeed(core, capacity, material, { journal });
  const area = areaQ8(core, footprint);
  let last = 0;
  return {
    feed,
    update(frame) {
      const n = Math.min(frame.count, capacity), xyz = frame.xyz;
      let changed = 0;
      for (let i = 0; i < n; i++) {
        const x = xyz[3 * i], y = xyz[3 * i + 1], z = xyz[3 * i + 2];
        const p = project(x, y, z);
        const u = p ? (p.u ?? p.x ?? p[0]) : -1, v = p ? (p.v ?? p.y ?? p[1]) : -1;
        if (!(u >= 0 && u < 1 && v >= 0 && v < 1)) { if (feed.update(i, 0, 0, 0, 0) > 0) changed++; continue; }
        const c = cellOf(core, Math.floor(u * core.width), Math.floor(v * core.height), depthOf ? depthOf(x, y, z) : 0.45);
        if (feed.update(i, c.cu, c.cv, c.slab, area) > 0) changed++;
      }
      for (let i = n; i < last; i++) if (feed.update(i, 0, 0, 0, 0) > 0) changed++;   // parcels that left the frame
      last = n;
      return changed;
    },
    clear() { feed.clear(); last = 0; },
  };
}
