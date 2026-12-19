import type {
  BeachComputerController,
  BeachDockSnapshot,
  CameraPreset,
  LightingPreset,
} from "./engine/BeachComputerApp";
import type { AquariusRuntimeBus } from "../../shared/runtime-bus.mjs";
import { DOCK_BUTTONS, type DockAction, type DockButtonSpec } from "./icons";
import { readout, SEP } from "./reading";

export type { AquariusRuntimeBus };

export interface BeachUiMount {
  readonly dockEl: HTMLElement;
}

export interface BeachUiHandle {
  render(snapshot: BeachDockSnapshot): void;
  dispose(): void;
}

const ATMOSPHERE_NAMES: Readonly<Record<LightingPreset, string>> = {
  noon: "noon",
  evening: "evening",
  low_sun: "low sun",
  overcast: "overcast",
};

const VANTAGE_NAMES: Readonly<Record<CameraPreset, string>> = {
  shoreline: "shoreline",
  waterline: "waterline",
  high_coast: "high coast",
  looking_down: "looking down",
};

export function formatClock(seconds: number): string {
  const v = Math.round((Number.isFinite(seconds) ? seconds : 0) * 100) / 100;
  const sign = v < 0 ? "-" : "+";
  return `t${sign}${Math.abs(v).toFixed(2).padStart(6, "0")}`;
}

/** Working slab in binary megabytes, the same convention as the KB readouts of the sibling instruments. */
export function formatSlab(bytes: number): string {
  return `${(Math.max(0, Number.isFinite(bytes) ? bytes : 0) / (1024 * 1024)).toFixed(1)} MB`;
}

function labelFor(spec: DockButtonSpec, s: BeachDockSnapshot | null): string {
  switch (spec.action) {
    case "atmosphere":
      return s ? `${spec.label}: ${ATMOSPHERE_NAMES[s.lightingPreset] ?? s.lightingPreset}` : spec.label;
    case "camera":
      return s ? `${spec.label}: ${VANTAGE_NAMES[s.cameraPreset] ?? s.cameraPreset}` : spec.label;
    default:
      return spec.label;
  }
}

export function mountBeachUi(controller: BeachComputerController, mount: BeachUiMount): BeachUiHandle {
  const { dockEl } = mount;

  // Dock: one button per action, glyph only.
  const buttons = new Map<DockAction, HTMLButtonElement>();
  const specs = new Map<DockAction, DockButtonSpec>();
  dockEl.replaceChildren();
  // The host supplies the available views. Standalone development keeps its local lens.
  const tools = window.__aquariusStage && !window.__aquariusStage.machine
    ? DOCK_BUTTONS.filter(b => b.action !== "computer") : DOCK_BUTTONS;
  for (const spec of tools) {
    if (spec.action === "impulse") continue; // Direct gesture, keyboard shortcut retained.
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

  const sun=buttons.get("atmosphere")!;
  const face=document.createElement("span");
  face.id="sun-time";
  sun.append(face);
  sun.setAttribute("aria-controls","sun-track");
  sun.setAttribute("aria-expanded","false");
  const live=document.createElement("button");
  live.id="sun-live";
  live.type="button";
  live.textContent="live";
  live.setAttribute("aria-label","live local time");
  sun.after(live);
  const track=document.createElement("div");
  track.id="sun-track";
  track.hidden=true;
  const slider=document.createElement("input");
  slider.type="range";
  slider.min="0";
  slider.max="1439";
  slider.step="1";
  slider.setAttribute("aria-label","time of day");
  const weather=document.createElement("button");
  weather.type="button";
  weather.id="weather";
  weather.innerHTML=sun.querySelector("svg")!.outerHTML;
  weather.setAttribute("aria-label","change weather");
  track.append(slider,weather);
  dockEl.append(track);
  const show=(open:boolean)=>{
    track.hidden=!open;
    sun.setAttribute("aria-expanded",String(open));
  };
  const hide=(e:Event)=>{if(!dockEl.contains(e.target as Node))show(false);};
  window.addEventListener("pointerdown",hide,true);
  slider.oninput=()=>controller.setSunTime(slider.valueAsNumber);
  live.onclick=()=>{
    const s=controller.getDockSnapshot();
    controller.setSunTime(s.sunLive?s.sunMinute:null);
    show(s.sunLive);
  };
  weather.onclick=()=>{
    const s=controller.getDockSnapshot();
    controller.setLightingPreset(s.windMps>9?"noon":"overcast");
    controller.setSunTime(s.sunLive?null:s.sunMinute);
  };
  let lastMinute=-1,wasLive:boolean|undefined;
  const pad=(x:number)=>String(x).padStart(2,"0");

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
  let lastRead=-Infinity,details=false,scrubbing=false;
  const hint=document.createElement("div");
  hint.id="shore-gesture";
  hint.textContent="tap for a footprint"+SEP+"hold or drag to build";
  dockEl.before(hint);
  const dismiss=()=>{
    hint.remove();
    window.removeEventListener("pointerdown",dismiss,true);
    window.removeEventListener("keydown",dismiss,true);
  };
  window.addEventListener("pointerdown",dismiss,true);
  window.addEventListener("keydown",dismiss,true);
  function render(s: BeachDockSnapshot): void {
    const minute=Math.floor(s.sunMinute);
    if(minute!==lastMinute || s.sunLive!==wasLive){
      wasLive=s.sunLive;
      lastMinute=minute;
      const value=pad(Math.floor(minute/60))+":"+pad(minute%60);
      face.textContent=value;
      slider.value=String(minute);
      slider.setAttribute("aria-valuetext",value);
      live.setAttribute("aria-pressed",String(s.sunLive));
    }
    const cloudy=s.windMps>9;
    if(weather.getAttribute("aria-pressed")!==String(cloudy))
      weather.setAttribute("aria-pressed",String(cloudy));
    const now=performance.now();
    if(hint.isConnected && (s.computerVisible || s.timeDirection<0)) dismiss();
    if(scrubbing!==!!s.scrub||s.paused||firstPlate!==s.plateWidth||now-lastRead>180||details!==s.computerVisible){
      scrubbing=!!s.scrub;
      firstPlate=s.plateWidth;lastRead=now;details=s.computerVisible;
      const line=`10¹⁸ addresses`+SEP+`${s.windMps.toFixed(1)} m/s`;
      const t=s.timeS-5.25;
      const magnitude=Math.abs(t).toFixed(1);
      const clock=(t<0&&magnitude!=="0.0"?"−":"")+magnitude+" s";
      const q=s.scrub;
      const depth=q?.depth;
      const water=depth==null?"":SEP+(Math.max(0,depth)*1000).toFixed(2)+" mm water";
      const site=q?"← "+(q.offset<0?"−":"+")+Math.abs(q.offset).toFixed(2)+" s →"+water:"";
      const text=readout(s.plateWidth,s.plateHeight,s.fps,s.workMs,s.timeDirection<0||t<0?clock:"",s.paused);
      if(reading.textContent!==text)reading.textContent=text;
      const said=[site,details?line:""].filter(Boolean).join("\n");
      if(guide.textContent!==said)guide.textContent=said;
    }
    setAttr("computer", "aria-pressed", String(s.computerVisible));
    setAttr("time", "aria-pressed", String(s.timeDirection === -1));
    setAttr("time", "data-paused", String(s.paused));
    setAttr("atmosphere", "data-atmosphere", s.lightingPreset);
    setAttr("atmosphere", "aria-label", labelFor(specs.get("atmosphere")!, s));
    setAttr("camera", "data-vantage", s.cameraPreset);
    setAttr("camera", "aria-label", labelFor(specs.get("camera")!, s));
    controller.syncShellUi?.({
      readout: reading.textContent ?? "",
      guide: guide.textContent ?? "",
      dock: `${s.computerVisible}|${s.timeDirection}|${s.paused}|${s.lightingPreset}|${s.cameraPreset}|${s.sunLive}|${cloudy}`,
      sunMinute: minute,
      computerVisible: s.computerVisible,
    });
  }

  function run(action: DockAction): void {
    switch (action) {
      case "computer": {
        const btn = buttons.get("computer");
        Promise.resolve()
          .then(() => controller.toggleComputerVisible())
          .then(() => {
            btn?.removeAttribute("data-fault");
            render(controller.getDockSnapshot());
          })
          .catch(() => btn?.setAttribute("data-fault", "true"));
        break;
      }
      case "atmosphere":
        controller.stepLightingPreset();
        break;
      case "camera":
        controller.stepCameraPreset();
        break;
      case "impulse":
        controller.triggerWaveImpulse();
        break;
      case "time":
        controller.toggleRewind();
        break;
    }
    render(controller.getDockSnapshot());
  }

  // The clock keeps its ordinary click and keyboard action. A horizontal
  // drag owns the clock until release, including outside the button.
  const clock=buttons.get("time")!;
  clock.style.touchAction="none";
  let press:{id:number;x:number;active:boolean}|null=null;
  let silence=false,hold=0;
  const clearClock=()=>{
    if(hold)window.clearTimeout(hold);
    hold=0;
  };
  const startClock=()=>{
    clearClock();
    if(press && !press.active){
      press.active=controller.beginScrub();
      silence=press.active;
    }
  };
  const grabClock=(e:PointerEvent)=>{
    if(press || e.button!==0)return;
    silence=false;
    press={id:e.pointerId,x:e.clientX,active:false};
    try{clock.setPointerCapture(e.pointerId);}catch{/* synthetic input */}
    hold=window.setTimeout(startClock,320);
  };
  const moveClock=(e:PointerEvent)=>{
    if(!press || press.id!==e.pointerId)return;
    const dx=e.clientX-press.x;
    if(!press.active && Math.abs(dx)>=4)startClock();
    if(press.active)controller.scrubBy(dx);
  };
  const releaseClock=(e?:PointerEvent)=>{
    if(!press || (e && press.id!==e.pointerId))return;
    clearClock();
    const cancel=e?.type!=="pointerup";
    if(!cancel)moveClock(e!);
    const active=press.active;
    press=null;
    if(active)void controller.finishScrub(cancel);
  };
  const blurClock=()=>releaseClock();
  clock.addEventListener("pointerdown",grabClock);
  clock.addEventListener("pointermove",moveClock);
  clock.addEventListener("pointerup",releaseClock);
  clock.addEventListener("pointercancel",releaseClock);
  clock.addEventListener("lostpointercapture",releaseClock);
  window.addEventListener("blur",blurClock);

  const onClick = (ev: MouseEvent): void => {
    const btn = (ev.target as Element | null)?.closest<HTMLButtonElement>("button.dock-btn");
    if (!btn || !dockEl.contains(btn)) return;
    const action = btn.dataset.action as DockAction | undefined;
    if (!action) return;
    if(action==="atmosphere"){
      show(track.hidden);
      if(ev.detail===0 && !track.hidden)slider.focus({preventScroll:true});
      return;
    }
    if(action==="time" && silence && ev.detail>0){silence=false;ev.preventDefault();btn.blur();return;}
    run(action);
    // A pointer press leaves Space free for the global pause binding.
    if (ev.detail > 0) btn.blur();
  };

  const onKey = (ev: KeyboardEvent): void => {
    if(!dockEl.isConnected)return;
    if (ev.defaultPrevented || ev.metaKey || ev.ctrlKey || ev.altKey) return;
    const target = ev.target as HTMLElement | null;
    if(ev.key==="Escape"&&!track.hidden){
      show(false);sun.focus({preventScroll:true});ev.preventDefault();return;
    }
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
    // Key auto-repeat is ignored: one press, one action (one splash, one preset step).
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
      window.removeEventListener("pointerdown",hide,true);
      releaseClock();
      clock.removeEventListener("pointerdown",grabClock);
      clock.removeEventListener("pointermove",moveClock);
      clock.removeEventListener("pointerup",releaseClock);
      clock.removeEventListener("pointercancel",releaseClock);
      clock.removeEventListener("lostpointercapture",releaseClock);
      window.removeEventListener("blur",blurClock);
      reading.remove();
      guide.remove();
      dockEl.removeEventListener("click", onClick);
      window.removeEventListener("keydown", onKey);
      dockEl.replaceChildren();
      buttons.clear();
    },
  };
}
