/// <reference types="vite/client" />
import resolveSource from "../../native/resolve.frag?raw";
import { contained, linkPlate, openPlate, type OpticalCanvas } from "./plateGL";
/** Present a native optical command at its exact raster extent. */
export interface PlateMachine {
  memory: WebAssembly.Memory;
  ss_plate_source(): number;
  ss_plate_wake?(x:number,y:number,w:number,h:number,rows:number):number;
  ss_plate_clip?(program:number,reset:number):number;
  ss_plate_max_axis(size:number): void;
  ss_plate_prepare(): number;
  ss_plate_camera?(yaw:number,pitch:number,zoom:number):number;
  ss_plate_page_order?(): number;
  ss_plate_boxes?(plane:number,empty:number): number;
  ss_plate_box?(plane:number,part:number): number;
  ss_plate_hwm_frame?(): number;
}

// A 64^3 page number field is the inverse of the occupied address list.
// Read the native list directly. One integer point per occupied address
// rebuilds the exact inverse, in parallel, in the receiving context.
const addressVertex = `#version 300 es
precision highp int;
precision highp float;
layout(location=0) in uint slot;
flat out uint page;
void main(){
  uvec2 xy=uvec2(slot&511u,slot>>9u);
  gl_Position=vec4((vec2(xy)+.5)/256.-1.,0.,1.);
  gl_PointSize=1.;
  page=uint(gl_VertexID)+1u;
}
`;
const addressFragment = `#version 300 es
precision highp int;
flat in uint page;
layout(location=0) out uint value;
void main(){value=page;}
`;
class WaterPages {
  readonly program: WebGLProgram;
  private readonly table: WebGLTexture;
  private readonly target: WebGLFramebuffer;
  private readonly vao: WebGLVertexArrayObject;
  private readonly order: WebGLBuffer;
  private readonly empty = new Uint32Array(4);
  ready = false;
  constructor(private readonly gl: WebGL2RenderingContext) {
    const p=this.program=gl.createProgram()!;
    const add=(kind:number,source:string)=>{
      const shader=gl.createShader(kind)!;
      gl.shaderSource(shader,source);gl.compileShader(shader);
      gl.attachShader(p,shader);gl.deleteShader(shader);
    };
    add(gl.VERTEX_SHADER,addressVertex);add(gl.FRAGMENT_SHADER,addressFragment);
    gl.linkProgram(p);gl.flush();
    this.table=gl.createTexture()!;
    gl.activeTexture(gl.TEXTURE4);gl.bindTexture(gl.TEXTURE_2D,this.table);
    gl.texStorage2D(gl.TEXTURE_2D,1,gl.R16UI,512,512);
    gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.NEAREST);
    gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,gl.NEAREST);
    this.target=gl.createFramebuffer()!;
    gl.bindFramebuffer(gl.FRAMEBUFFER,this.target);
    gl.framebufferTexture2D(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT0,gl.TEXTURE_2D,this.table,0);
    const complete=gl.checkFramebufferStatus(gl.FRAMEBUFFER)===gl.FRAMEBUFFER_COMPLETE;
    gl.bindFramebuffer(gl.FRAMEBUFFER,null);
    this.vao=gl.createVertexArray()!;this.order=gl.createBuffer()!;
    gl.bindVertexArray(this.vao);gl.bindBuffer(gl.ARRAY_BUFFER,this.order);
    gl.bufferData(gl.ARRAY_BUFFER,4096*4,gl.DYNAMIC_DRAW);
    gl.vertexAttribIPointer(0,1,gl.UNSIGNED_INT,4,0);gl.enableVertexAttribArray(0);
    gl.bindBuffer(gl.ARRAY_BUFFER,null);gl.bindVertexArray(null);
    if(!complete){this.dispose();throw Error("integer water table unavailable");}
  }
  publish(slots:Uint32Array,ray:WebGLProgram,w:number,h:number){
    const gl=this.gl;
    gl.activeTexture(gl.TEXTURE4);gl.bindTexture(gl.TEXTURE_2D,this.table);
    gl.bindFramebuffer(gl.FRAMEBUFFER,this.target);
    gl.viewport(0,0,512,512);
    // Clear all dry addresses even on a rewind from a fuller volume.
    gl.clearBufferuiv(gl.COLOR,0,this.empty);
    if(slots.length){
      gl.useProgram(this.program);gl.bindVertexArray(this.vao);
      gl.bindBuffer(gl.ARRAY_BUFFER,this.order);gl.bufferSubData(gl.ARRAY_BUFFER,0,slots);
      gl.drawArrays(gl.POINTS,0,slots.length);
      gl.bindBuffer(gl.ARRAY_BUFFER,null);gl.bindVertexArray(null);
      gl.useProgram(ray);
    }
    gl.bindFramebuffer(gl.FRAMEBUFFER,null);gl.viewport(0,0,w,h);
  }
  dispose(){
    const gl=this.gl;
    gl.deleteVertexArray(this.vao);gl.deleteBuffer(this.order);
    gl.deleteFramebuffer(this.target);gl.deleteTexture(this.table);
    gl.deleteProgram(this.program);
  }
}

export class NativePlate {
  private pages: WaterPages | null = null;
  private surface!: HTMLCanvasElement;
  private cpu: CanvasRenderingContext2D | null = null;
  private upload: WebGLTexture | null = null;
  private fbo: WebGLFramebuffer | null = null;
  private copied = -1;
  private lost = false;
  // Three specializations of the same optical model. The intact column
  // never samples a density volume or intersects a triangular shard.
  private resolve: WebGLProgram | null = null;
  private frame: WebGLTexture | null = null;
  private target: WebGLFramebuffer | null = null;
  private extent = "";
  private completePlate=false;
  private intact: WebGLProgram | null = null;
  private loose: WebGLProgram | null = null;
  private direct: WebGLProgram | null = null;
  private bindings = new WeakMap<WebGLProgram, WebGLUniformLocation|null>();
  private source = "";
  onInvalidate?: () => void;
  private completion?: number;
  private linking(program: WebGLProgram|null): boolean {
    return !!program && !this.bindings.has(program) && this.completion!==undefined &&
      !this.gl!.getProgramParameter(program,this.completion);
  }
  private earlySource = "";
  private revision = 0;
  private check?:()=>void;
  private left=0;
  private bottom=0;
  private width=0;
  private height=0;
  windowId=0;
  // The largest offset in the optical integral is 1.49 texels, with
  // linear interpolation. Two neighbouring rays suffice on each side.
  // Pair the same adjacent rays for fwidth on odd window origins.
  private rim=0;
  private borderX=0;
  private borderY=0;
  private imageX=0;
  private imageY=0;
  private readonly wake=new WeakMap<WebGLProgram,WebGLUniformLocation|null>();
  private readonly origins=new WeakMap<WebGLProgram,WebGLUniformLocation|null>();
  private resolved:WebGLUniformLocation|null=null;
  private preserve=false;
  private resolveRim:WebGLUniformLocation|null=null;
  observe(view?:StageView,area?:StageArea):void {
    if(this.check){const test=this.check;this.check=undefined;test();}
    if(!view)return;
    const bottom=view.height-view.y-view.visibleHeight;
    const imageX=area?.x??0,imageY=area?view.height-area.y-area.height:0;
    const rim=area&&(area.width!==view.width||area.height!==view.height)?2:0;
    if(this.rim!==rim||this.imageX!==imageX||this.imageY!==imageY){
      this.rim=rim;this.imageX=imageX;this.imageY=imageY;
      this.borderX=rim+(imageX&1);this.borderY=rim+(imageY&1);
      this.completePlate=false;
      this.windowId++;
    }
    if(view.x!==this.left || bottom!==this.bottom || view.visibleWidth!==this.width || view.visibleHeight!==this.height){
      this.completePlate=false;
      this.left=view.x;this.bottom=bottom;
      this.width=view.visibleWidth;this.height=view.visibleHeight;
      this.windowId++;
    }
  }
  private present(gl:WebGL2RenderingContext,spans?:Float32Array):void {
    const clip=this.windowId!==0 && (this.width!==gl.drawingBufferWidth || this.height!==gl.drawingBufferHeight);
    if(clip){
      gl.enable(gl.SCISSOR_TEST);
      gl.scissor(this.left,this.bottom,this.width,this.height);
    }
    if(spans && this.resolved && this.preserve){
      const n=spans[0];
      if(n){
        gl.uniform4fv(this.resolved,spans,1,n*4);
        gl.drawArrays(gl.TRIANGLES,3,n*6);
      }
    }else gl.drawArrays(gl.TRIANGLES,0,3);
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
      if(pending && pending.gl===this.gl) {
        if(pending.resolveSource===resolveSource) {
          this.resolve=pending.resolve;
          this.intact=pending.intact;
          this.earlySource=pending.source;
        } else {
          this.gl.deleteProgram(pending.resolve);
          this.gl.deleteProgram(pending.intact);
        }
      }
      surface.addEventListener("webglcontextlost", e=>{e.preventDefault();this.lost=true;});
      surface.addEventListener("webglcontextrestored", ()=>{
        this.pages=null;this.residentKey="";this.residentOwner=null;
        this.textures=[];this.layout=[];this.program=null;this.intact=this.loose=this.direct=null;this.source="";this.upload=null;this.fbo=null;
        this.resolve=null;this.target=null;this.frame=null;this.extent="";
        this.lost=false;this.copied=-1;this.revision++;this.onInvalidate?.();
      });
    }
    return this;
  }

  // CPU optics share the same on-screen aperture. Transfer only a new
  // completed frame, at identical extents, with no filter or fit operation.
  copy(source: HTMLCanvasElement, id: number): boolean {
    const {width:w,height:h}=source;
    const x=this.imageX,y=h-this.imageY-this.surface.height;
    if(x<0||y<0||x+this.surface.width>w||y+this.surface.height>h||this.lost)return false;
    if(this.copied===id) return true;
    if(this.cpu) this.cpu.drawImage(source,-x,-y);
    else {
      const gl=this.gl!;
      this.upload ??= gl.createTexture();
      this.fbo ??= gl.createFramebuffer();
      gl.activeTexture(gl.TEXTURE4);
      gl.bindTexture(gl.TEXTURE_2D,this.upload);
      gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA8,gl.RGBA,gl.UNSIGNED_BYTE,source);
      gl.bindFramebuffer(gl.READ_FRAMEBUFFER,this.fbo);
      gl.framebufferTexture2D(gl.READ_FRAMEBUFFER,gl.COLOR_ATTACHMENT0,gl.TEXTURE_2D,this.upload,0);
      gl.blitFramebuffer(x,y,x+this.surface.width,y+this.surface.height,0,this.surface.height,this.surface.width,0,gl.COLOR_BUFFER_BIT,gl.NEAREST);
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
  private params: WebGLUniformLocation | null = null;
  private textures: WebGLTexture[] = [];
  private layout: string[] = [];
  private unavailable = false;
  private linear = false;
  submitted = 0;
  /** Equal-volume parcel equivalents in the most recently displayed layer. */
  pooled = 0;
  get available() { return !this.unavailable; }

  private link(source: string): WebGLProgram {
    const gl=this.gl!;
    this.completion=gl.getExtension("KHR_parallel_shader_compile")?.COMPLETION_STATUS_KHR;
    return linkPlate(gl,source);
  }

  private init(ex: PlateMachine): void {
    const gl=this.gl!;
    this.linear=!!gl.getExtension("OES_texture_float_linear");
    ex.ss_plate_max_axis(gl.getParameter(gl.MAX_3D_TEXTURE_SIZE));
    this.resolve ??= this.link(resolveSource);
    const bytes=new Uint8Array(ex.memory.buffer,ex.ss_plate_source());
    this.source=new TextDecoder().decode(bytes.slice(0,bytes.indexOf(0)));
    const intactSource=contained(this.source);
    if(this.intact && intactSource!==this.earlySource){
      gl.deleteProgram(this.intact);
      this.intact=null;
    }
    this.earlySource="";
    this.intact ??= this.link(intactSource);
  }

  // A camera move or tap does not require the volume or fracture programs.
  prepareLiquid(): void {
    if (!this.gl || !this.source || this.lost || this.unavailable) return;
    this.direct ??= this.link(this.source.replace("#version 300 es","#version 300 es\n#define DIRECT_DENSITY 1"));
  }

  private use(program: WebGLProgram) {
    const gl=this.gl!;
    if(program===this.program)return;
    // A long sheet can move in and out of the paged layout many times
    // during a spill. Never synchronise with the GPU to rebind a program.
    if(this.bindings.has(program)){
      gl.useProgram(program);
      this.params=this.bindings.get(program)!;
      this.program=program;
      return;
    }
    if(!gl.getProgramParameter(program,gl.LINK_STATUS)){
      const error=[gl.getProgramInfoLog(program),...(gl.getAttachedShaders(program)||[]).map(s=>gl.getShaderInfoLog(s))].filter(Boolean).join(" ");
      gl.deleteProgram(program);
      throw Error(error || "optical program link failed");
    }
    gl.useProgram(program);
    this.program = program;
    this.params = gl.getUniformLocation(program,"u[0]");
    this.bindings.set(program,this.params);
    this.origins.set(program,gl.getUniformLocation(program,"rayOrigin"));
    this.wake.set(program,gl.getUniformLocation(program,"wake[0]"));
    gl.disable(gl.DITHER);
    gl.disable(gl.DEPTH_TEST);
    let active=0;
    for(let i=0;i<6;i++){
      const slot=gl.getUniformLocation(program,"plane"+i);
      if(slot!==null){gl.uniform1i(slot,i);active|=1<<i;}
    }
    this.usedPlanes.set(program,active);
  }

  // Colour and coverage share one texel per physical pixel. Reallocate
  // only on a real extent change, never on a change of scene or speed.
  private beginFrame(w:number,h:number): void {
    const gl=this.gl!;
    gl.viewport(0,0,w,h);
    gl.uniform2f(this.origins.get(this.program!)!,this.imageX-this.borderX,this.imageY-this.borderY);
    const key=w+"x"+h;
    gl.activeTexture(gl.TEXTURE6);
    this.target ??= gl.createFramebuffer();
    gl.bindFramebuffer(gl.FRAMEBUFFER,this.target);
    if(this.extent!==key) {
      if(this.frame)gl.deleteTexture(this.frame);
      this.frame=gl.createTexture();
      gl.bindTexture(gl.TEXTURE_2D,this.frame);
      gl.texStorage2D(gl.TEXTURE_2D,1,gl.RGBA8,w,h);
      gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.LINEAR);
      gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,gl.LINEAR);
      gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_S,gl.CLAMP_TO_EDGE);
      gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_T,gl.CLAMP_TO_EDGE);
      gl.framebufferTexture2D(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT0,gl.TEXTURE_2D,this.frame,0);
      if(gl.checkFramebufferStatus(gl.FRAMEBUFFER)!==gl.FRAMEBUFFER_COMPLETE)throw Error("native coverage target unavailable");
      this.extent=key;
    }
    gl.bindTexture(gl.TEXTURE_2D,null);
  }
  private finishFrame(spans?:Float32Array): void {
    const gl=this.gl!;
    gl.bindFramebuffer(gl.FRAMEBUFFER,null);
    gl.bindTexture(gl.TEXTURE_2D,this.frame);
    gl.useProgram(this.resolve);
    gl.uniform2f(this.resolveRim,this.borderX,this.borderY);
    gl.viewport(0,0,this.surface.width,this.surface.height);
    this.present(gl,spans);
    gl.useProgram(this.program);
  }

  // Native support belongs to a receiving texture. A different receiver
  // or an intervening issuer needs a new zero-initialized texture.
  private static receivers=new WeakMap<PlateMachine,NativePlate>();
  private issuer:PlateMachine|null=null;
  private usedPlanes=new WeakMap<WebGLProgram,number>();
  private uploadedHash: number[] = [-1, -1, -1, -1, -1, -1];
  private residentKey="";
  private residentOwner:PlateMachine|null=null;
  draw(ex: PlateMachine, w: number, h: number, field="", view?:Float32Array): boolean {
    if (this.unavailable || this.lost) return false;
    try {
      if (!this.source) this.init(ex);
      if (!this.program) {
        if (this.linking(this.intact)||this.linking(this.resolve))return false;
        const gl=this.gl!;
        if (!gl.getProgramParameter(this.resolve!,gl.LINK_STATUS))throw Error("coverage program unavailable");
        // The sampler binding belongs to the linked program. Looking
        // it up after the optical draw can synchronise WebKit with the
        // entire pending ray pass. Bind once, before submitting any rays.
        gl.useProgram(this.resolve);
        gl.uniform1i(gl.getUniformLocation(this.resolve!,"frame"),6);
        this.resolveRim=gl.getUniformLocation(this.resolve!,"rim");
        this.resolved=gl.getUniformLocation(this.resolve!,"wake[0]");
        this.preserve=!!gl.getContextAttributes()?.preserveDrawingBuffer;
      }
      const gl = this.gl!;
      if (gl.isContextLost()) return false;
      if(gl.drawingBufferWidth!==this.surface.width || gl.drawingBufferHeight!==this.surface.height)
        throw Error("native raster unavailable");
      const cameraHeight=h;
      w=this.surface.width+(this.rim ? 5 : 0);
      h=this.surface.height+(this.rim ? 5 : 0);
      gl.viewport(0,0,w,h);
      // The GL field and native command have a common successful owner.
      // A new material attempt revokes the previous grant even if linking
      // defers that attempt. finishFrame restores the ray program.
      if(this.issuer!==ex || NativePlate.receivers.get(ex)!==this){
        this.layout=[];this.uploadedHash=[-1,-1,-1,-1,-1,-1];this.residentKey="";this.residentOwner=null;
        this.issuer=ex;NativePlate.receivers.set(ex,this);this.completePlate=false;
      }
      const held=!!field && field===this.residentKey && ex===this.residentOwner &&
        this.program && this.copied<0;
      this.residentKey="";this.residentOwner=null;
      if(held && view && ex.ss_plate_camera){
        const pos=ex.ss_plate_camera(view[4],view[5],view[6]);
        if(pos){
          gl.uniform4fv(this.params,new Float32Array(ex.memory.buffer,pos,16));
          this.beginFrame(w,h);
          gl.drawArrays(gl.TRIANGLES,0,3);
          this.finishFrame();
          this.completePlate=false;
          this.residentKey=field;this.residentOwner=ex;
          this.submitted++;
          return true;
        }
      }
      const offset = ex.ss_plate_prepare();
      if (!offset) return false;
      const buf = ex.memory.buffer;
      const cmd = new Uint32Array(buf,offset+512,37);
      const lens=new Float32Array(buf,offset,128);
      const free=!!(lens[39] || lens[71] || lens[52] || !lens[19]);
      let selected=this.intact!;
      if(free){
        // Compile the paged variant only if a spill outgrows the direct volume.
        if (lens[39]===1) {
          if(!this.loose){
            if(ex.ss_plate_page_order){
              try {this.pages=new WaterPages(gl);}
              catch {this.pages=null;}
            }
            this.loose=this.link(this.pages
              ? this.source.replace("#version 300 es","#version 300 es\n#define ADDRESS_TABLE 1")
              : this.source);
          }
          selected=this.loose;
        }
        else {
          this.prepareLiquid();
          selected=this.direct!;
        }
        if (this.linking(selected)) {
          if (!this.loose || selected===this.loose || this.linking(this.loose)) return false;
          selected=this.loose;
        }
      }
      if(selected===this.loose && this.pages && !this.pages.ready){
        if(this.linking(this.pages.program))return false;
        if(!gl.getProgramParameter(this.pages.program,gl.LINK_STATUS) ||
           !gl.getProgramParameter(selected,gl.LINK_STATUS)){
          this.pages.dispose();this.pages=null;
          gl.deleteProgram(this.loose);this.loose=this.link(this.source);
          return false;
        }
        this.pages.ready=true;
      }
      this.use(selected);
      gl.uniform4fv(this.params,lens);
      const planes=free?cmd[0]:2;
      const sampled=this.usedPlanes.get(selected)!;
      /* Live Highwayman HWM1-Oracle160 + Da'at-20 dual-side predictor gate */
      let hwmDirty = 0x3f;
      let hwmHashes: Uint32Array | null = null;
      const hwmPtr = ex.ss_plate_hwm_frame?.() ?? 0;
      if (hwmPtr) {
        const hwm = new Uint32Array(buf, hwmPtr, 40);
        if (hwm[0] === 0x314d5748 && hwm[1] === 0xda020001) {
          hwmDirty = hwm[4];
          hwmHashes = hwm.subarray(6, 12);
        }
      }
      for(let i=0;i<planes;i++){
        if(i===4 && selected===this.direct)continue;
        if(!(sampled&(1<<i)))continue;
        if(i===4 && selected===this.loose && this.pages){
          const n=lens[39]===1 ? lens[63] : 0;
          if(n<0||n>4096||!Number.isInteger(n))throw Error("water page count");
          this.pages.publish(new Uint32Array(buf,ex.ss_plate_page_order!(),n),selected,w,h);
          continue;
        }
        const o=1+6*i,ptr=cmd[o],nx=cmd[o+1],ny=cmd[o+2],nz=cmd[o+3],ch=cmd[o+4];
        const target=nz>1?gl.TEXTURE_3D:gl.TEXTURE_2D;
        const internal=ch===0?gl.R8:ch===4?gl.RGBA32F:ch===2?gl.RG32F:gl.R32F;
        const format=ch===4?gl.RGBA:ch===2?gl.RG:gl.RED;
        const linear=cmd[o+5]!==0 && (ch===0 || this.linear);
        gl.activeTexture(gl.TEXTURE0+i);
        // A paged field uploads only its occupied layers.
        // Physical capacity is separate from this tick's uploaded depth.
        const depth=ch===0?lens[80]:nz;
        const key=[nx,ny,depth,ch,linear].join("/");
        const empty=this.layout[i]!==key;
        if(empty){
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
            gl.texStorage3D(target,1,internal,nx,ny,depth);
          }else gl.texStorage2D(target,1,internal,nx,ny);
        } else gl.bindTexture(target,this.textures[i]);
        const ph = hwmHashes ? hwmHashes[i] : -1;
        if (!empty && hwmHashes && ((hwmDirty & (1 << i)) === 0) && this.uploadedHash[i] === ph) {
          continue;
        }
        const boxes=ex.ss_plate_boxes?.(i,+empty)??0;
        if(boxes && ex.ss_plate_box){
          for(let part=0;part<boxes;part++){
            const pos=ex.ss_plate_box(i,part);
            if(!pos)continue;
            const box=new Uint32Array(buf,pos,7);
            const x=box[1],y=box[2],z=box[3],dx=box[4],dy=box[5],dz=box[6];
            if(nz>1)gl.texSubImage3D(target,0,x,y,z,dx,dy,dz,format,gl.UNSIGNED_BYTE,
              new Uint8Array(buf,box[0],dx*dy*dz));
            else gl.texSubImage2D(target,0,x,y,dx,dy,format,gl.FLOAT,
              new Float32Array(buf,box[0],dx*dy*ch));
          }
          this.uploadedHash[i] = ph;
          continue;
        }
        const data=ch===0?new Uint8Array(buf,ptr,nx*ny*nz):new Float32Array(buf,ptr,nx*ny*nz*ch);
        if(nz>1)gl.texSubImage3D(target,0,0,0,0,nx,ny,nz,format,ch===0?gl.UNSIGNED_BYTE:gl.FLOAT,data);
        else gl.texSubImage2D(target,0,0,0,nx,ny,format,gl.FLOAT,data);
        this.uploadedHash[i] = ph;
      }
      const reset=!this.completePlate || this.copied>=0 || this.extent!==w+"x"+h;
      this.completePlate=false;
      const kind=selected===this.intact?1:selected===this.direct?2:3;
      const cut=ex.ss_plate_clip?.(kind,+reset)??cameraHeight;
      const rows=reset||cut>=cameraHeight?h:Math.max(0,Math.min(h,cut-this.imageY+this.borderY));
      this.beginFrame(w,h);
      let display:Float32Array|undefined;
      const spans=this.wake.get(selected);
      if(!reset && spans && ex.ss_plate_wake){
        const ptr=ex.ss_plate_wake(this.imageX-this.borderX,this.imageY-this.borderY,w,h,rows);
        const data=new Float32Array(buf,ptr,257);
        const n=data[0];
        // A cropped backing field has a different origin from the glass.
        // Only reuse its normalized spans when both address spaces agree.
        if(!this.rim)display=data;
        if(n){
          gl.uniform4fv(spans,data,1,n*4);
          gl.drawArrays(gl.TRIANGLES,3,n*6);
        }
      }else{
        if(rows<h){gl.enable(gl.SCISSOR_TEST);gl.scissor(0,0,w,rows);}
        gl.drawArrays(gl.TRIANGLES,0,3);
        if(rows<h)gl.disable(gl.SCISSOR_TEST);
      }
      this.finishFrame(display);
      this.completePlate=true;
      if(this.checkedRevision!==this.revision) {
        const revision=this.checkedRevision=this.revision;
        // Read the error on the next turn. A synchronous read here stalls
        // the first swap until all submitted GPU commands have drained.
        this.check=()=>{
          if(this.gl!==gl || this.lost || this.revision!==revision) return;
          // The loss flag can precede the queued contextlost event. Only a
          // real dispatch error on this live generation selects CPU optics.
          const error=gl.getError();
          if(error!==gl.NO_ERROR && error!==gl.CONTEXT_LOST_WEBGL && !gl.isContextLost()) {
            console.warn("Using native CPU optics after failed dispatch");
            this.unavailable=true;
            this.onInvalidate?.();
          }
        };
        // This check runs at the next opportunity. Request it: a plate at
        // rest would otherwise keep a failed first dispatch on the screen.
        this.onInvalidate?.();
      }
      this.copied=-1;
      this.pooled=lens[72];
      this.residentKey=field;this.residentOwner=ex;
      this.submitted++;
      return true;
    } catch (e) {
      if(this.lost || this.gl?.isContextLost()) return false;
      this.gl?.bindFramebuffer(this.gl.FRAMEBUFFER,null);
      console.warn("Using native CPU optics",e);
      this.unavailable=true;
      return false;
    }
  }

  dispose(): void {
    if(this.issuer && NativePlate.receivers.get(this.issuer)===this)NativePlate.receivers.delete(this.issuer);
    this.issuer=null;
    this.pages?.dispose();this.pages=null;this.residentOwner=null;this.residentKey="";
    for(const t of this.textures)this.gl?.deleteTexture(t);
    this.onInvalidate=undefined;
    if(this.intact)this.gl?.deleteProgram(this.intact);
    if(this.loose)this.gl?.deleteProgram(this.loose);
    if(this.direct)this.gl?.deleteProgram(this.direct);
    if(this.resolve)this.gl?.deleteProgram(this.resolve);
    this.gl?.deleteTexture(this.frame);
    this.gl?.deleteFramebuffer(this.target);
    this.gl?.deleteFramebuffer(this.fbo);
    this.gl?.deleteTexture(this.upload);
    this.gl?.getExtension("WEBGL_lose_context")?.loseContext();
    this.gl=null;
    this.unavailable=true;
  }
}
