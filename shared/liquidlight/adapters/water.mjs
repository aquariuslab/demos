// water.mjs: liquidlight adapter for aquariuslab/water.
//
// Stage 1 supplies the display object water already reads from `window.__aquariusStage`. Water keeps its
// renderer; its frame loop takes one callback per display opportunity and the visible device-pixel rectangle.
// Stage 2 feeds the 8,192 water parcels into Layer 1 as sparse cell deposits; parcels at rest emit zero traffic.

import { seam, installStage, CellFeed, cellOf, areaQ8 } from './shared.mjs';

export const ADAPTER = Object.freeze({
  id: 'water',
  target: 'aquariuslab/water',
  seams: [
    seam('src/main.ts', '21-38', 'declared interface of window.__aquariusStage: display, material, worker, machine, memory, acquire(), register()', true),
    seam('src/main.ts', '88', 'with a stage present the entry registers "water" and the stage mounts it', true),
    seam('src/engine/WaterComputerApp.ts', '279,281', 'display.read(canvas) for the first size and the resize path', true),
    seam('src/engine/WaterComputerApp.ts', '367', 'display.request(canvas, frameLoop): the only frame request', true),
    seam('src/engine/WaterComputerApp.ts', '532', 'display.read(canvas) inside sizeFor()', true),
    seam('src/engine/computerCore.ts', '126-131', 'stage.acquire() supplies the program module', true),
    seam('src/engine/fluidKernel.ts', '518-520,525', 'parcel columns px, py, pz (Float32Array) and the per-parcel n3a byte', true),
    seam('src/engine/computerCore.ts', '205', 'cutaway putImageData runs from a worker reply; move it into the frame (brot already does)', true),
  ],
  keepGreen: ['tests/aperture.mjs', 'tests/verify_real_water.mjs live:arrival', 'tests/verify_real_water.mjs live:native-device-pixel-plate',
              'tests/verify_real_water.mjs live:full-bleed-with-lens', 'tests/fork-image.mjs', 'repository pre-commit rule: MAX_FLUID_CATCHUP <= 1'],
  status: 'stage 1 and stage 2 executed here against a consumer shaped like the listed call sites; water itself was not rebuilt or run',
});

export const WATER_PARCEL_COUNT = 8192;   // src/engine/fluidKernel.ts:37

/** Stage 1. `display` is a LiquidLightDisplayClock or a driver's `display` facade. */
export function installWaterStage(windowLike, display, options = {}) {
  return installStage(windowLike, display, options);
}

/**
 * Stage 2. `project(x, y, z)` maps a parcel position to { x, y, depth } with x, y in device pixels on the
 * observer lattice and depth in [0, 1); it is water's own camera. `footprint` is the covered device-pixel
 * area of one parcel.
 */
export function createWaterFeed(core, { project, material = 1, footprint = 12, count = WATER_PARCEL_COUNT, journal = false } = {}) {
  const feed = new CellFeed(core, count, material, { journal });
  const area = areaQ8(core, footprint);
  let primed = false;
  return {
    feed,
    /** columns: { px, py, pz, n3a }. A parcel whose n3a byte is 0 keeps its deposit and costs zero calls. */
    update({ px, py, pz, n3a = null }) {
      let moved = 0;
      for (let i = 0; i < count; i++) {
        if (primed && n3a && n3a[i] === 0) continue;
        const p = project(px[i], py[i], pz[i]);
        if (!p || p.x < 0 || p.y < 0 || p.x >= core.width || p.y >= core.height) { moved += feed.update(i, 0, 0, 0, 0) > 0 ? 1 : 0; continue; }
        const c = cellOf(core, p.x | 0, p.y | 0, p.depth);
        if (feed.update(i, c.cu, c.cv, c.slab, area) > 0) moved++;
      }
      primed = true;
      return moved;
    },
    clear() { feed.clear(); primed = false; },
  };
}
