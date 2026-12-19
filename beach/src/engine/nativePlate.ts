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
  private eroded=false;
  private ebb:WebGLUniformLocation|null=null;
  private repeat:WebGLUniformLocation|null=null;
  private optics?:{frame:WebGLFramebuffer,source:WebGLTexture,color:WebGLRenderbuffer,w:number,h:number};
  private valid=false;
  private prior=new Uint32Array(81+58*4);
  private key="";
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
  private drawSand(gl:WebGL2RenderingContext,buf:ArrayBufferLike,offset:number,w:number,h:number){
    const words=new Uint32Array(buf,offset,128);
    const count=new Float32Array(buf,offset+96*4,1)[0];
    if(!this.sandSampler || !words[103]){
      this.valid=false;
      gl.uniform1i(this.repeat,0);
      this.present(gl);return;
    }
    const key=[w,h,this.windowId,this.originX,this.originY].join("/");
    let same=this.valid && this.key===key;
    // Position, frame, detector extent, relief and its active masks.
    // Time and tide affect the incoming ray. Test its exact word on the glass.
    const check=(data:Uint32Array,from:number,to:number,at:number,depths=0)=>{
      for(let i=from;i<to;i++,at++){
        // A receding positive footprint can affect the clearance bound
        // on a crossed chord. Those rays never enter the saved field.
        // Keep the support and sign here, and all negative heights.
        const raw=data[i];
        const word=i<depths && (i&3)===3 && raw<0x80000000?0:raw;
        const old=this.prior[at];
        if(old!==word){
          this.prior[at]=word;
          // Float bits order negative magnitudes. A shrinking pile can
          // keep a proven miss. A growing one or a new support cannot.
          if(this.ebb && i<depths && (i&3)===3 && word>=0x80000000 && word<old)this.eroded=true;
          else same=false;
        }
      }
    }
    check(words,0,11,0);check(words,12,15,11);check(words,32,97,14,96);check(words,102,104,79);
    if(count>16)check(new Uint32Array(buf,offset+612,58*4),0,58*4,81,48*4);
    this.key=key;
    gl.activeTexture(gl.TEXTURE4);
    if(this.optics && (w!==this.optics.w || h!==this.optics.h))this.releaseSand(gl);
    if(!this.optics){
      const frame=gl.createFramebuffer()!,source=gl.createTexture()!,color=gl.createRenderbuffer()!;
      gl.bindFramebuffer(gl.FRAMEBUFFER,frame);
      gl.bindRenderbuffer(gl.RENDERBUFFER,color);
      gl.renderbufferStorage(gl.RENDERBUFFER,gl.RGBA8,w,h);
      gl.framebufferRenderbuffer(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT0,gl.RENDERBUFFER,color);
      gl.bindRenderbuffer(gl.RENDERBUFFER,null);
      gl.bindTexture(gl.TEXTURE_2D,source);
      gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.NEAREST);
      gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,gl.NEAREST);
      gl.texStorage2D(gl.TEXTURE_2D,1,gl.RG32UI,w,h);
      gl.framebufferTexture2D(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT1,gl.TEXTURE_2D,source,0);
      gl.drawBuffers([gl.COLOR_ATTACHMENT0,gl.COLOR_ATTACHMENT1]);
      const ok=gl.checkFramebufferStatus(gl.FRAMEBUFFER)===gl.FRAMEBUFFER_COMPLETE;
      gl.bindFramebuffer(gl.FRAMEBUFFER,null);
      this.optics={frame,source,color,w,h};
      if(!ok){this.releaseSand(gl);gl.uniform1i(this.repeat,0);this.present(gl);return;}
      same=false;
    }
    const {frame,source}=this.optics;
    if(!same)this.eroded=false;
    gl.uniform1i(this.ebb,+this.eroded);
    gl.uniform1i(this.repeat,+same);
    gl.bindTexture(gl.TEXTURE_2D,same?source:null);
    if(same){this.present(gl);return;}
    gl.bindFramebuffer(gl.FRAMEBUFFER,frame);
    this.present(gl);
    gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER,null);
    const clip=this.windowId!==0;
    const x=clip?this.left:0,y=clip?this.bottom:0;
    const x1=clip?x+this.width:w,y1=clip?y+this.height:h;
    gl.blitFramebuffer(x,y,x1,y1,x,y,x1,y1,gl.COLOR_BUFFER_BIT,gl.NEAREST);
    gl.invalidateFramebuffer(gl.READ_FRAMEBUFFER,[gl.COLOR_ATTACHMENT0]);
    gl.bindFramebuffer(gl.READ_FRAMEBUFFER,null);
    this.valid=true;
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
        this.optics=undefined;this.valid=false;this.textures=[];this.layout=[];this.program=null;this.linking=null;this.upload=null;this.fbo=null;
        this.hitTarget=null;this.hitStorage=null;this.touchRay=null;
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
      if(lens[96]>16)gl.uniform4fv(this.extra,new Float32Array(buf,offset+612,58*4));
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
          }
        }else if(fresh || cmd[o+5]!==2){
          const data=new Float32Array(buf,ptr,nx*ny*nz*ch);
          if(nz>1)gl.texSubImage3D(target,0,0,0,0,nx,ny,nz,format,gl.FLOAT,data);
          else gl.texSubImage2D(target,0,0,0,nx,ny,format,gl.FLOAT,data);
        }
      }
      this.drawSand(gl,buf,offset,w,h);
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
    if(!this.hitTarget){
      const target=gl.createFramebuffer(), storage=gl.createRenderbuffer();
      if(!target || !storage){
        gl.deleteFramebuffer(target);gl.deleteRenderbuffer(storage);
        return null;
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
        return null;
      }
      this.hitTarget=target;this.hitStorage=storage;
    }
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
