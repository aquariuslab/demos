// site.mjs: a single-load persistent observer surface for a static site.
//
// One fixed, edge-to-edge canvas behind the page. The page's marked elements deposit as slabs; the surface is
// observed once, sealed, and stored. A later load with the same device-pixel size restores the sealed memory
// and presents once with zero observation work. Scroll and reflow arrive as sparse deposit differences, and a
// surface at rest requests no display opportunity.

import { LiquidLightDriver, LIQUIDLIGHT_SURFACE_CSS } from '../liquidlight-driver.mjs';
import { createSurfaceWorld, layoutRects, createStage, browserStore } from './shared.mjs';

/**
 * Mounts the surface. Options:
 *   canvas, wasm            the surface and the core module (URL, bytes or WebAssembly.Module)
 *   document, window        the page (injected in tests)
 *   selector                elements that deposit a slab (default: [data-liquidlight])
 *   store, key              persistence (default: IndexedDB when the platform has it)
 *   stage                   options for a `window.__aquariusStage` that shares this surface's display clock
 */
export async function mountSite({ canvas, wasm, document: doc = globalThis.document, window: win = globalThis.window, env = null,
                                  selector = '[data-liquidlight]', store = undefined, key = 'site', materials = [], presenter = null,
                                  stage = null, style = true } = {}) {
  if (style && canvas.style) canvas.style.cssText = LIQUIDLIGHT_SURFACE_CSS;
  const useStore = store === undefined ? (globalThis.indexedDB ? browserStore() : null) : store;
  let driver = null;
  const world = createSurfaceWorld({ rects: (d) => layoutRects(doc, d, selector), store: useStore, key, materials,
                                     options: { maxEntities: 16, ringBytes: 1 << 20 } });
  driver = new LiquidLightDriver({ canvas, wasm, world, env, presenter });
  const relayout = () => { world.invalidate(); driver.request(); };
  const listeners = [];
  const listen = (target, type) => { if (target?.addEventListener) { target.addEventListener(type, relayout, { passive: true }); listeners.push([target, type]); } };
  listen(win, 'scroll'); listen(win, 'resize'); listen(doc?.fonts, 'loadingdone');
  if (stage && win) win.__aquariusStage = createStage(driver.display, stage);
  await driver.start({ restore: (w, h) => world.lookup(w, h) });
  return {
    driver, world,
    relayout,
    destroy() { for (const [t, type] of listeners) t.removeEventListener(type, relayout); driver.destroy(); },
  };
}
