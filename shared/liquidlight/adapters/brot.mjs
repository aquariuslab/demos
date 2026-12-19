// brot.mjs: liquidlight adapter for aquariuslab/brot.
//
// Stage 1 supplies the display object; brot requires a new serial at every display opportunity and a
// drawing buffer of the exact device-pixel size. Stage 2 makes brot's orbit engine the query backend of the
// observer lattice: each device pixel owns one observer, the orbit plate supplies its radiance, and the lattice
// keeps N3a state, the dirty rectangle, the N2 history and the seal.

import { seam, installStage, PlateLedger } from './shared.mjs';

export const ADAPTER = Object.freeze({
  id: 'brot',
  target: 'aquariuslab/brot',
  seams: [
    seam('src/main.ts', '91', 'with a stage present the entry registers "brot"', true),
    seam('src/engine/BrotComputerApp.ts', '555,559', 'display.read(canvas) and display.request(canvas, frameLoop)', true),
    seam('src/engine/BrotComputerApp.ts', '762,786', 'display.read(canvas) on the resize path and inside sizeFor()', true),
    seam('src/engine/BrotComputerApp.ts', '1677-1678', 'frameLoop returns without a new request when view.serial repeats', true),
    seam('src/engine/computerCore.ts', '300-301', 'cutaway pixels already leave inside present() over the visible rectangle', true),
    seam('src/engine/brotPool.ts', '64-66', 'plate exports ss_brot_rgba_ptr, ss_brot_tonemap_slab_ptr, ss_brot_density_ptr', true),
  ],
  keepGreen: ['tests/verify_brot.mjs', 'tests/julia-display.mjs', 'tests/edges.mjs (drawing buffer exactly 1170x2532 at 390x844@3)'],
  status: 'stage 1 executed here against a consumer shaped like the listed call sites; stage 2 executed with a synthetic plate; brot itself was not rebuilt or run',
  limits: ['the observer holds 10-bit linear radiance per channel; brot hands over its plate before the 8-bit display encoding',
           'a publication holds the observers of its changed rectangles once (every observer when no rectangle is given); the orbit work itself stays in brot'],
});

export function installBrotStage(windowLike, display, options = {}) {
  return installStage(windowLike, display, options);
}

/** Packs 10-bit linear radiance codes into the plate word the ledger reads. */
export const packRadiance = (r, g, b) => (r & 1023) | ((g & 1023) << 10) | ((b & 1023) << 20);

/**
 * Stage 2: a driver world whose observation comes from brot's plate. Call world.submit(plate, w, h) when the
 * orbit engine publishes; the driver commits it at the next display opportunity.
 */
export function createBrotWorld({ options = undefined } = {}) {
  const ledger = new PlateLedger();
  let driverRef = null;
  return {
    options: { maxEntities: 16, ringBytes: 1 << 20, ...(options ?? {}) },
    ledger,
    mount(_core, driver) { driverRef = driver; },
    /** boxes: the device-pixel rectangles [x0, y0, x1, y1] this publication changed (optional). */
    submit(plate, width, height, boxes = null) { ledger.submit(plate, width, height, boxes); driverRef?.request(); },
    feed: (core) => ledger.feed(core),
    observe: (core, count) => ledger.observe(core, count),
    active: () => ledger.pending,
  };
}
