/// <reference types="vite/client" />
import { openPlate, linkPlate, type OpticalCanvas } from "./plateGL";
/** Present a native optical command at its exact raster extent. */
export interface PlateMachine {
  memory: WebAssembly.Memory;
  ss_plate_source(): number;
  ss_plate_prepare(): number;
  ss_plate_select(plane: number, fresh: number): number;
  ss_plate_part(part: number): number;
  ss_plate_cut?(part: number): number;
  ss_plate_dirty_select?(plane: number, fresh: number): number;
  ss_plate_dirty_cut?(part: number): number;
}

export class NativePlate {
  private surface!: HTMLCanvasElement;
  private cpu: CanvasRenderingContext2D | null = null;
  private upload: WebGLTexture | null = null;
  private fbo: WebGLFramebuffer | null = null;
  private copied = -1;
  private pixelOrigin:WebGLUniformLocation|null=null;
  originX=0;
  originY=0;
  get outputWidth(){return this.surface.width;}
  get outputHeight(){return this.surface.height;}
  private touchRay: WebGLUniformLocation | null = null;
  private hitTarget: WebGLFramebuffer | null = null;
  private hitStorage: WebGLRenderbuffer | null = null;
  private readonly hitBytes = new Uint8Array(16);
  private rasterW = 0;
  private rasterH = 0;
  private lost = false;
  private linking: WebGLProgram | null = null;
  private earlySource = "";
  private completion?: number;
  get compiling(): boolean {
    return !!this.linking && this.completion !== undefined &&
      !this.gl!.getProgramParameter(this.linking, this.completion);
  }
  private revision = 0;
  private check?:()=>void;
  private left=0;
  private bottom=0;
  private width=0;
  private height=0;
  windowId=0;
  observe(view?:StageView):void {
    if(this.check){const test=this.check;this.check=undefined;test();}
    if(!view)return;
    const left=view.x-this.originX,bottom=this.outputHeight-(view.y-this.originY)-view.visibleHeight;
    if(left!==this.left || bottom!==this.bottom || view.visibleWidth!==this.width || view.visibleHeight!==this.height){
      this.left=left;this.bottom=bottom;
      this.width=view.visibleWidth;this.height=view.visibleHeight;
      this.windowId++;
    }
  }
  // One optical observation per address, shared across world ticks.
  // Store the two exact ray words. Water, lighting and pick never use
  // a saved color. The color attachment is transient during a change.
  private sandSampler:WebGLUniformLocation|null=null;
  private ebb:WebGLUniformLocation|null=null;
  private repeat:WebGLUniformLocation|null=null;
  private optics?:{frame:WebGLFramebuffer,source:WebGLTexture,color:WebGLRenderbuffer,w:number,h:number};
  private valid=false;
  private readonly priorCam=new Uint32Array(14);
  private readonly priorStamps=new Float32Array(128*4);
  private readonly priorStampBits=new Uint32Array(this.priorStamps.buffer);
  private readonly curStamps=new Float32Array(128*4);
  private readonly curStampBits=new Uint32Array(this.curStamps.buffer);
  private priorCount=0;
  private key="";
  private warmed=false;
  private warmDone=false;
  private warmHandle=0;
  private warmSync:WebGLSync|null=null;
  onWarm?:()=>void;
  lastUploadBytes=0;
  get warmReady():boolean{
    return this.unavailable || this.lost || this.warmDone;
  }
  private cancelWarm():void{
    if(this.warmHandle){
      clearTimeout(this.warmHandle);
      this.warmHandle=0;
    }
    if(this.warmSync && this.gl && !this.gl.isContextLost()){
      this.gl.deleteSync(this.warmSync);
    }
    this.warmSync=null;
  }
  private releaseSand(gl:WebGL2RenderingContext){
    const saved=this.optics;
    if(saved){
      gl.deleteTexture(saved.source);
      gl.deleteRenderbuffer(saved.color);
      gl.deleteFramebuffer(saved.frame);
    }
    this.valid=false;
    this.optics=undefined;
  }
  private ensureOptics(gl:WebGL2RenderingContext,w:number,h:number):boolean{
    if(this.optics && (w!==this.optics.w || h!==this.optics.h))this.releaseSand(gl);
    if(this.optics)return true;
    const frame=gl.createFramebuffer()!,source=gl.createTexture()!,color=gl.createRenderbuffer()!;
    gl.bindFramebuffer(gl.FRAMEBUFFER,frame);
    gl.bindRenderbuffer(gl.RENDERBUFFER,color);
    gl.renderbufferStorage(gl.RENDERBUFFER,gl.RGBA8,w,h);
    gl.framebufferRenderbuffer(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT0,gl.RENDERBUFFER,color);
    gl.bindRenderbuffer(gl.RENDERBUFFER,null);
    gl.activeTexture(gl.TEXTURE4);
    gl.bindTexture(gl.TEXTURE_2D,source);
    gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.NEAREST);
    gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,gl.NEAREST);
    gl.texStorage2D(gl.TEXTURE_2D,1,gl.RG32UI,w,h);
    gl.framebufferTexture2D(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT1,gl.TEXTURE_2D,source,0);
    gl.drawBuffers([gl.COLOR_ATTACHMENT0,gl.COLOR_ATTACHMENT1]);
    const ok=gl.checkFramebufferStatus(gl.FRAMEBUFFER)===gl.FRAMEBUFFER_COMPLETE;
    gl.bindTexture(gl.TEXTURE_2D,null);
    gl.bindFramebuffer(gl.FRAMEBUFFER,null);
    this.optics={frame,source,color,w,h};
    this.valid=false;
    if(!ok){this.releaseSand(gl);return false;}
    return true;
  }
  private ensureHitTarget(gl:WebGL2RenderingContext):boolean{
    if(this.hitTarget)return true;
    const target=gl.createFramebuffer(),storage=gl.createRenderbuffer();
    if(!target || !storage){
      gl.deleteFramebuffer(target);gl.deleteRenderbuffer(storage);
      return false;
    }
    gl.bindRenderbuffer(gl.RENDERBUFFER,storage);
    gl.renderbufferStorage(gl.RENDERBUFFER,gl.RGBA8,4,1);
    gl.bindRenderbuffer(gl.RENDERBUFFER,null);
    gl.bindFramebuffer(gl.FRAMEBUFFER,target);
    gl.framebufferRenderbuffer(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT0,gl.RENDERBUFFER,storage);
    const ok=gl.checkFramebufferStatus(gl.FRAMEBUFFER)===gl.FRAMEBUFFER_COMPLETE;
    gl.bindFramebuffer(gl.FRAMEBUFFER,null);
    if(!ok){
      gl.deleteFramebuffer(target);gl.deleteRenderbuffer(storage);
      return false;
    }
    this.hitTarget=target;this.hitStorage=storage;
    return true;
  }
  private scheduleWarm():void{
    if(this.warmed || this.warmHandle || this.unavailable || this.lost)return;
    const run=()=>{
      this.warmHandle=0;
      if(this.warmed || this.unavailable || this.lost)return;
      const gl=this.gl;
      if(!gl || !this.program || gl.isContextLost())return;
      const w=this.outputWidth,h=this.outputHeight;
      if(w<1 || h<1 || gl.drawingBufferWidth!==w || gl.drawingBufferHeight!==h)return;
      this.warmed=true;
      if(!this.sandSampler || !this.ensureOptics(gl,w,h))return;
      const hadValid=this.valid;
      try{
        gl.useProgram(this.program);
        gl.activeTexture(gl.TEXTURE4);
        if(!hadValid){
          gl.bindTexture(gl.TEXTURE_2D,null);
          gl.bindFramebuffer(gl.FRAMEBUFFER,this.optics!.frame);
          gl.viewport(0,0,w,h);
          if(this.touchRay)gl.uniform2f(this.touchRay,0,0);
          if(this.ebb)gl.uniform1i(this.ebb,0);
          gl.uniform1i(this.repeat,0);
          gl.enable(gl.SCISSOR_TEST);
          gl.scissor(0,0,1,1);
          gl.drawArrays(gl.TRIANGLES,0,3);
          gl.disable(gl.SCISSOR_TEST);
          this.valid=false;
        }
        if(this.touchRay && this.ensureHitTarget(gl)){
          gl.bindFramebuffer(gl.FRAMEBUFFER,this.hitTarget);
          gl.viewport(0,0,4,1);
          gl.activeTexture(gl.TEXTURE4);
          gl.bindTexture(gl.TEXTURE_2D,this.optics!.source);
          if(this.ebb)gl.uniform1i(this.ebb,0);
          gl.uniform1i(this.repeat,1);
          gl.uniform2f(this.touchRay,.5,.5);
          gl.drawArrays(gl.TRIANGLES,0,3);
        }
      }finally{
        if(this.touchRay)gl.uniform2f(this.touchRay,0,0);
        if(this.ebb)gl.uniform1i(this.ebb,0);
        gl.uniform1i(this.repeat,0);
        gl.activeTexture(gl.TEXTURE4);
        gl.bindTexture(gl.TEXTURE_2D,hadValid && this.optics ? this.optics.source : null);
        gl.bindFramebuffer(gl.FRAMEBUFFER,null);
        gl.viewport(0,0,gl.drawingBufferWidth,gl.drawingBufferHeight);
        this.warmSync=gl.fenceSync(gl.SYNC_GPU_COMMANDS_COMPLETE,0);
        gl.flush();
      }
      const started=performance.now();
      const poll=()=>{
        this.warmHandle=0;
        if(this.unavailable || this.lost || !this.gl || this.gl.isContextLost()){
          this.warmSync=null;
          this.warmDone=true;
          this.onWarm?.();
          return;
        }
        if(this.warmSync){
          const st=this.gl.clientWaitSync(this.warmSync,0,0);
          if(st!==this.gl.ALREADY_SIGNALED && st!==this.gl.CONDITION_SATISFIED &&
             st!==this.gl.WAIT_FAILED && performance.now()-started<2500){
            this.warmHandle=setTimeout(poll,8) as unknown as number;
            return;
          }
          this.gl.deleteSync(this.warmSync);
          this.warmSync=null;
        }
        this.warmDone=true;
        this.onWarm?.();
      };
      this.warmHandle=setTimeout(poll,4) as unknown as number;
    };
    this.warmHandle=setTimeout(run,0) as unknown as number;
  }
  private drawSand(gl:WebGL2RenderingContext,buf:ArrayBufferLike,offset:number,w:number,h:number,fullH:number){
    const words=new Uint32Array(buf,offset,128);
    const lens=new Float32Array(buf,offset,128);
    const count=Math.min(128,Math.max(0,Math.trunc(lens[96])));
    const firstN=Math.min(count,16);
    for(let i=0;i<firstN*4;i++)this.curStamps[i]=lens[32+i];
    if(count>16){
      const ext=new Float32Array(buf,offset+612,(count-16)*4);
      this.curStamps.set(ext,64);
    }
    const savePrior=(key:string)=>{
      for(let i=0;i<11;i++)this.priorCam[i]=words[i];
      this.priorCam[11]=words[12];
      this.priorCam[12]=words[13];
      this.priorCam[13]=words[14];
      if(count>0)this.priorStamps.set(this.curStamps.subarray(0,count*4),0);
      this.priorCount=count;
      this.key=key;
    };
    const key=[w,h,fullH,this.windowId,this.originX,this.originY].join("/");
    if(!this.sandSampler || !(words[103] || (count>16 && lens[103]>0))){
      this.valid=false;
      savePrior(key);
      if(this.ebb)gl.uniform1i(this.ebb,0);
      gl.uniform1i(this.repeat,0);
      this.present(gl);return;
    }
    gl.activeTexture(gl.TEXTURE4);
    const hadOptics=!!this.optics && this.optics.w===w && this.optics.h===h;
    if(!this.ensureOptics(gl,w,h)){
      savePrior(key);
      if(this.ebb)gl.uniform1i(this.ebb,0);
      gl.uniform1i(this.repeat,0);
      this.present(gl);return;
    }
    let fullDirty=!hadOptics || !this.valid || this.key!==key;
    if(!fullDirty){
      for(let i=0;i<11;i++){if(this.priorCam[i]!==words[i]){fullDirty=true;break;}}
      if(!fullDirty && (this.priorCam[11]!==words[12] || this.priorCam[12]!==words[13] || this.priorCam[13]!==words[14])){
        fullDirty=true;
      }
    }
    let sx0=w,sy0=h,sx1=0,sy1=0,hasDirty=false;
    if(!fullDirty){
      const maxN=Math.max(this.priorCount,count);
      const dirtyMounds:Array<[number,number,number,number]>=[];
      const pushMound=(fx:number,fz:number,fr:number,fh:number)=>{
        if(!(fr>0) || !(fh<0))return;
        for(let k=0;k<dirtyMounds.length;k++){
          const m=dirtyMounds[k];
          if(m[0]===fx && m[1]===fz && m[2]===fr && Math.abs(m[3])>=Math.abs(fh))return;
        }
        dirtyMounds.push([fx,fz,fr,fh]);
      };
      const addOverlappingMounds=(px:number,pz:number,pr:number)=>{
        for(let m=0;m<this.priorCount;m++){
          const mh=this.priorStamps[m*4+3];
          if(mh<0){
            const mx=this.priorStamps[m*4],mz=this.priorStamps[m*4+1],mr=this.priorStamps[m*4+2];
            if(Math.hypot(mx-px,mz-pz)<=1.9*(mr+pr)+.02)pushMound(mx,mz,mr,mh);
          }
        }
        for(let m=0;m<count;m++){
          const mh=this.curStamps[m*4+3];
          if(mh<0){
            const mx=this.curStamps[m*4],mz=this.curStamps[m*4+1],mr=this.curStamps[m*4+2];
            if(Math.hypot(mx-px,mz-pz)<=1.9*(mr+pr)+.02)pushMound(mx,mz,mr,mh);
          }
        }
      };
      for(let i=0;i<maxN;i++){
        const inOld=i<this.priorCount,inNew=i<count;
        const b=i*4;
        const sameBits=inOld && inNew &&
          this.priorStampBits[b]===this.curStampBits[b] &&
          this.priorStampBits[b+1]===this.curStampBits[b+1] &&
          this.priorStampBits[b+2]===this.curStampBits[b+2] &&
          this.priorStampBits[b+3]===this.curStampBits[b+3];
        if(sameBits)continue;
        const ox=inOld?this.priorStamps[b]:0,oz=inOld?this.priorStamps[b+1]:0;
        const orad=inOld?this.priorStamps[b+2]:0,oh=inOld?this.priorStamps[b+3]:0;
        const nx=inNew?this.curStamps[b]:0,nz=inNew?this.curStamps[b+1]:0;
        const nrad=inNew?this.curStamps[b+2]:0,nh=inNew?this.curStamps[b+3]:0;
        const oldPos=inOld && oh>0,newPos=inNew && nh>0;
        if(oldPos || newPos){
          const sameGeom=inOld && inNew && oh>=0 && nh>=0 &&
            this.priorStampBits[b]===this.curStampBits[b] &&
            this.priorStampBits[b+1]===this.curStampBits[b+1] &&
            this.priorStampBits[b+2]===this.curStampBits[b+2];
          if(!sameGeom){fullDirty=true;break;}
          addOverlappingMounds(nx,nz,nrad);
        }
        if(inOld && (oh<0 || (this.priorStampBits[b+3]&0x80000000)!==0)){
          pushMound(ox,oz,orad,oh<0?oh:-1e-4);
        }
        if(inNew && (nh<0 || (this.curStampBits[b+3]&0x80000000)!==0)){
          pushMound(nx,nz,nrad,nh<0?nh:-1e-4);
        }
      }
      if(!fullDirty && dirtyMounds.length>0){
        const roX=lens[0],roY=lens[1],roZ=lens[2],uFullW=lens[3];
        const fwX=lens[4],fwY=lens[5],fwZ=lens[6],uFullH=lens[7];
        const rtX=lens[8],rtY=lens[9],rtZ=lens[10];
        const upX=lens[12],upY=lens[13],upZ=lens[14];
        const pixOX=this.originX,pixOY=fullH-this.originY-h;
        const clip=this.windowId!==0 && (this.width!==w || this.height!==h);
        const vx0=clip?Math.max(0,this.left):0,vy0=clip?Math.max(0,this.bottom):0;
        const vx1=clip?Math.min(w,this.left+this.width):w,vy1=clip?Math.min(h,this.bottom+this.height):h;
        const visArea=Math.max(1,(vx1-vx0)*(vy1-vy0));
        for(let k=0;k<dirtyMounds.length && !fullDirty;k++){
          const [fx,fz,fr,fh]=dirtyMounds[k];
          const rad=1.9*fr+.015;
          let negCap=0,posCut=0;
          for(let m=0;m<this.priorCount;m++){
            const mx=this.priorStamps[m*4],mz=this.priorStamps[m*4+1],mr=this.priorStamps[m*4+2],mh=this.priorStamps[m*4+3];
            if(Math.hypot(mx-fx,mz-fz)<=1.9*(mr+fr)+.02){
              if(mh<0)negCap+=1.08*(-mh);
              else if(mh>0)posCut+=1.12*mh;
            }
          }
          let newNegCap=0,newPosCut=0;
          for(let m=0;m<count;m++){
            const mx=this.curStamps[m*4],mz=this.curStamps[m*4+1],mr=this.curStamps[m*4+2],mh=this.curStamps[m*4+3];
            if(Math.hypot(mx-fx,mz-fz)<=1.9*(mr+fr)+.02){
              if(mh<0)newNegCap+=1.08*(-mh);
              else if(mh>0)newPosCut+=1.12*mh;
            }
          }
          const cap=Math.max(1.08*Math.abs(fh),negCap,newNegCap);
          const cut=Math.max(posCut,newPosCut);
          const pz0=fz-rad,pz1=fz+rad;
          const b0=-.075*pz0,b1=-.075*pz1;
          const rInland=Math.max(0,-4-pz0);
          const dune=rInland>0?.045*rInland+.35:0;
          const bedMin=Math.min(b0,b1)-.18;
          const bedMax=Math.max(b0,b1)+.18+dune;
          const yMin=bedMin-.30*cap-cut-.65;
          const yMax=bedMax+cap+.25;
          let bx0=Infinity,by0=Infinity,bx1=-Infinity,by1=-Infinity;
          for(let c=0;c<8;c++){
            const px=(c&1)?fx+rad:fx-rad;
            const py=(c&2)?yMax:yMin;
            const pz=(c&4)?pz1:pz0;
            const vx=px-roX,vy=py-roY,vz=pz-roZ;
            const cz=vx*fwX+vy*fwY+vz*fwZ;
            if(!(cz>1e-3)){fullDirty=true;break;}
            const inv=1/(.72*cz);
            const ndcX=(vx*rtX+vy*rtY+vz*rtZ)*inv;
            const ndcY=(vx*upX+vy*upY+vz*upZ)*inv;
            const gx=.5*(ndcX*uFullH+uFullW)-pixOX;
            const gy=.5*(ndcY*uFullH+uFullH)-pixOY;
            if(gx<bx0)bx0=gx;if(gx>bx1)bx1=gx;
            if(gy<by0)by0=gy;if(gy>by1)by1=gy;
          }
          if(fullDirty)break;
          const rx0=Math.max(vx0,Math.floor(bx0)-4);
          const ry0=Math.max(vy0,Math.floor(by0)-4);
          const rx1=Math.min(vx1,Math.ceil(bx1)+4);
          const ry1=Math.min(vy1,Math.ceil(by1)+4);
          if(rx1>rx0 && ry1>ry0){
            if(rx0<sx0)sx0=rx0;if(ry0<sy0)sy0=ry0;
            if(rx1>sx1)sx1=rx1;if(ry1>sy1)sy1=ry1;
            hasDirty=true;
          }
        }
        if(!fullDirty && hasDirty && (sx1-sx0)*(sy1-sy0)>.75*visArea){
          fullDirty=true;
        }
      }
    }
    savePrior(key);
    const {frame,source}=this.optics!;
    if(this.ebb)gl.uniform1i(this.ebb,0);
    if(fullDirty){
      gl.uniform1i(this.repeat,0);
      gl.bindTexture(gl.TEXTURE_2D,null);
      gl.bindFramebuffer(gl.FRAMEBUFFER,frame);
      this.present(gl);
      gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER,null);
      const clip=this.windowId!==0;
      const x=clip?this.left:0,y=clip?this.bottom:0;
      const x1=clip?x+this.width:w,y1=clip?y+this.height:h;
      gl.blitFramebuffer(x,y,x1,y1,x,y,x1,y1,gl.COLOR_BUFFER_BIT,gl.NEAREST);
      gl.invalidateFramebuffer(gl.READ_FRAMEBUFFER,[gl.COLOR_ATTACHMENT0]);
      gl.bindFramebuffer(gl.READ_FRAMEBUFFER,null);
      gl.bindTexture(gl.TEXTURE_2D,source);
      this.valid=true;
      return;
    }
    if(hasDirty){
      gl.uniform1i(this.repeat,0);
      gl.bindTexture(gl.TEXTURE_2D,null);
      gl.bindFramebuffer(gl.FRAMEBUFFER,frame);
      gl.enable(gl.SCISSOR_TEST);
      gl.scissor(sx0,sy0,sx1-sx0,sy1-sy0);
      gl.drawArrays(gl.TRIANGLES,0,3);
      gl.disable(gl.SCISSOR_TEST);
      gl.invalidateFramebuffer(gl.FRAMEBUFFER,[gl.COLOR_ATTACHMENT0]);
      gl.bindFramebuffer(gl.FRAMEBUFFER,null);
    }
    gl.uniform1i(this.repeat,1);
    gl.bindTexture(gl.TEXTURE_2D,source);
    this.present(gl);
  }
  private present(gl:WebGL2RenderingContext):void {
    const clip=this.windowId!==0 && (this.width!==gl.drawingBufferWidth || this.height!==gl.drawingBufferHeight);
    if(clip){
      gl.enable(gl.SCISSOR_TEST);
      gl.scissor(this.left,this.bottom,this.width,this.height);
    }
    gl.drawArrays(gl.TRIANGLES,0,3);
    if(clip)gl.disable(gl.SCISSOR_TEST);
  }
  private checkedRevision = -1;
  get generation() { return this.revision; }

  attach(surface: OpticalCanvas): this {
    this.surface = surface;
    const pending=surface.pendingOptics;
    delete surface.pendingOptics;
    this.gl = openPlate(surface);
    if (!this.gl) {
      this.cpu=surface.getContext("2d",{alpha:false});
      if (!this.cpu) throw Error("No native display surface");
      this.unavailable=true;
    } else {
      this.completion=this.gl.getExtension("KHR_parallel_shader_compile")?.COMPLETION_STATUS_KHR;
      if (pending && this.gl===pending.gl) {
        this.linking=pending.program;
        this.earlySource=pending.source;
      }
      surface.addEventListener("webglcontextlost", e=>{e.preventDefault();this.lost=true;});
      surface.addEventListener("webglcontextrestored", ()=>{
        this.cancelWarm();
        this.warmed=false;
        this.warmDone=false;
        this.optics=undefined;this.valid=false;this.textures=[];this.layout=[];this.program=null;this.linking=null;this.upload=null;this.fbo=null;
        this.hitTarget=null;this.hitStorage=null;this.touchRay=null;
        this.priorCount=0;this.key="";
        this.rasterW=this.rasterH=0;
        this.lost=false;this.copied=-1;this.revision++;
      });
    }
    return this;
  }

  // CPU optics share the same on-screen aperture. Transfer only a new
  // completed frame, at identical extents, with no filter or fit operation.
  copy(source: HTMLCanvasElement, id: number): boolean {
    const {width:w,height:h}=source;
    if(w!==this.surface.width || h!==this.surface.height || this.lost) return false;
    if(this.copied===id) return true;
    if(this.cpu) this.cpu.drawImage(source,0,0);
    else {
      const gl=this.gl!;
      this.upload ??= gl.createTexture();
      this.fbo ??= gl.createFramebuffer();
      gl.activeTexture(gl.TEXTURE4);
      gl.bindTexture(gl.TEXTURE_2D,this.upload);
      gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA8,gl.RGBA,gl.UNSIGNED_BYTE,source);
      gl.bindFramebuffer(gl.READ_FRAMEBUFFER,this.fbo);
      gl.framebufferTexture2D(gl.READ_FRAMEBUFFER,gl.COLOR_ATTACHMENT0,gl.TEXTURE_2D,this.upload,0);
      gl.blitFramebuffer(0,0,w,h,0,h,w,0,gl.COLOR_BUFFER_BIT,gl.NEAREST);
      gl.bindFramebuffer(gl.READ_FRAMEBUFFER,null);
    }
    this.copied=id;
    return true;
  }

  read(): Uint8ClampedArray {
    const {width,height}=this.surface;
    if(this.cpu) return this.cpu.getImageData(0,0,width,height).data;
    const gl=this.gl!,line=width*4;
    const raw=new Uint8Array(line*height);
    gl.readPixels(0,0,width,height,gl.RGBA,gl.UNSIGNED_BYTE,raw);
    const out=new Uint8ClampedArray(raw.length);
    for(let row=0;row<height;row++)out.set(raw.subarray(row*line,(row+1)*line),(height-row-1)*line);
    return out;
  }
  private gl: WebGL2RenderingContext | null = null;
  private program: WebGLProgram | null = null;
  private extra: WebGLUniformLocation | null = null;
  private params: WebGLUniformLocation | null = null;
  private textures: WebGLTexture[] = [];
  private layout: string[] = [];
  private unavailable = false;
  private linear = false;
  submitted = 0;
  get available() { return !this.unavailable; }
  get interrupted() { return this.lost || this.gl?.isContextLost() === true; }

  private init(ex: PlateMachine): void {
    const gl=this.gl!;
    this.linear=!!gl.getExtension("OES_texture_float_linear");
    const bytes=new Uint8Array(ex.memory.buffer,ex.ss_plate_source());
    const source=new TextDecoder().decode(bytes.slice(0,bytes.indexOf(0)));
    // A cached module from another release must use its own optical ABI.
    if(this.linking && source!==this.earlySource){
      gl.deleteProgram(this.linking);
      this.linking=null;
    }
    const program=this.linking ?? linkPlate(gl,source);
    this.earlySource="";
    this.linking=null;
    if(!gl.getProgramParameter(program,gl.LINK_STATUS)){
      const error=gl.getProgramInfoLog(program);
      gl.deleteProgram(program);
      throw Error(error || "optical program link failed");
    }
    gl.useProgram(program);
    this.program = program;
    this.params = gl.getUniformLocation(program,"u[0]");
    this.extra = gl.getUniformLocation(program,"extra[0]");
    this.touchRay = gl.getUniformLocation(program,"touchRay");
    this.pixelOrigin=gl.getUniformLocation(program,"pixelOrigin");
    this.sandSampler=gl.getUniformLocation(program,"sandRay");
    this.repeat=gl.getUniformLocation(program,"reuseSand");
    this.ebb=gl.getUniformLocation(program,"ebb");
    gl.uniform1i(this.sandSampler,4);
    gl.disable(gl.DITHER);
    gl.disable(gl.DEPTH_TEST);
    for(let i=0;i<4;i++) gl.uniform1i(gl.getUniformLocation(program,"plane"+i),i);
  }

  draw(ex: PlateMachine, fullW: number, fullH: number): boolean {
    const w=this.outputWidth,h=this.outputHeight;
    if (this.unavailable || this.lost) return false;
    try {
      if (!this.program) this.init(ex);
      const gl = this.gl!;
      if (gl.isContextLost()) return false;
      if(gl.drawingBufferWidth!==w || gl.drawingBufferHeight!==h) throw Error("native raster unavailable");
      gl.viewport(0,0,w,h);
      gl.uniform2f(this.pixelOrigin,this.originX,fullH-this.originY-h);
      const offset = ex.ss_plate_prepare();
      if (!offset) return false;
      const buf = ex.memory.buffer;
      const cmd = new Uint32Array(buf,offset+512,25);
      const lens=new Float32Array(buf,offset,128);
      gl.uniform4fv(this.params,lens);
      if(lens[96]>16 || lens[100]>6)gl.uniform4fv(this.extra,new Float32Array(buf,offset+612,146*4));
      let uploadedBytes=0;
      for(let i=0;i<cmd[0];i++){
        const o=1+6*i,ptr=cmd[o],nx=cmd[o+1],ny=cmd[o+2],nz=cmd[o+3],ch=cmd[o+4];
        const target=nz>1?gl.TEXTURE_3D:gl.TEXTURE_2D;
        const internal=ch===4?gl.RGBA32F:ch===2?gl.RG32F:gl.R32F;
        const format=ch===4?gl.RGBA:ch===2?gl.RG:gl.RED;
        const linear=cmd[o+5]!==0 && this.linear;
        gl.activeTexture(gl.TEXTURE0+i);
        const key=[nx,ny,nz,ch,linear].join("/");
        const fresh=this.layout[i]!==key;
        if(fresh){
          if(this.textures[i])gl.deleteTexture(this.textures[i]);
          const tex=gl.createTexture()!;
          this.textures[i]=tex;this.layout[i]=key;
          gl.bindTexture(target,tex);
          gl.texParameteri(target,gl.TEXTURE_MIN_FILTER,linear?gl.LINEAR:gl.NEAREST);
          gl.texParameteri(target,gl.TEXTURE_MAG_FILTER,linear?gl.LINEAR:gl.NEAREST);
          gl.texParameteri(target,gl.TEXTURE_WRAP_S,gl.CLAMP_TO_EDGE);
          gl.texParameteri(target,gl.TEXTURE_WRAP_T,gl.CLAMP_TO_EDGE);
          if(nz>1){
            gl.texParameteri(target,gl.TEXTURE_WRAP_R,gl.CLAMP_TO_EDGE);
            gl.texStorage3D(target,1,internal,nx,ny,nz);
          }else gl.texStorage2D(target,1,internal,nx,ny);
        } else gl.bindTexture(target,this.textures[i]);
        const dirtyCount=ex.ss_plate_dirty_select && ex.ss_plate_dirty_cut
          ? ex.ss_plate_dirty_select(i,+fresh)
          : -1;
        if(dirtyCount>=0 && ex.ss_plate_dirty_cut){
          if(i===3 && (fresh||dirtyCount>0))this.valid=false;
          if(dirtyCount>0){
            gl.pixelStorei(gl.UNPACK_ROW_LENGTH,nx);
            if(nz>1)gl.pixelStorei(gl.UNPACK_IMAGE_HEIGHT,ny);
            try {
              for(let j=0;j<dirtyCount;j++){
                const at=ex.ss_plate_dirty_cut(j);
                const [x,y,width,height]=new Uint32Array(buf,at,4);
                const first=ptr+4*ch*(y*nx+x);
                if(nz>1){
                  const words=(((nz-1)*ny+(height-1))*nx+width)*ch;
                  gl.texSubImage3D(target,0,x,y,0,width,height,nz,format,gl.FLOAT,
                    new Float32Array(buf,first,words));
                  uploadedBytes+=width*height*nz*ch*4;
                }else{
                  const words=((height-1)*nx+width)*ch;
                  gl.texSubImage2D(target,0,x,y,width,height,format,gl.FLOAT,
                    new Float32Array(buf,first,words));
                  uploadedBytes+=width*height*ch*4;
                }
              }
            } finally {
              if(nz>1)gl.pixelStorei(gl.UNPACK_IMAGE_HEIGHT,0);
              gl.pixelStorei(gl.UNPACK_ROW_LENGTH,0);
            }
          }
        } else {
          const count=ex.ss_plate_select(i,+fresh);
          if(i===3 && (fresh||count>0))this.valid=false;
          if(count>0 && ex.ss_plate_cut){
            // the parent already holds all field rows. read each cut in place,
            // then restore the default stride before the next texture or pick.
            gl.pixelStorei(gl.UNPACK_ROW_LENGTH,nx);
            try {
              for(let j=0;j<count;j++){
                const at=ex.ss_plate_cut(j);
                const [x,y,width,height]=new Uint32Array(buf,at,4);
                const first=ptr+4*ch*(y*nx+x);
                const words=((height-1)*nx+width)*ch;
                gl.texSubImage2D(target,0,x,y,width,height,format,gl.FLOAT,
                  new Float32Array(buf,first,words));
                uploadedBytes+=width*height*ch*4;
              }
            } finally {
              gl.pixelStorei(gl.UNPACK_ROW_LENGTH,0);
            }
          }else if(count>=0){
            for(let j=0;j<count;j++){
              const at=ex.ss_plate_part(j);
              const [source,x,y,width,height]=new Uint32Array(buf,at,5);
              gl.texSubImage2D(target,0,x,y,width,height,format,gl.FLOAT,
                new Float32Array(buf,source,width*height*ch));
              uploadedBytes+=width*height*ch*4;
            }
          }else if(fresh || cmd[o+5]!==2){
            const data=new Float32Array(buf,ptr,nx*ny*nz*ch);
            if(nz>1)gl.texSubImage3D(target,0,0,0,0,nx,ny,nz,format,gl.FLOAT,data);
            else gl.texSubImage2D(target,0,0,0,nx,ny,format,gl.FLOAT,data);
            uploadedBytes+=nx*ny*nz*ch*4;
          }
        }
      }
      this.lastUploadBytes=uploadedBytes;
      this.drawSand(gl,buf,offset,w,h,fullH);
      if (this.checkedRevision!==this.revision) {
        const generation=this.checkedRevision=this.revision;
        this.check=()=>{
          if (this.gl!==gl || generation!==this.revision || this.lost) return;
          const error=gl.getError();
          if (error!==gl.NO_ERROR && error!==gl.CONTEXT_LOST_WEBGL && !gl.isContextLost()) {
            this.unavailable=true;
            console.warn("Using native CPU optics after failed dispatch");
          }
        };
      }
      this.copied=-1;
      // touchRay is already in absolute physical coordinates. the
      // four local readback texels never receive the display offset.
      this.rasterW=fullW;this.rasterH=fullH;
      this.submitted++;
      if(this.submitted===1 && !this.warmed)this.scheduleWarm();
      return true;
    } catch (e) {
      if (this.lost || this.gl?.isContextLost()) return false;
      console.warn("Using native CPU optics",e);
      this.unavailable=true;
      return false;
    }
  }

  // Query the ray that was actually visible when the visitor touched.
  // The camera, lattice, wash and birth-filtered relief are still bound.
  // Read only this contact, without advancing time or submitting a frame.
  pick(nx: number, ny: number) {
    const gl=this.gl, ray=this.touchRay, w=this.rasterW, h=this.rasterH;
    if(!gl || !ray || !this.program || !w || !h || this.lost ||
       this.unavailable || this.copied>=0 || gl.isContextLost()) return null;
    const x=Math.min(w-1,Math.max(0,Math.floor(nx*w)))+.5;
    const y=h-.5-Math.min(h-1,Math.max(0,Math.floor(ny*h)));
    if(!this.ensureHitTarget(gl))return null;
    try {
      gl.bindFramebuffer(gl.FRAMEBUFFER,this.hitTarget);
      gl.viewport(0,0,4,1);
      gl.uniform2f(ray,x,y);
      gl.drawArrays(gl.TRIANGLES,0,3);
      gl.readPixels(0,0,4,1,gl.RGBA,gl.UNSIGNED_BYTE,this.hitBytes);
    } finally {
      gl.uniform2f(ray,0,0);
      gl.bindFramebuffer(gl.FRAMEBUFFER,null);
      gl.viewport(0,0,gl.drawingBufferWidth,gl.drawingBufferHeight);
    }
    const d=new DataView(this.hitBytes.buffer);
    const kind=d.getFloat32(12,true);
    if(kind!==0 && kind!==1 && kind!==2)return null;
    return {hitKind:kind as 0|1|2,x:d.getFloat32(0,true),y:d.getFloat32(4,true),z:d.getFloat32(8,true)};
  }

  dispose(): void {
    this.cancelWarm();
    if(this.gl)this.releaseSand(this.gl);
    this.gl?.deleteRenderbuffer(this.hitStorage);
    this.gl?.deleteFramebuffer(this.hitTarget);
    for(const t of this.textures)this.gl?.deleteTexture(t);
    if(this.program)this.gl?.deleteProgram(this.program);
    if(this.linking)this.gl?.deleteProgram(this.linking);
    this.gl?.deleteFramebuffer(this.fbo);
    this.gl?.deleteTexture(this.upload);
    this.gl?.getExtension("WEBGL_lose_context")?.loseContext();
    this.gl=null;
    this.unavailable=true;
  }
}
