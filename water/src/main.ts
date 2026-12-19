import { WaterComputerApp, type WaterComputerController } from "./engine/WaterComputerApp";
import { mountInstrumentUi, type InstrumentUiHandle } from "./ui";

declare global {
  // The cutaway needs a byte copy only where a compiled module cannot
  // be posted to a worker. A site member stays in its original bank.
  interface LensLane {
    postMessage(message:unknown):void;
    terminate():void;
  }
  type ProgramSource = Pick<ArrayBuffer, "byteLength" | "slice"> & {
    observe?:(lane:number,receive:(data:unknown)=>void)=>LensLane;
  };
  interface StageArea {readonly x:number; readonly y:number; readonly width:number; readonly height:number;}
  interface StageView {
    readonly width:number; readonly height:number;
    readonly x:number; readonly y:number;
    readonly visibleWidth:number; readonly visibleHeight:number;
    readonly dpr:number; readonly serial:number; readonly interval:number;
  }
  interface Window {
    __aquariusStage?: {
      display?:{
        request(canvas:HTMLCanvasElement,fn:(time:number,view:StageView)=>void):number;
        cancel(handle:number):void;
        read(canvas:HTMLCanvasElement):StageView;
        rect?(canvas:HTMLCanvasElement):DOMRect;
        project?(canvas:HTMLCanvasElement,view:StageView):StageArea;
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

    __aquariusWater?: WaterComputerController;
  }
}

interface MountedStage {
  hold(held:boolean):void;
  close():Promise<void>;
}

function boot(): MountedStage {
  const waterCanvas = document.getElementById("water-viewport") as HTMLCanvasElement | null;
  const computerCanvas = document.getElementById("computer-viewport") as HTMLCanvasElement | null;
  const dockEl = document.getElementById("instrument-dock");

  if (!waterCanvas || !computerCanvas || !dockEl) {
    throw new Error("Missing aquarius-water stage mount elements");
  }

  let ui: InstrumentUiHandle | null = null;
  const app = new WaterComputerApp({
    waterCanvas,
    computerCanvas,
    onDock(snapshot) {
      ui?.render(snapshot);
    },
  });

  ui = mountInstrumentUi(app, { dockEl });
  window.__aquariusWater = app;
  app.start();
  return {
    hold(held){
      if(held){
        app.setMachineHeld(true);
        app.stop();
        delete window.__aquariusWater;
      }else{
        window.__aquariusWater=app;
        app.resize();
        app.setMachineHeld(false);
        app.start();
      }
    },
    async close(){
      ui?.dispose();
      app.dispose();
      if(window.__aquariusWater===app)delete window.__aquariusWater;
    }
  };
}

if(window.__aquariusStage)window.__aquariusStage.register("water",boot);
else boot();
