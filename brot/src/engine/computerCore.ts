// The cutaway is a read port on the world module. Each optical worker
// receives the same immutable phase, charges, fluxes and sector readouts.
export type ComputerBackendKind = "softspace-wasm" | "standby";
export type ComputerCameraPreset = "ring" | "split" | "equator" | "pole";

export interface ComputerEngineStats {
  readonly tier: number;
  readonly backend: ComputerBackendKind;
  readonly fps: number;
  readonly avgFrameMs: number;
  readonly particles: number;
  readonly width: number;
  readonly height: number;
  readonly frameCount: number;
  readonly adapterName: string;
}

export class AquariusComputerCore {
  private readonly canvas: HTMLCanvasElement;
  private readonly display=window.__aquariusStage?.display;
  private ctx: CanvasRenderingContext2D | null = null;
  private coreEx: Record<string, any> | null = null;
  private module: WebAssembly.Module | null = null;
  private bytes: ProgramSource | null = null;
  private held = false;
  private lens: Float64Array = new Float64Array(41);

  private workers: LensLane[] = [];
  private workersReady = 0;
  private sharedRgba: SharedArrayBuffer | null = null;
  private sharedBytes: Uint8Array | null = null;
  private assembleImg: ImageData | null = null;
  private frameInFlight = false;
  private ready = false;
  private activeFrameId = 0;
  private activeW = 0;
  private activeH = 0;
  private bandsPending = 0;
  private lastDispatchMs = 0;
  private avgFrameMs = 12.0;
  private renderedFrames = 0;

  private visibleVal = false;
  private backendVal: ComputerBackendKind = "standby";
  private cameraPreset: ComputerCameraPreset = "ring";
  private yaw = 0.24;
  private pitch = 0.48;
  private dist = 24.5;
  private pointer?: number;
  private lastPx = 0;
  private lastPy = 0;

  // The parent stays live in Wasm. Materialize its 41-word lens only
  // for Julia, an explicit observation or a visible cutaway.
  private lensDirty = false;
  private syncLens(): void {
    if (this.lensDirty) this.refresh();
  }
  private simUnitsVal = 0;
  private tickCount = 0;
  private mutationSeq = 0;
  private disposed = false;

  private readonly vesselQVal = new Float64Array(12);
  get vesselQ(): Float64Array { this.syncLens(); return this.vesselQVal; }
  private readonly vesselFluxVal = new Float64Array(12);
  get vesselFlux(): Float64Array { this.syncLens(); return this.vesselFluxVal; }
  private readonly vesselMeterNormVal = new Float32Array(12);
  get vesselMeterNorm(): Float32Array { this.syncLens(); return this.vesselMeterNormVal; }

  constructor(canvas: HTMLCanvasElement) {
    this.canvas = canvas;
  }

  // The reversible parent runs independently of its optional read port.
  // Only a visible cutaway owns an input route or a drawing context.
  private orbit?: AbortController;
  private setOrbit(on: boolean): void {
    if (!on) {
      this.orbit?.abort();
      this.orbit = undefined;
      this.pointer = undefined;
      return;
    }
    if (this.orbit) return;
    this.ctx ??= this.canvas.getContext("2d", { alpha: true });
    this.orbit = new AbortController();
    const options = { passive: true, signal: this.orbit.signal };
    this.canvas.addEventListener("pointerdown", e => {
      if (this.pointer !== undefined) return;
      this.pointer = e.pointerId;
      this.lastPx = e.clientX;
      this.lastPy = e.clientY;
      this.canvas.setPointerCapture?.(e.pointerId);
    }, options);
    window.addEventListener("pointermove", e => {
      if (this.pointer !== e.pointerId) return;
      const dx = e.clientX - this.lastPx;
      const dy = e.clientY - this.lastPy;
      this.lastPx = e.clientX;
      this.lastPy = e.clientY;
      this.yaw -= dx * 0.0065;
      this.pitch = Math.max(0.08, Math.min(1.52, this.pitch + dy * 0.0055));
    }, options);
    const release = (e: PointerEvent) => {
      if (this.pointer === e.pointerId) this.pointer = undefined;
    };
    window.addEventListener("pointerup", release, options);
    window.addEventListener("pointercancel", release, options);
    this.canvas.addEventListener("lostpointercapture", release, options);
    this.canvas.addEventListener("wheel", e => {
      this.dist = Math.max(6.0, Math.min(36.0, this.dist * (1 + e.deltaY * 0.0008)));
    }, options);
  }

  get visible(): boolean { return this.visibleVal; }
  get isVisible(): boolean { return this.visibleVal; }
  get backend(): ComputerBackendKind { return this.backendVal; }
  get activeBackend(): ComputerBackendKind { return this.backendVal; }
  get simUnits(): number { this.syncLens(); return this.simUnitsVal; }
  get ticks(): number { return this.tickCount; }
  get stateMutationSeq(): number { return this.mutationSeq; }
  get machine() { return this.coreEx; }
  get isCoreReady(): boolean { return this.coreEx !== null; }

  getSlabBreakdown(): Record<string, number> {
    return {
      computerWasmBytes: this.bytes?.byteLength ?? 0,
      computerModes: 12 * 8 * 2 + 12 * 4,
    };
  }

  get workingSlabBytes(): number {
    const b = this.getSlabBreakdown();
    return b.computerWasmBytes + b.computerModes;
  }

  getStats(): ComputerEngineStats | null {
    if (!this.coreEx) return null;
    const fps = this.avgFrameMs > 0.1 ? 1000 / this.avgFrameMs : 0;
    return {
      tier: 0,
      backend: "softspace-wasm",
      fps: Number(fps.toFixed(1)),
      avgFrameMs: Number(this.avgFrameMs.toFixed(2)),
      particles: 12,
      width: this.canvas.width || 0,
      height: this.canvas.height || 0,
      frameCount: this.renderedFrames,
      adapterName: "pure-cpu-softspace-wasm-simd128",
    };
  }

  bindMachine(ex: Record<string, any>, mod: WebAssembly.Module, bytes: ProgramSource): void {
    if (this.coreEx || this.disposed) return;
    ex.ss_v12_init();
    this.coreEx=ex;
    this.module = mod;
    this.bytes = bytes;
    this.backendVal = "softspace-wasm";
    if (this.held) ex.ss_v12_hold(performance.now()+this.clockOffset, 1);
    this.refresh();
    if (this.visibleVal) this.spawnWorkers(mod, bytes);
  }

  private spawnWorkers(mod: WebAssembly.Module, bytes: ProgramSource): void {
    const cores = typeof navigator !== "undefined" && navigator.hardwareConcurrency ? navigator.hardwareConcurrency : 4;
    const count = Math.max(2, Math.min(4, cores >= 8 ? 3 : 2));
    for (let i = 0; i < count; i++) {
      if(bytes.observe){
        this.workers.push(bytes.observe(i,msg=>this.onWorkerMessage(msg)));
        continue;
      }
      const w = new Worker(new URL("space/softspace-vessel12-worker.js", document.baseURI));
      w.onmessage = (ev) => this.onWorkerMessage(ev.data);
      this.workers.push(w);
      try {
        w.postMessage({ type: "init", workerId: i, module: mod });
      } catch {
        w.postMessage({ type: "init", workerId: i, wasmBytes: bytes.slice(0) });
      }
    }
  }

  private onWorkerMessage(msg: any): void {
    if (!msg || this.disposed) return;
    if (msg.type === "ready") {
      this.workersReady++;
      return;
    }
    if (msg.type === "band") {
      if (msg.frameId !== this.activeFrameId) return;
      if (!msg.shared && msg.buffer && this.assembleImg) {
        const dst = new Uint8Array(this.assembleImg.data.buffer, msg.y0 * this.activeW * 4, msg.buffer.byteLength);
        dst.set(new Uint8Array(msg.buffer));
      }
      this.bandsPending--;
      if (this.bandsPending <= 0) {
        this.frameInFlight = false;
        const dt = performance.now() - this.lastDispatchMs;
        if (dt > 0) {
          this.avgFrameMs = this.avgFrameMs * 0.8 + dt * 0.2;
        }
        this.ready=this.visibleVal && !this.whole;
      }
    }
  }

  private clockOrigin=performance.timeOrigin;
  private clockOffset=0;
  leaveClock(){
    const ex=this.coreEx;
    if(!ex||this.held)return null;
    const epoch=ex.ss_v12_epoch();
    if(!(epoch>=0))return null;
    const at=ex.ss_v12_read();
    return {origin:this.clockOrigin,epoch,ticks:this.tickCount,
      lens:new Float64Array(ex.memory.buffer,at,41).slice()};
  }
  resumeClock(clock:{origin:number,epoch:number,ticks:number,lens:Float64Array},paused:boolean){
    const ex=this.coreEx;
    if(!ex || this.held || !clock)return false;
    const {origin,epoch,ticks,lens}=clock;
    if(!Number.isFinite(origin)||origin<=0||origin>performance.timeOrigin||
        !Number.isFinite(epoch)||epoch<0||!Number.isSafeInteger(ticks)||ticks<1||
        !(lens instanceof Float64Array)||lens.length!==41||
        !lens.every(Number.isFinite)||!Number.isInteger(lens[2])||lens[2]<0||lens[2]>4294967295)return false;
    const shift=performance.timeOrigin-origin,now=performance.now()+shift;
    if(epoch>now||ticks>2+Math.floor((now-epoch)*.060))return false;
    new Float64Array(ex.memory.buffer,ex.ss_v12_lens_ptr(),41).set(lens);
    const n=ex.ss_v12_resume(epoch,ticks,now,paused?1:0);
    if(n<0)return false;
    this.clockOrigin=origin;this.clockOffset=shift;this.tickCount=n;
    this.refresh();
    return true;
  }

  hold(value: boolean): void {
    this.held = value;
    this.coreEx?.ss_v12_hold(performance.now()+this.clockOffset, Number(value));
  }

  due(): number {
    return this.coreEx?.ss_v12_due(performance.now()+this.clockOffset) ?? 0;
  }

  untilNextTick(): number {
    return this.coreEx?.ss_v12_until(performance.now()+this.clockOffset) ?? 4;
  }

  advanceDueSpan(room:number):number {
    const n=this.coreEx?.ss_brot_advance_due(performance.now()+this.clockOffset,room) ?? 0;
    if(n){
      this.tickCount+=n;
      this.lensDirty=true;
    }
    return n;
  }

  advance(): boolean {
    if (!this.coreEx?.ss_v12_advance()) return false;
    this.tickCount++;
    this.lensDirty = true;
    return true;
  }

  observe(commit: Float64Array): void {
    const ex = this.coreEx;
    if (!ex) return;
    new Float64Array(ex.memory.buffer, ex.ss_v12_lens_ptr(), 41).set(commit);
    ex.ss_v12_observe();
    this.tickCount++;
    this.refresh();
  }

  refresh(): void {
    const ex = this.coreEx;
    if (!ex) return;
    const offset=ex.ss_v12_read();
    if(this.lens.buffer!==ex.memory.buffer || this.lens.byteOffset!==offset)
      this.lens=new Float64Array(ex.memory.buffer,offset,41);
    this.lensDirty = false;
    this.simUnitsVal = this.lens[0];
    for (let i = 0; i < 12; i++) {
      this.vesselQVal[i] = this.lens[5+i];
      this.vesselFluxVal[i] = this.lens[17+i];
      this.vesselMeterNormVal[i] = Math.min(1, Math.abs(this.vesselFluxVal[i]) / .2218);
    }
  }

  present(ratio=window.devicePixelRatio||1): void {
    if(this.whole && this.coreEx && this.visibleVal){
      const ptr=this.coreEx.ss_v12_read();
      const q=new Float64Array(this.coreEx.memory.buffer,ptr,41);
      this.room!.read(q);
      return;
    }
    if (this.frameInFlight || !this.coreEx || !this.visibleVal ||
        !this.workers.length || this.workersReady !== this.workers.length) return;
    const view=this.display?.read(this.canvas);
    if(view && (view.visibleWidth<=0 || view.visibleHeight<=0))return;
    const rect=view?null:this.canvas.getBoundingClientRect();
    const rw=view?.width ?? Math.round(rect!.width*ratio);
    const rh=view?.height ?? Math.round(rect!.height*ratio);
    if (rw < 1 || rh < 1) return;
    if(this.ready){
      this.ready=false;
      if(this.ctx && this.assembleImg && this.activeW===rw && this.activeH===rh){
        if(this.sharedBytes && this.assembleImg.data.byteLength<=this.sharedBytes.byteLength)
          this.assembleImg.data.set(this.sharedBytes.subarray(0,this.assembleImg.data.byteLength));
        if(this.canvas.width!==rw)this.canvas.width=rw;
        if(this.canvas.height!==rh)this.canvas.height=rh;
        if(view)this.ctx.putImageData(this.assembleImg,0,0,view.x,view.y,view.visibleWidth,view.visibleHeight);
        else this.ctx.putImageData(this.assembleImg,0,0);
        this.canvas.dataset.ready="true";
        this.renderedFrames++;
      }
    }
    this.refresh();

    if (!this.assembleImg || this.assembleImg.width !== rw || this.assembleImg.height !== rh) {
      this.assembleImg = new ImageData(rw, rh);
    }

    const totalBytes = rw * rh * 4;
    const useShared = typeof SharedArrayBuffer !== "undefined" && self.crossOriginIsolated;
    if (useShared && (!this.sharedRgba || this.sharedRgba.byteLength < totalBytes)) {
      this.sharedRgba = new SharedArrayBuffer(totalBytes);
      this.sharedBytes = new Uint8Array(this.sharedRgba);
    }

    const focusRing = this.cameraPreset === "ring" ? 1 : 0;
    if (this.workersReady > 0 && this.workers.length > 0) {
      const lanes = this.workers.length;
      // Never post a view backed by the entire vessel to a cutaway worker.
      const childLens=this.bytes?.observe ? this.lens : this.lens.slice();
      this.activeFrameId++;
      this.activeW = rw;
      this.activeH = rh;
      this.bandsPending = lanes;
      this.frameInFlight = true;
      this.lastDispatchMs = performance.now();
      for (let i = 0; i < lanes; i++) {
        const y0 = Math.floor((i * rh) / lanes);
        const y1 = Math.floor(((i + 1) * rh) / lanes);
        this.workers[i].postMessage({
          type: "render",
          frameId: this.activeFrameId,
          width: rw,
          height: rh,
          y0,
          y1,
          lens: childLens,
          yaw: this.yaw,
          pitch: this.pitch,
          dist: this.dist,
          focusRing,
          sharedRgba: useShared ? this.sharedRgba : null,
        });
      }
      return;
    }

  }

  noteInput(): void { this.mutationSeq++; }

  private room?: { open:boolean; show(on:boolean):void; read(lens:Float64Array):void; close():void };
  private expanded=false;
  get whole():boolean { return !!this.room?.open; }

  async expand():Promise<void> {
    const parent=window.__aquariusStage;
    if(!parent?.machine || this.disposed)return;
    if(!this.room){
      this.room=await parent.machine(this.canvas.parentElement!,()=>{
        this.expanded=false;
        this.room?.show(false);
        void this.setVisible(true);
      });
      if(this.disposed){this.room.close();return;}
    }
    this.expanded=true;
  }

  async setVisible(visible: boolean): Promise<void> {
    if (this.disposed) return;
    this.visibleVal = visible;
    if(!visible)this.expanded=false;
    this.room?.show(visible && this.expanded);
    this.canvas.hidden = !visible || this.whole;
    this.setOrbit(!this.canvas.hidden);
    if(!visible || this.whole)this.ready=false;
    if(this.whole)return;
    if (!visible) delete this.canvas.dataset.ready;
    if (!visible) return;
    void this.canvas.getBoundingClientRect();
    this.applyRingCameraFraming();
    if (this.module && this.bytes && !this.workers.length) this.spawnWorkers(this.module, this.bytes);
  }

  private applyRingCameraFraming(): void {
    const rect = this.canvas.getBoundingClientRect();
    const w = rect.width || window.innerWidth || 604;
    const h = rect.height || window.innerHeight || 900;
    const isPortraitPane = h > w;
    this.pitch = isPortraitPane ? .87 : .81;
    this.dist = isPortraitPane ? 29 : 25.5;
  }

  setCameraPreset(preset: ComputerCameraPreset): void {
    this.cameraPreset = preset;
    if (preset === "ring") {
      this.applyRingCameraFraming();
    } else if (preset === "pole") {
      this.yaw = 0.0;
      this.pitch = 1.50;
      this.dist = 6.2;
    } else if (preset === "equator") {
      this.yaw = -0.14;
      this.pitch = 0.14;
      this.dist = 6.8;
    } else {
      this.yaw = -0.42;
      this.pitch = 0.48;
      this.dist = 7.4;
    }
  }

  resize(): void {
    if (!this.visibleVal) return;
    this.applyRingCameraFraming();
  }

  dispose(): void {
    this.setOrbit(false);
    this.room?.close();
    this.disposed = true;
    for (const w of this.workers) {
      try { w.terminate(); } catch {}
    }
    this.workers = [];
  }
}
