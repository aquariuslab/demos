import type { WaterComputerController, WaterDockSnapshot } from "./engine/WaterComputerApp";
import { DOCK_BUTTONS, type DockAction, type DockButtonSpec } from "./icons";
import { power, readout, SEP } from "./reading";
import { N3A } from "../../shared/runtime-bus.mjs";

export interface InstrumentUiMount {
  readonly dockEl: HTMLElement;
}

export interface InstrumentUiHandle {
  render(snapshot: WaterDockSnapshot): void;
  dispose(): void;
}

export function formatStep(step: number): string {
  const n = Math.trunc(Number.isFinite(step) ? step : 0);
  return `t${n < 0 ? "-" : "+"}${String(Math.abs(n)).padStart(6, "0")}`;
}

function labelFor(spec: DockButtonSpec, s: WaterDockSnapshot | null): string {
  switch (spec.action) {
    case "container":
      return s ? `${spec.label}: ${s.containerForm} (C)` : `${spec.label} (C)`;
    case "scale":
      return s ? `${spec.label}: ${s.scaleLabel} (S)` : `${spec.label} (S)`;
    case "time":
      return `${spec.label} (R), pause (Space)`;
    default:
      return `${spec.label} (${spec.shortcut})`;
  }
}

export function mountInstrumentUi(
  controller: WaterComputerController,
  mount: InstrumentUiMount,
): InstrumentUiHandle {
  const { dockEl } = mount;

  // Dock: one button per action, glyph only.
  const buttons = new Map<DockAction, HTMLButtonElement>();
  const specs = new Map<DockAction, DockButtonSpec>();
  dockEl.replaceChildren();
  // The host supplies the available views. Standalone development keeps its local lens.
  const tools = window.__aquariusStage && !window.__aquariusStage.machine
    ? DOCK_BUTTONS.filter(b => b.action !== "computer") : DOCK_BUTTONS;
  for (const spec of tools) {
    if (spec.action === "pour") continue; // Direct gesture, keyboard shortcut retained.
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
  let firstPlate=0;
  let lastRead=-Infinity,details=false,wasNegative=false,held=false;
  // A new rod scale changes nothing a glance can see, so its tier is said
  // beneath the reading for a moment.
  let lastTier=-1,tierUntil=0,lastShellKey="";
  const ring=document.createElement("div");
  ring.id="water-return";
  ring.hidden=true;
  ring.setAttribute("aria-hidden","true");
  document.getElementById("stage")!.append(ring);
  const hint=document.createElement("div");
  hint.id="water-gesture";
  hint.textContent="drag to pour"+SEP+"hold to shift one contact";
  dockEl.before(hint);
  const dismiss=()=>{
    hint.remove();
    window.removeEventListener("pointerdown",dismiss,true);
    window.removeEventListener("keydown",dismiss,true);
  };
  window.addEventListener("pointerdown",dismiss,true);
  window.addEventListener("keydown",dismiss,true);
  function render(s: WaterDockSnapshot): void {
    const now=performance.now();
    if(hint.isConnected && (s.simStep>1 || s.computerVisible || s.timeDirection<0)) dismiss();
    const point=s.returnPoint;
    if(point){
      ring.style.left=(point.x*100)+"%";
      ring.style.top=(point.y*100)+"%";
    }
    if(ring.hidden===!!point)ring.hidden=!point;
    if(lastTier!==s.scaleTier){
      if(lastTier>=0){
        tierUntil=now+2600;
        setTimeout(()=>{lastRead=-Infinity;render(controller.getDockSnapshot());},2700);
      }
      lastTier=s.scaleTier;lastRead=-Infinity;
    }
    if(held!==!!s.heldContact||firstPlate!==s.opticsPlateWidth||now-lastRead>180||details!==s.computerVisible||s.paused||wasNegative!==(s.simStep<0)){
      wasNegative=s.simStep<0;
      firstPlate=s.opticsPlateWidth;lastRead=now;details=s.computerVisible;
      const line=(s.fragments ? `${s.fragments} shards` : `${power(15+3*s.scaleTier)} rods`)+SEP+`${s.parcelCount.toLocaleString("en-US")} parcels`;
      const t=s.simStep/60;
      const magnitude=Math.abs(t).toFixed(1);
      const clock=(t<0&&magnitude!=="0.0"?"−":"")+magnitude+" s";
      const pairs=s.parcelInteractions>0 ? "\n"+s.parcelInteractions.toLocaleString("en-US")+" pair interactions" : "";
      const joules=details?s.viscousHeatJ:0;
      const heat=details&&joules>=.000001 ? "\n"+(joules<1?(joules*1000).toFixed(2)+" mJ":joules.toFixed(3)+" J")+" viscous heat" : "";
      const pool=details&&s.pooledFraction>=.0005 ? "\n"+(s.pooledFraction*100).toFixed(1)+"% pooled" : "";
      const changed=s.contactBytes/16;
      const contacts=details&&changed?"\n"+changed+(changed===1?" contact edit":" contact edits"):"";
      const pick=s.heldContact;
      held=!!pick;
      const touch=navigator.maxTouchPoints>0;
      const face=s.scaleTier>=2 ? (touch?"slide second finger":"⇧ scroll") : pick?.upper ? (touch?"tap below":"scroll down") : (touch?"tap above":"scroll up");
      const choice=pick?"\n"+pick.id+"\n←   "+(pick.shift>0?"+":"")+pick.shift+" / 2048   →    "+face+
        (pick.folds?"\n↓   "+(1n<<BigInt(pick.folds)).toLocaleString("en-US")+" contacts":
         pick.steps?"\n↑   sector "+pick.sector+" on step "+pick.steps:"\n↑   crossing step     ↓   split"):"";
      const back=point?"\n"+(point.steps?"step "+point.steps+"   ·   ":"")+"hold ring to change\ntap clock to replay":
        !pick && s.comparison?"\nswipe clock to compare   ·   "+s.comparison:
        !pick && s.canReturn && s.timeDirection===1?"\nhold clock to return to touch":"";
      const text=readout(s.opticsPlateWidth,s.opticsPlateHeight,s.fps,s.workMs,s.timeDirection<0||t<0?clock:"",s.paused);
      if(reading.textContent!==text)reading.textContent=text;
      const said=(choice+back+(details||now<tierUntil?"\n"+line:"")+(details?contacts+pairs+heat+pool:"")).replace(/^\n/,"");
      if(guide.textContent!==said)guide.textContent=said;
    }
    setAttr("computer", "aria-pressed", String(s.computerVisible));
    setAttr("time", "aria-pressed", String(s.timeDirection === -1));
    setAttr("time", "data-paused", String(s.paused));
    setAttr("container", "data-form", s.containerForm);
    setAttr("container", "aria-label", labelFor(specs.get("container")!, s));
    setAttr("scale", "data-scale", String(s.scaleTier));
    setAttr("scale", "aria-label", labelFor(specs.get("scale")!, s));
    const dockSummary = `${s.containerForm}|${s.scaleLabel}|${s.timeDirection}|${s.paused ? 1 : 0}|${s.computerVisible ? 1 : 0}`;
    const readoutText = reading.textContent ?? "";
    const guideText = guide.textContent ?? "";
    const shellKey = `${readoutText}\n${guideText}\n${dockSummary}`;
    if (shellKey !== lastShellKey) {
      lastShellKey = shellKey;
      controller.syncShellUi?.(
        shellKey,
        {
          readout: readoutText,
          guide: guideText,
          dock: dockSummary,
          drawer: s.computerVisible,
        },
        s.paused || s.fps === 0 ? N3A.PHASE_TRACK : N3A.DELTA_COMMIT,
      );
    }
  }

  function run(action: DockAction): void {
    switch (action) {
      case "computer": {
        const btn = buttons.get("computer");
        controller
          .toggleComputerVisible()
          .then(() => {
            btn?.removeAttribute("data-fault");
            render(controller.getDockSnapshot());
          })
          .catch(() => btn?.setAttribute("data-fault", "true"));
        break;
      }
      case "container":
        controller.stepContainer();
        break;
      case "scale":
        controller.stepScale();
        break;
      case "pour":
        controller.triggerPourImpulse();
        break;
      case "time":
        controller.toggleRewind();
        break;
    }
    render(controller.getDockSnapshot());
  }

  // A short clock tap still reverses time. After a held contact, a
  // deliberate press travels back along the same edges to that choice.
  const time=buttons.get("time")!;
  let timer=0, consumed=false, startX=0, startY=0, id=-1, dragged=false;
  const cancel=()=>{window.clearTimeout(timer);timer=0;};
  const hold=(e:PointerEvent)=>{
    if(e.button!==0 || !e.isPrimary)return;
    cancel();
    consumed=dragged=false;startX=e.clientX;startY=e.clientY;id=e.pointerId;
    if(e.isTrusted)time.setPointerCapture(id);
    timer=window.setTimeout(()=>{consumed=controller.returnToTouch();},380);
  };
  const swipe=(e:PointerEvent)=>{
    if(id!==e.pointerId || consumed || Math.hypot(e.clientX-startX,e.clientY-startY)<8)return;
    cancel();
    dragged=true;
  };
  const lift=(e:PointerEvent)=>{
    if(e.pointerId!==id)return;
    swipe(e);
    id=-1;cancel();
    if(!consumed && dragged && e.type==="pointerup"){
      const dx=e.clientX-startX,dy=e.clientY-startY;
      if(Math.abs(dx)>=18 && Math.abs(dy)<=.8*Math.abs(dx))controller.compare(dx<0?-1:1);
    }
    consumed ||= dragged || e.type==="pointercancel";
  };
  time.addEventListener("pointerdown",hold);
  time.addEventListener("pointermove",swipe);
  time.addEventListener("pointerup",lift);
  time.addEventListener("pointercancel",lift);
  const onClick = (ev: MouseEvent): void => {
    const btn = (ev.target as Element | null)?.closest<HTMLButtonElement>("button.dock-btn");
    if (!btn || !dockEl.contains(btn)) return;
    const action = btn.dataset.action as DockAction | undefined;
    if (!action) return;
    if(action==="time" && consumed && ev.detail>0){consumed=false;btn.blur();return;}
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
      render(controller.getDockSnapshot());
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
  render(controller.getDockSnapshot());

  return {
    render,
    dispose(): void {
      dismiss();
      cancel();
      time.removeEventListener("pointerdown",hold);
      time.removeEventListener("pointermove",swipe);
      time.removeEventListener("pointerup",lift);
      time.removeEventListener("pointercancel",lift);
      ring.remove();
      reading.remove();
      guide.remove();
      dockEl.removeEventListener("click", onClick);
      window.removeEventListener("keydown", onKey);
      dockEl.replaceChildren();
      buttons.clear();
    },
  };
}
