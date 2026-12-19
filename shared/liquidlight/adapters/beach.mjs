// beach.mjs: liquidlight adapter for aquariuslab/beach.
//
// Stage 1 supplies the display object. Stage 2 feeds the published shore record (a 512 x 256 lattice of water
// columns) into Layer 1; a column whose quantized depth did not change emits zero traffic.

import { seam, installStage, CellFeed, cellOf } from './shared.mjs';

export const ADAPTER = Object.freeze({
  id: 'beach',
  target: 'aquariuslab/beach',
  seams: [
    seam('src/main.ts', '92', 'with a stage present the entry registers "beach"', true),
    seam('src/engine/BeachComputerApp.ts', '243,245', 'display.read(canvas) for the first size and the resize path', true),
    seam('src/engine/BeachComputerApp.ts', '319', 'display.request(canvas, frameLoop): the only frame request', true),
    seam('src/engine/BeachComputerApp.ts', '465', 'display.read(canvas) inside sizeFor()', true),
    seam('src/engine/beachPool.ts', '15', 'shore record: 512 * 256 * 8 * 4 bytes', true),
    seam('src/engine/beachPool.ts', '1049-1053', 'water depth of column (i, j) is the float at word (j * 512 + i) * 4 + 1; pitch 0.1 world units from (latX0, latZ0)', true),
    seam('src/engine/computerCore.ts', '180', 'cutaway putImageData runs from a worker reply; move it into the frame', true),
  ],
  keepGreen: ['tests/entry.mjs', 'tests/verify_beach.mjs (plate at least 2879x1799 at 1440x900@2; drawingBufferWidth === plateWidth)',
              'tests/ray.mjs (a pick submits no frame)', 'repository pre-commit rule: stage-0 interactive width >= 640 in src/engine/beachPool.ts'],
  status: 'stage 1 and stage 2 executed here against a consumer and a record shaped like the listed call sites; beach itself was not rebuilt or run',
});

export const SHORE_COLUMNS = 512, SHORE_ROWS = 256, SHORE_PITCH = 0.1;

export function installBeachStage(windowLike, display, options = {}) {
  return installStage(windowLike, display, options);
}

/**
 * Stage 2. `project(x, z, depth)` maps the surface point of a water column (world x, z and its depth) to
 * { x, y, depth } on the observer lattice. `levels` is the number of depth classes; `step` strides the record.
 */
export function createBeachFeed(core, { project, material = 1, latX0 = 0, latZ0 = 0, levels = 16, maxDepth = 2, step = 2, journal = false } = {}) {
  const nu = Math.ceil(SHORE_COLUMNS / step), nv = Math.ceil(SHORE_ROWS / step);
  const feed = new CellFeed(core, nu * nv, material, { journal });
  const cellArea = (1 << core.lattice().cellShift) ** 2 * 256;
  return {
    feed,
    /** record: Float32Array over the published shore record (4 floats per column in this bank). */
    update(record) {
      let changed = 0;
      for (let j = 0, n = 0; j < SHORE_ROWS; j += step) {
        for (let i = 0; i < SHORE_COLUMNS; i += step, n++) {
          const depth = record[(j * SHORE_COLUMNS + i) * 4 + 1];
          const level = depth > 0 ? Math.min(levels, Math.ceil((depth / maxDepth) * levels)) : 0;
          if (level === 0) { if (feed.update(n, 0, 0, 0, 0) > 0) changed++; continue; }
          const p = project(latX0 + i * SHORE_PITCH, latZ0 + j * SHORE_PITCH, depth);
          if (!p || p.x < 0 || p.y < 0 || p.x >= core.width || p.y >= core.height) { if (feed.update(n, 0, 0, 0, 0) > 0) changed++; continue; }
          const c = cellOf(core, p.x | 0, p.y | 0, p.depth);
          if (feed.update(n, c.cu, c.cv, c.slab, Math.max(256, Math.round((cellArea * level) / levels))) > 0) changed++;
        }
      }
      return changed;
    },
    clear() { feed.clear(); },
  };
}
