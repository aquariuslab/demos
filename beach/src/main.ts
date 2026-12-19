import { BeachComputerApp, type BeachComputerController } from "./engine/BeachComputerApp";
import { mountBeachUi } from "./ui";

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
        project?(canvas:HTMLCanvasElement,view:StageView):{x:number;y:number;width:number;height:number};
        rect?(canvas:HTMLCanvasElement):DOMRect;
      };
      material?:Uint32Array;
      worker?:(uri:string)=>string;
      machine?:(root:HTMLElement,shrink:()=>void)=>Promise<{
        open:boolean;show(on:boolean):void;read(lens:Float64Array):void;close():void;
      }>;
      memory:WebAssembly.Memory;
      acquire():Promise<{mod:WebAssembly.Module,bytes:ProgramSource}>;
      tide():Promise<{bank:number,byteLength:number}>;
      register(name:string, boot:()=>MountedStage):void;
    };

    __aquariusBeach?: BeachComputerController;
  }
}

interface MountedStage {
  hold(held:boolean):void;
  close():Promise<void>;
}

function boot(): MountedStage {
  const beachCanvas = document.getElementById("beach-viewport") as HTMLCanvasElement | null;
  const computerCanvas = document.getElementById("computer-viewport") as HTMLCanvasElement | null;
  const dockEl = document.getElementById("instrument-dock");

  if (!beachCanvas || !computerCanvas || !dockEl) {
    throw new Error("Missing aquarius-beach stage mount elements");
  }

  let ui: ReturnType<typeof mountBeachUi> | null = null;
  const app = new BeachComputerApp({
    beachCanvas,
    computerCanvas,
    onDock(snapshot) {
      ui?.render(snapshot);
    },
  });

  ui = mountBeachUi(app, { dockEl });
  window.__aquariusBeach = app;
  app.start();
  return {
    hold(held){
      if(held){
        app.setMachineHeld(true);
        app.stop();
        delete window.__aquariusBeach;
      }else{
        window.__aquariusBeach=app;
        app.resize();
        app.setMachineHeld(false);
        app.start();
      }
    },
    async close(){
      ui?.dispose();
      try {await app.releaseStage();}
      finally {
        app.dispose();
        if(window.__aquariusBeach===app)delete window.__aquariusBeach;
      }
    }
  };
}

if(window.__aquariusStage)window.__aquariusStage.register("beach",boot);
else boot();
