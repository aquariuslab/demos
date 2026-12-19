import { BrotComputerApp, type BrotComputerController } from "./engine/BrotComputerApp";
import { mountBrotUi, type BrotUiHandle } from "./ui";

declare global {
  // The cutaway needs a byte copy only where a compiled module cannot
  // be posted to a worker. A site member stays in its original bank.
  interface LensLane {
    postMessage(message:unknown):void;
    terminate():void;
  }
  type ProgramSource = Pick<ArrayBuffer, "byteLength" | "slice"> & {
    readonly attached?:boolean;
    observe?:(lane:number,receive:(data:unknown)=>void)=>LensLane;
  };
  interface BrotWindow {
    readonly x:number; readonly y:number;
    readonly width:number; readonly height:number;
  }
  interface BrotDisplayView {
    readonly width:number; readonly height:number;
    readonly x:number; readonly y:number;
    readonly visibleWidth:number; readonly visibleHeight:number;
    readonly dpr:number; readonly serial:number; readonly interval:number;
  }
  interface Window {
    __aquariusStage?: {
      display?:{
        request(canvas:HTMLCanvasElement,fn:(time:number,view:BrotDisplayView)=>void):number;
        cancel(handle:number):void;
        read(canvas:HTMLCanvasElement):BrotDisplayView;
        project?(canvas:HTMLCanvasElement,view:BrotDisplayView):BrotWindow;
        rect?(canvas:HTMLCanvasElement):DOMRect;
      };
      material?:Uint32Array;
      worker?:(uri:string)=>string;
      machine?:(root:HTMLElement,shrink:()=>void)=>Promise<{
        open:boolean;show(on:boolean):void;read(lens:Float64Array):void;close():void;
      }>;
      memory:WebAssembly.Memory;
      acquire():Promise<{mod:WebAssembly.Module,bytes:ProgramSource,instance:WebAssembly.Instance}>;
      register(name:string, boot:()=>MountedStage):void;
    };

    __aquariusBrot?: BrotComputerController;
  }
}

interface MountedStage {
  hold(held:boolean):void;
  close():Promise<void>;
}

function boot(): MountedStage {
  const brotCanvas = document.getElementById("brot-viewport") as HTMLCanvasElement | null;
  const computerCanvas = document.getElementById("computer-viewport") as HTMLCanvasElement | null;
  const dockEl = document.getElementById("instrument-dock");

  if (!brotCanvas || !computerCanvas || !dockEl) {
    throw new Error("Missing aquarius-brot stage mount elements");
  }

  let ui: BrotUiHandle | null = null;
  const app = new BrotComputerApp({
    brotCanvas,
    computerCanvas,
    hitsDiveHint: (x,y) => ui?.hitsDiveHint(x,y) ?? false,
    onDock(snapshot) {
      ui?.render(snapshot);
    },
  });

  ui = mountBrotUi(app, { dockEl });
  window.__aquariusBrot = app;
  app.start();
  return {
    hold(held){
      if(held){
        app.setMachineHeld(true);
        app.stop();
        delete window.__aquariusBrot;
      }else{
        window.__aquariusBrot=app;
        app.resize();
        app.setMachineHeld(false);
        app.start();
      }
    },
    async close(){
      ui?.dispose();
      app.dispose();
      await app.drained();
      if(window.__aquariusBrot===app)delete window.__aquariusBrot;
    }
  };
}

if(window.__aquariusStage)window.__aquariusStage.register("brot",boot);
else boot();
