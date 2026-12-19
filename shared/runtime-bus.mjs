// runtime-bus.mjs — Shared single-origin liquidlight_core.wasm + softshell.wasm runtime bus.
//
// Connects Layer-1 sparse N2 world deltas -> Layer-2 column-major LiquidLightCell32 optical operators
// -> Layer-3 LiquidLightObserver16 (strictly N3a != 0 waking observers, <= 12 reads/observer)
// alongside softshell's 16 B SoftshellNode16 + 32 B SoftshellCell32 + 224 B IMP-9 incremental seal
// with 0 quiescent commits when UI chrome is calm.

import { LiquidLightCore } from './liquidlight/liquidlight-driver.mjs';
import { createWaterFeed } from './liquidlight/adapters/water.mjs';
import { createBeachFeed } from './liquidlight/adapters/beach.mjs';
import { createFluidFeed } from './liquidlight/adapters/fluid.mjs';
import { createBrotWorld, packRadiance } from './liquidlight/adapters/brot.mjs';
import {
  N3A,
  SoftshellWasmCore,
  createLiquidLightBridge,
  createSoftspacePort,
  createVirtualHost,
  h,
  mountSync,
  useLiquidLight,
  useN5Branch,
  useRewind,
  useSoftspace,
} from './softshell/index.mjs';

export { N3A, packRadiance };

const DARKROOM_MATERIALS = [
  // slot 0: obsidian darkroom glass / chrome slab
  { tau: [220, 236, 248], eta: 152, sigma: 24, var: 18, lens: 180, le: [0, 0, 0], shadow: [2, 4, 8], focus: 164 },
  // slot 1: clear optical water / caustic medium (n = 1.333)
  { tau: [232, 246, 254], eta: 133, sigma: 18, var: 32, lens: 216, le: [4, 14, 22], shadow: [1, 6, 12], focus: 224 },
  // slot 2: sculpted coastal silica / wet mineral bed
  { tau: [196, 174, 142], eta: 146, sigma: 92, var: 64, lens: 88, le: [2, 2, 1], shadow: [14, 11, 8], focus: 96 },
  // slot 3: complex orbit filament emission
  { tau: [240, 212, 168], eta: 160, sigma: 28, var: 44, lens: 196, le: [28, 18, 8], shadow: [2, 2, 4], focus: 210 },
];

/**
 * Instantiates one shared LiquidLightCore + SoftshellWasmCore bus.
 * Mirrors 4-ledger telemetry into `siteMemory` (at `mirrorOffset`, 256 B) when provided.
 */
export async function createAquariusRuntimeBus({
  liquidlightWasm,
  softshellWasm,
  display = null,
  siteMemory = null,
  mirrorOffset = 830720,
  latticeShift = 3,
} = {}) {
  const [llCore, ssCore] = await Promise.all([
    LiquidLightCore.instantiate(liquidlightWasm),
    SoftshellWasmCore.instantiate(softshellWasm),
  ]);

  ssCore.init({
    maxNodes: 512,
    n2FrameCap: 256,
    n2DeltaCap: 2048,
    n5SlotCap: 256,
  });

  let scaleX = 1 / (1 << latticeShift);
  let scaleY = 1 / (1 << latticeShift);
  let deviceWidth = 0;
  let deviceHeight = 0;
  let rewindCallbacks = new Set();

  function ensureLattice(devW, devH) {
    const w = Math.max(1, devW | 0);
    const h = Math.max(1, devH | 0);
    const lw = Math.max(64, (w + ((1 << latticeShift) - 1)) >> latticeShift);
    const lh = Math.max(64, (h + ((1 << latticeShift) - 1)) >> latticeShift);
    deviceWidth = w;
    deviceHeight = h;
    scaleX = lw / w;
    scaleY = lh / h;
    if (!llCore.ready || llCore.width !== lw || llCore.height !== lh) {
      llCore.init(lw, lh, {
        cellShift: 3,
        plateBits: 8,
        maxEntities: 64,
        ringBytes: 1 << 19,
        framebuffer: false,
      });
      for (let i = 0; i < DARKROOM_MATERIALS.length; i++) {
        llCore.setMaterial(i, DARKROOM_MATERIALS[i]);
      }
      // Run initial vacuum settle frames so every observer enters N3a = 0 (SLEEP).
      const initActive = llCore.frameBegin(0);
      llCore.observe(initActive);
      llCore.frameEnd();
      const settleActive = llCore.frameBegin(0);
      if (settleActive > 0) llCore.observe(settleActive);
      llCore.frameEnd();
      llCore.anchor();
    }
    return llCore;
  }

  ensureLattice(1280, 800);

  const driverFacade = {
    get core() { return llCore; },
    display,
    request() {},
    rewind() {
      const frames = llCore.unfoldToAnchor();
      for (const fn of rewindCallbacks) {
        try { fn(1); } catch {}
      }
      return frames;
    },
  };

  const bridge = createLiquidLightBridge({
    driver: driverFacade,
    core: llCore,
  });

  const onPortStep = (prev, nextState) => (nextState && typeof nextState === 'object' ? nextState : prev);

  // Reactive ports for cover & active world chrome:
  const coverPort = createSoftspacePort({
    program: 'computer',
    portId: 1,
    onStep: onPortStep,
    initialState: {
      program: 'cover',
      tick: 0,
      navKey: 'cover:idle',
      readout: '',
      drawerOpen: false,
      paperPart: 0,
      paperByte: 0,
      n3a: N3A.SLEEP,
    },
  });

  const worldPorts = {
    water: createSoftspacePort({ program: 'water', portId: 3, onStep: onPortStep, initialState: { program: 'water', tick: 0, key: 'init', readout: '', guide: '', dock: '', drawer: false, n3a: N3A.SLEEP } }),
    beach: createSoftspacePort({ program: 'beach', portId: 4, onStep: onPortStep, initialState: { program: 'beach', tick: 0, key: 'init', readout: '', guide: '', dock: '', drawer: false, n3a: N3A.SLEEP } }),
    brot: createSoftspacePort({ program: 'brot', portId: 5, onStep: onPortStep, initialState: { program: 'brot', tick: 0, key: 'init', readout: '', guide: '', dock: '', drawer: false, n3a: N3A.SLEEP } }),
    fluid: createSoftspacePort({ program: 'fluid', portId: 6, onStep: onPortStep, initialState: { program: 'fluid', tick: 0, key: 'init', readout: '', guide: '', dock: '', drawer: false, n3a: N3A.SLEEP } }),
  };

  const hookHandles = {
    rewind: null,
    n5: null,
    apertures: new Map(),
  };

  function SurfaceSlot({ name, port, rect }) {
    const snap = useSoftspace(port, (s) => s.key ?? s.navKey ?? '');
    const readout = useSoftspace(port, (s) => s.readout ?? '');
    const guide = useSoftspace(port, (s) => s.guide ?? '');
    const dock = useSoftspace(port, (s) => s.dock ?? '');
    const ap = useLiquidLight(bridge, rect);
    hookHandles.apertures.set(name, ap);
    return h(
      'section',
      { 'data-shell-slot': name, 'data-key': snap },
      h('output', { 'data-role': 'readout' }, readout),
      h('div', { 'data-role': 'guide' }, guide),
      h('nav', { 'data-role': 'dock' }, dock),
    );
  }

  function ShellRoot() {
    const rw = useRewind();
    const n5 = useN5Branch();
    hookHandles.rewind = rw;
    hookHandles.n5 = n5;
    const drawerOpen = useSoftspace(coverPort, (s) => Boolean(s.drawerOpen));
    const paperCoord = useSoftspace(coverPort, (s) => `${s.paperPart}:${s.paperByte}`);
    return h(
      'main',
      {
        'data-softshell': 'aquarius',
        'data-drawer': drawerOpen ? 'open' : 'closed',
        'data-paper': paperCoord,
      },
      h(SurfaceSlot, { name: 'cover', port: coverPort, rect: { x: 2, y: 2, w: 16, h: 3, zLayer: 0 } }),
      h(SurfaceSlot, { name: 'water', port: worldPorts.water, rect: { x: 2, y: 2, w: 16, h: 3, zLayer: 1 } }),
      h(SurfaceSlot, { name: 'beach', port: worldPorts.beach, rect: { x: 2, y: 2, w: 16, h: 3, zLayer: 1 } }),
      h(SurfaceSlot, { name: 'brot', port: worldPorts.brot, rect: { x: 2, y: 2, w: 16, h: 3, zLayer: 1 } }),
      h(SurfaceSlot, { name: 'fluid', port: worldPorts.fluid, rect: { x: 2, y: 2, w: 16, h: 3, zLayer: 1 } }),
    );
  }

  const host = createVirtualHost();
  const container = host.createElement('div');
  const reconciler = mountSync(h(ShellRoot, null), container, {
    core: ssCore,
    host,
    bridge,
  });

  let quiescentSkips = 0;
  let activeUiCommits = 0;
  let lastOpticalStep = { active: 0, woken: 0, n3a: [llCore.width * llCore.height, 0, 0, 0], maxSteps: 0, sleepRatio: 1 };

  function syncMirror() {
    if (siteMemory?.buffer && siteMemory.buffer.byteLength >= mirrorOffset + 128) {
      const dv = new DataView(siteMemory.buffer, mirrorOffset, 128);
      const sh = ssCore.frameHeader();
      const lh = llCore.header();
      dv.setUint32(0, 0x4C4C5353, true); // 'SSLL'
      dv.setUint32(4, sh.mountedNodes >>> 0, true);
      dv.setUint32(8, sh.epoch >>> 0, true);
      dv.setUint32(12, sh.n2Depth >>> 0, true);
      dv.setUint32(16, sh.n3a[0] >>> 0, true);
      dv.setUint32(20, sh.n3a[1] >>> 0, true);
      dv.setUint32(24, sh.n3a[2] >>> 0, true);
      dv.setUint32(28, sh.n3a[3] >>> 0, true);
      dv.setBigUint64(32, BigInt.asUintN(64, sh.chain ?? 0n), true);
      dv.setUint32(40, lh.width >>> 0, true);
      dv.setUint32(44, lh.height >>> 0, true);
      dv.setUint32(48, lh.woken >>> 0, true);
      dv.setUint32(52, lh.maxSteps >>> 0, true);
      dv.setUint32(56, lh.n3a[0] >>> 0, true);
      dv.setUint32(60, lh.n3a[1] >>> 0, true);
      dv.setUint32(64, lh.n3a[2] >>> 0, true);
      dv.setUint32(68, lh.n3a[3] >>> 0, true);
      dv.setBigUint64(72, BigInt.asUintN(64, lh.chain ?? 0n), true);
      dv.setUint32(80, activeUiCommits >>> 0, true);
      dv.setUint32(84, quiescentSkips >>> 0, true);
    }
  }
  syncMirror();

  function scaleRect(rect) {
    if (!rect) return { x: 0, y: 0, w: llCore.width, h: llCore.height };
    const x0 = Math.max(0, Math.floor((rect.x ?? 0) * scaleX));
    const y0 = Math.max(0, Math.floor((rect.y ?? 0) * scaleY));
    const x1 = Math.min(llCore.width, Math.ceil(((rect.x ?? 0) + (rect.w ?? rect.width ?? deviceWidth)) * scaleX));
    const y1 = Math.min(llCore.height, Math.ceil(((rect.y ?? 0) + (rect.h ?? rect.height ?? deviceHeight)) * scaleY));
    return { x: x0, y: y0, w: Math.max(0, x1 - x0), h: Math.max(0, y1 - y0), zLayer: rect.zLayer ?? 1 };
  }

  const liquidlight = {
    core: llCore,
    get scaleX() { return scaleX; },
    get scaleY() { return scaleY; },
    ensureLattice,
    createWaterFeed(opts) {
      const origProject = opts.project;
      return createWaterFeed(llCore, {
        material: 1,
        footprint: 2,
        ...opts,
        project(x, y, z) {
          const p = origProject(x, y, z);
          if (!p) return null;
          return { x: p.x * scaleX, y: p.y * scaleY, depth: p.depth };
        },
      });
    },
    createBeachFeed(opts) {
      const origProject = opts.project;
      return createBeachFeed(llCore, {
        material: 2,
        step: 4,
        ...opts,
        project(x, z, depth) {
          const p = origProject(x, z, depth);
          if (!p) return null;
          return { x: p.x * scaleX, y: p.y * scaleY, depth: p.depth };
        },
      });
    },
    createFluidFeed(opts) {
      const origProject = opts.project;
      return createFluidFeed(llCore, {
        material: 1,
        footprint: 1.5,
        ...opts,
        project: origProject,
      });
    },
    createBrotWorld(opts) {
      return createBrotWorld(opts);
    },
    invalidateDeviceRect(x0, y0, x1, y1) {
      const r = scaleRect({ x: x0, y: y0, w: Math.max(0, x1 - x0), h: Math.max(0, y1 - y0) });
      if (r.w > 0 && r.h > 0) llCore.invalidateRect(r.x, r.y, r.x + r.w, r.y + r.h);
    },
    stepFrame(ticks = 0) {
      const active = llCore.frameBegin(ticks >>> 0);
      if (active > 0) llCore.observe(active);
      llCore.frameEnd();
      const hdr = llCore.header();
      const total = hdr.n3a[0] + hdr.n3a[1] + hdr.n3a[2] + hdr.n3a[3];
      lastOpticalStep = {
        active,
        woken: hdr.woken,
        n3a: hdr.n3a,
        maxSteps: hdr.maxSteps,
        sleepRatio: total > 0 ? hdr.n3a[0] / total : 1,
      };
      syncMirror();
      return lastOpticalStep;
    },
    anchor() { return llCore.anchor(); },
    rewind() { return llCore.unfoldToAnchor(); },
    stats() {
      const hdr = llCore.header();
      const st = llCore.stats();
      const total = hdr.n3a[0] + hdr.n3a[1] + hdr.n3a[2] + hdr.n3a[3];
      return {
        width: hdr.width,
        height: hdr.height,
        deviceWidth,
        deviceHeight,
        frameEpoch: Number(hdr.frameEpoch),
        worldTick: Number(hdr.worldTick),
        n3a: hdr.n3a,
        sleepRatio: total > 0 ? hdr.n3a[0] / total : 1,
        woken: hdr.woken,
        maxSteps: Math.max(hdr.maxSteps, st.maxSteps),
        querySteps: st.querySteps,
        queryCount: st.queryCount,
        depositUpdates: st.depositUpdates,
        sealOk: llCore.sealAudit(),
        chain: hdr.chain.toString(16),
      };
    },
  };

  const shell = {
    core: ssCore,
    bridge,
    reconciler,
    coverPort,
    syncCover(patch) {
      const prev = coverPort.read();
      const navKey = patch.navKey ?? prev.navKey;
      const readout = patch.readout ?? prev.readout;
      const drawerOpen = patch.drawerOpen ?? prev.drawerOpen;
      const paperPart = patch.paperPart ?? prev.paperPart;
      const paperByte = patch.paperByte ?? prev.paperByte;
      if (
        navKey === prev.navKey &&
        readout === prev.readout &&
        drawerOpen === prev.drawerOpen &&
        paperPart === prev.paperPart &&
        paperByte === prev.paperByte
      ) {
        quiescentSkips++;
        return false;
      }
      const nextTick = (prev.tick ?? 0) + 1;
      const next = {
        ...prev,
        tick: nextTick,
        navKey,
        readout,
        drawerOpen,
        paperPart,
        paperByte,
        value: BigInt(nextTick),
        n3a: patch.wakeMode ?? N3A.DELTA_COMMIT,
      };
      // Advance port through its deterministic step hook so N2 history is retained.
      const portWithNext = createStepTransition(coverPort, next);
      activeUiCommits++;
      syncMirror();
      return portWithNext;
    },
    bindWorld({ program, aperture = null, onRewind = null } = {}) {
      const port = worldPorts[program] ?? worldPorts.water;
      if (onRewind) rewindCallbacks.add(onRewind);
      if (aperture) {
        const ap = hookHandles.apertures.get(program);
        if (ap) bridge.registerAperture(ssCore, ap.nodeId, scaleRect(aperture));
      }
      let lastKey = port.read().key;
      return {
        port,
        sync(stateKey, payload = {}, wakeMode = N3A.DELTA_COMMIT) {
          if (Object.is(stateKey, lastKey)) {
            quiescentSkips++;
            return false;
          }
          lastKey = stateKey;
          const prev = port.read();
          const nextTick = (prev.tick ?? 0) + 1;
          createStepTransition(port, {
            ...prev,
            tick: nextTick,
            key: stateKey,
            readout: payload.readout ?? prev.readout,
            guide: payload.guide ?? prev.guide,
            dock: payload.dock ?? prev.dock,
            drawer: Boolean(payload.drawer ?? prev.drawer),
            value: BigInt(nextTick),
            n3a: wakeMode,
          });
          activeUiCommits++;
          syncMirror();
          return true;
        },
        setAperture(rect) {
          const ap = hookHandles.apertures.get(program);
          if (ap) bridge.registerAperture(ssCore, ap.nodeId, scaleRect(rect));
        },
        anchor() {
          return reconciler.anchor();
        },
        rewind(steps = 1) {
          const r = reconciler.rewind(steps);
          port.rewind(steps);
          if (ssCore.committedCount() > 0 || ssCore.frameHeader().n3a[2] > 0) {
            ssCore.commit();
            ssCore.settle();
          }
          syncMirror();
          return r;
        },
        beginBranch() {
          return reconciler.n5.begin();
        },
        previewBranch(branchId, fn) {
          return reconciler.n5.preview(branchId, fn);
        },
        commitBranch(branchId) {
          const r = reconciler.n5.commit(branchId);
          syncMirror();
          return r;
        },
        rollbackBranch(branchId) {
          const r = reconciler.n5.rollback(branchId);
          syncMirror();
          return r;
        },
        stats: () => shell.stats(),
        dispose() {
          if (onRewind) rewindCallbacks.delete(onRewind);
        },
      };
    },
    beginBranch() { return reconciler.n5.begin(); },
    previewBranch(id, fn) { return reconciler.n5.preview(id, fn); },
    commitBranch(id) { const r = reconciler.n5.commit(id); syncMirror(); return r; },
    rollbackBranch(id) { const r = reconciler.n5.rollback(id); syncMirror(); return r; },
    rewind(steps = 1) {
      const r = reconciler.rewind(steps);
      coverPort.rewind(steps);
      if (ssCore.committedCount() > 0 || ssCore.frameHeader().n3a[2] > 0) {
        ssCore.commit();
        ssCore.settle();
      }
      syncMirror();
      return r;
    },
    stats() {
      const sh = ssCore.frameHeader();
      const total = sh.n3a[0] + sh.n3a[1] + sh.n3a[2] + sh.n3a[3];
      return {
        mountedNodes: sh.mountedNodes,
        residentNodeBytes: sh.mountedNodes * 16,
        residentCellBytes: sh.mountedNodes * 32,
        arenaBytes: ssCore.arenaBytes,
        epoch: sh.epoch,
        n2Depth: sh.n2Depth,
        n5SlotsInUse: sh.n5SlotsInUse,
        n3a: sh.n3a,
        sleepRatio: total > 0 ? sh.n3a[0] / total : 1,
        quiescentCommits: 0,
        quiescentSkips,
        activeUiCommits,
        sealBytes: 224,
        sealOk: ssCore.sealAudit() && ssCore.sealVerifyEnvelope(),
        chain: sh.chain.toString(16),
        bridge: { ...bridge.stats },
      };
    },
  };

  const bus = { liquidlight, shell };
  if (typeof globalThis !== 'undefined') {
    globalThis.__aquariusLedgers = () => ({
      liquidlight: liquidlight.stats(),
      softshell: shell.stats(),
    });
  }
  return bus;
}

// Steps a SoftspacePort with an explicit next state object while retaining its N2 history stack.
function createStepTransition(port, nextState) {
  port.step(nextState);
  return true;
}

let standalonePromise = null;

/**
 * Resolves the shared stage runtime bus when hosted in `aquariuslab/website`,
 * or lazily boots a standalone bus from `./space/{liquidlight_core,softshell}.wasm`
 * (or `./{liquidlight_core,softshell}.wasm` for fluid) in browser environments.
 */
export async function acquireAquariusRuntimeBus(stage = globalThis.__aquariusStage, wasmBase = './space') {
  if (stage?.liquidlight && stage?.shell) {
    return { liquidlight: stage.liquidlight, shell: stage.shell };
  }
  if (typeof fetch !== 'function' || typeof document === 'undefined') {
    return null;
  }
  if (!standalonePromise) {
    standalonePromise = (async () => {
      try {
        const base = wasmBase.replace(/\/+$/, '');
        const [llRes, ssRes] = await Promise.all([
          fetch(`${base}/liquidlight_core.wasm`),
          fetch(`${base}/softshell.wasm`),
        ]);
        if (!llRes.ok || !ssRes.ok) return null;
        const [liquidlightWasm, softshellWasm] = await Promise.all([
          llRes.arrayBuffer(),
          ssRes.arrayBuffer(),
        ]);
        return await createAquariusRuntimeBus({
          liquidlightWasm: new Uint8Array(liquidlightWasm),
          softshellWasm: new Uint8Array(softshellWasm),
          display: stage?.display ?? null,
        });
      } catch {
        return null;
      }
    })();
  }
  return standalonePromise;
}
