import type {
  BrotComputerController,
  BrotDockSnapshot,
  FractalFamilyId,
  PaletteId,
} from "./engine/BrotComputerApp";
import { DOCK_BUTTONS, type DockAction, type DockButtonSpec } from "./icons";
import { power, readout, SEP } from "./reading";

export interface BrotUiMount {
  readonly dockEl: HTMLElement;
}

export interface BrotUiHandle {
  hitsDiveHint(x: number, y: number): boolean;
  render(snapshot: BrotDockSnapshot): void;
  dispose(): void;
}

const FAMILY_NAMES: Readonly<Record<FractalFamilyId, string>> = {
  mandelbrot: "Mandelbrot",
  nebulabrot: "Nebulabrot",
  buddhabrot: "Buddhabrot",
  burning_ship: "Burning Ship",
  julia: "Live Julia",
  tricorn: "Tricorn",
  multibrot: "Multibrot",
  newton: "Newton",
};

const PALETTE_NAMES: Readonly<Record<PaletteId, string>> = {
  obsidian_silver: "obsidian silver-ink",
  aquarius_amber: "aquarius amber-cobalt",
  spectral_blackbody: "spectral blackbody",
  distance_relief: "distance relief",
};

export function formatStep(step: number): string {
  const n = Math.trunc(Number.isFinite(step) ? step : 0);
  return `t${n < 0 ? "-" : "+"}${String(Math.abs(n)).padStart(6, "0")}`;
}

/** Depth tier drawn by the landmark glyph: below 1e2, below 1e13 (float64 reach), below 1e30, beyond. */
export function depthTier(log10Zoom: number): 0 | 1 | 2 | 3 {
  if (!(log10Zoom >= 2)) return 0;
  if (log10Zoom < 13) return 1;
  if (log10Zoom < 30) return 2;
  return 3;
}

function labelFor(spec: DockButtonSpec, s: BrotDockSnapshot | null): string {
  switch (spec.action) {
    case "family":
      return s ? `${spec.label}: ${FAMILY_NAMES[s.family] ?? s.family} (F)` : `${spec.label} (F)`;
    case "landmark":
      return s && s.landmarkLabel ? `${spec.label}: ${s.landmarkLabel} (L)` : `${spec.label} (L)`;
    case "palette":
      return s ? `${spec.label}: ${PALETTE_NAMES[s.palette] ?? s.palette} (P)` : `${spec.label} (P)`;
    case "time":
      return `${spec.label} (R), pause (Space)`;
    default:
      return `${spec.label} (${spec.shortcut})`;
  }
}

export function mountBrotUi(controller: BrotComputerController, mount: BrotUiMount): BrotUiHandle {
  const { dockEl } = mount;

  // Dock: one button per action, glyph only.
  const buttons = new Map<DockAction, HTMLButtonElement>();
  const specs = new Map<DockAction, DockButtonSpec>();
  dockEl.replaceChildren();
  // The host supplies the available views. Standalone development keeps its local lens.
  const tools = window.__aquariusStage && !window.__aquariusStage.machine
    ? DOCK_BUTTONS.filter(b => b.action !== "computer") : DOCK_BUTTONS;
  for (const spec of tools) {
    const btn = document.createElement("button");
    btn.type = "button";
    btn.className = "dock-btn";
    btn.dataset.action = spec.action;
    btn.setAttribute("aria-label", labelFor(spec, null));
    btn.setAttribute("aria-keyshortcuts", spec.shortcut);
    if (spec.kind === "toggle") btn.setAttribute("aria-pressed", "false");
    btn.innerHTML = spec.svg;
    dockEl.appendChild(btn);
    buttons.set(spec.action, btn);
    specs.set(spec.action, spec);
  }

  const lastAttr = new Map<string, string>();

  const setAttr = (action: DockAction, name: string, value: string): void => {
    const key = `${action}|${name}`;
    if (lastAttr.get(key) === value) return;
    lastAttr.set(key, value);
    buttons.get(action)?.setAttribute(name, value);
  };

  // One quiet line in the shared corner. What belongs to a gesture in
  // progress, or to the open cutaway, speaks beneath it only meanwhile.
  const reading=document.createElement("div");
  reading.id="reading";
  dockEl.before(reading);
  const guide=document.createElement("div");
  guide.id="guide";
  reading.after(guide);
  // Only the opening view has a marked eye. Use the canvas coordinate
  // system here, even when browser controls shorten the visible viewport.
  const eye=document.createElement("div");
  eye.id="spiral-eye";
  eye.setAttribute("aria-hidden","true");
  const hint=document.createElement("span");
  hint.textContent="hold to dive";
  eye.append(hint);
  dockEl.before(eye);
  const dismissEye=()=>{
    eye.remove();
    for(const e of ["pointerdown","wheel","keydown"]) window.removeEventListener(e,dismissEye,e!=="pointerdown");
  };
  for(const e of ["pointerdown","wheel","keydown"]) window.addEventListener(e,dismissEye,e!=="pointerdown");
  let firstPlate=0;
  let lastRead=-Infinity,details=false;
  function render(s: BrotDockSnapshot): void {
    if(eye.isConnected && (s.computerVisible || s.landmarkId!=="mandelbrot_deep_1e35" ||
      s.log10Zoom!==35.5 || s.timeDirection<0)) dismissEye();
    const now=performance.now();
    if(s.paused||firstPlate!==s.plateWidth||now-lastRead>180||details!==s.computerVisible){
      firstPlate=s.plateWidth;lastRead=now;details=s.computerVisible;
      const sampled=s.metropolisSamples && s.precisionMode==="metropolis";
      const z=s.log10Zoom;
      const depth=z>=3 ? power(Math.floor(z))+"×" : Number((10**z).toPrecision(3))+"×";
      const t=s.simStep;
      const clock=(t<0?"−":"")+Math.abs(t).toLocaleString("en-US")+" steps";
      const back=s.timeDirection<0||t<0;
      const lead=back ? clock : sampled ? `${s.metropolisSamples.toLocaleString("en-US")} samples` : depth;
      const text=readout(s.plateWidth,s.plateHeight,s.fps,s.workMs,lead,s.paused);
      if(reading.textContent!==text)reading.textContent=text;
      const said=[s.diving ? "↑ faster"+SEP+"↓ return" : "",
        back ? depth : "",
        details ? `${s.zoomLabel}×`+SEP+`${s.maxIter.toLocaleString("en-US")} iter max` : ""].filter(Boolean).join("\n");
      if(guide.textContent!==said)guide.textContent=said;
    }
    setAttr("computer", "aria-pressed", String(s.computerVisible));
    setAttr("time", "aria-pressed", String(s.timeDirection === -1));
    setAttr("time", "data-paused", String(s.paused));
    setAttr("family", "data-family", s.family);
    setAttr("family", "aria-label", labelFor(specs.get("family")!, s));
    setAttr("landmark", "data-depth", String(depthTier(s.log10Zoom)));
    setAttr("landmark", "aria-label", labelFor(specs.get("landmark")!, s));
    setAttr("palette", "data-palette", s.palette);
    setAttr("palette", "aria-label", labelFor(specs.get("palette")!, s));
    controller.syncShellUi({
      readout: reading.textContent ?? "",
      guide: guide.textContent ?? "",
      dock: `${s.family}|${s.landmarkId}|${s.palette}|${s.timeDirection}|${s.paused}`,
      computerVisible: s.computerVisible,
    });
  }

  function run(action: DockAction): void {
    switch (action) {
      case "computer": {
        const btn = buttons.get("computer");
        controller
          .toggleComputerVisible()
          .then(() => {
            btn?.removeAttribute("data-fault");
            render(controller.getSnapshot());
          })
          .catch(() => btn?.setAttribute("data-fault", "true"));
        break;
      }
      case "family":
        controller.stepFamily();
        break;
      case "landmark":
        controller.stepLandmark();
        break;
      case "palette":
        controller.stepPalette();
        break;
      case "time":
        controller.toggleRewind();
        break;
    }
    render(controller.getSnapshot());
  }

  const onClick = (ev: MouseEvent): void => {
    const btn = (ev.target as Element | null)?.closest<HTMLButtonElement>("button.dock-btn");
    if (!btn || !dockEl.contains(btn)) return;
    const action = btn.dataset.action as DockAction | undefined;
    if (!action) return;
    run(action);
    // A pointer press leaves Space free for the global pause binding.
    if (ev.detail > 0) btn.blur();
  };

  const onKey = (ev: KeyboardEvent): void => {
    if(!dockEl.isConnected)return;
    if (ev.defaultPrevented || ev.metaKey || ev.ctrlKey || ev.altKey) return;
    const target = ev.target as HTMLElement | null;
    if (target && (target.isContentEditable || /^(INPUT|TEXTAREA|SELECT)$/.test(target.tagName))) return;
    if (ev.key === " " || ev.code === "Space") {
      // A focused dock button keeps its native Space activation.
      if (target instanceof HTMLButtonElement && dockEl.contains(target)) return;
      ev.preventDefault();
      if (ev.repeat) return;
      controller.togglePause();
      render(controller.getSnapshot());
      return;
    }
    const spec = tools.find((b) => b.key === ev.key.toLowerCase());
    if (!spec) return;
    ev.preventDefault();
    if (ev.repeat) return;
    run(spec.action);
  };

  dockEl.addEventListener("click", onClick);
  window.addEventListener("keydown", onKey);
  render(controller.getSnapshot());

  return {
    render,
    // The canvas sees pointerdown before the window dismisses the hint.
    // Only the actual text adds to the ring's existing target.
    hitsDiveHint(x, y) {
      if (!eye.isConnected) return false;
      const r=hint.getBoundingClientRect();
      return x>=r.left && x<=r.right && y>=r.top && y<=r.bottom;
    },
    dispose(): void {
      dismissEye();
      reading.remove();
      guide.remove();
      dockEl.removeEventListener("click", onClick);
      window.removeEventListener("keydown", onKey);
      dockEl.replaceChildren();
      buttons.clear();
    },
  };
}
