/// <reference types="vite/client" />
import { openPlate, linkPlate, type OpticalCanvas } from "./plateGL";
/** Present a native optical command at its exact raster extent. */
export interface PlateMachine {
  memory: WebAssembly.Memory;
  ss_plate_source(): number;
  ss_plate_prepare(): number;
}

export class NativePlate {
  private surface!: HTMLCanvasElement;
  private cpu: CanvasRenderingContext2D | null = null;
  private upload: WebGLTexture | null = null;
  private transfer: WebGLProgram | null = null;
  // Keep the camera on the complete lattice. The visible intersection
  // is in top-left pixels. WebGL alone uses bottom-left coordinates.
  private origin:WebGLUniformLocation|null=null;
  private ox=0;
  private oy=0;
  private x=0;
  private y=0;
  private vw=0;
  private vh=0;
  exposed=true;
  aperture(view?:BrotDisplayView,ox=0,oy=0):void {
    const x=(view?.x??0)-ox,y=(view?.y??0)-oy;
    const w=view?.visibleWidth??this.surface.width,h=view?.visibleHeight??this.surface.height;
    if(x===this.x && y===this.y && w===this.vw && h===this.vh && ox===this.ox && oy===this.oy)return;
    this.ox=ox;this.oy=oy;
    this.x=x;this.y=y;this.vw=w;this.vh=h;
    this.exposed=true;
  }
  private copied = -1;
  private lost = false;
  private linking: WebGLProgram | null = null;
  private earlySource = "";
  private completion?: number;
  get compiling(): boolean {
    return !!this.linking && this.completion !== undefined &&
      !this.gl!.getProgramParameter(this.linking, this.completion);
  }
  private revision = 0;
  private checkedRevision = -1;
  private checkPending = false;
  // A previous dispatch is checked on the next display opportunity.
  // A context restored meanwhile owns a different generation.
  checkDispatch(): void {
    if(!this.checkPending)return;
    this.checkPending=false;
    const gl=this.gl;
    if(!gl || this.lost || this.checkedRevision!==this.revision)return;
    const error=gl.getError();
    if(error!==gl.NO_ERROR && error!==gl.CONTEXT_LOST_WEBGL && !gl.isContextLost()){
      this.unavailable=true;
      console.warn("Using native CPU optics after failed dispatch");
    }
  }
  get generation() { return this.revision; }

  private onLostListener?: (e: Event) => void;
  private onRestoredListener?: () => void;

  attach(surface: OpticalCanvas): this {
    this.surface = surface;
    const pending=surface.pendingOptics;
    pending?.detachEarly?.();
    delete surface.pendingOptics;
    this.gl = openPlate(surface);
    if (!this.gl) {
      this.cpu=surface.getContext("2d",{alpha:false});
      if (!this.cpu) throw Error("No native display surface");
      this.unavailable=true;
    } else {
      const earlyLost = !!pending?.earlyLost || this.gl.isContextLost?.() === true;
      this.lost = earlyLost;
      this.completion = earlyLost ? undefined : this.gl.getExtension("KHR_parallel_shader_compile")?.COMPLETION_STATUS_KHR;
      if (!earlyLost && pending && pending.program && this.gl===pending.gl) {
        this.linking=pending.program;
        this.earlySource=pending.source;
      }
      this.onLostListener = (e: Event) => {
        e.preventDefault();
        this.lost = true;
        this.checkPending = false;
      };
      this.onRestoredListener = () => {
        this.textures=[];this.layout=[];this.program=null;this.linking=null;this.upload=null;this.transfer=null;
        this.orbitEpoch=-1;this.unavailable=false;this.checkPending=false;
        this.completion=this.gl?.getExtension("KHR_parallel_shader_compile")?.COMPLETION_STATUS_KHR;
        this.lost=false;this.copied=-1;this.exposed=true;this.revision++;
      };
      surface.addEventListener?.("webglcontextlost", this.onLostListener);
      surface.addEventListener?.("webglcontextrestored", this.onRestoredListener);
    }
    return this;
  }

  // CPU optics share the same on-screen aperture. Transfer only a new
  // completed frame, at identical extents, with no filter or fit operation.
  copy(source: HTMLCanvasElement, id: number): boolean {
    const {width:w,height:h}=source;
    if(w!==this.surface.width || h!==this.surface.height || this.lost) return false;
    if(this.copied===id && !this.exposed) return true;
    const {x,y,vw,vh}=this;
    if(this.cpu)this.cpu.drawImage(source,x,y,vw,vh,x,y,vw,vh);
    else {
      const gl=this.gl!;
      if(gl.isContextLost() || gl.drawingBufferWidth!==w || gl.drawingBufferHeight!==h)return false;
      // Safari can leave a complete, nonempty read framebuffer black
      // after a reversed blit. Read the addressed texel in the same
      // aperture as the orbit. Only completed exposures reach this call.
      if(!this.transfer){
        const program=linkPlate(gl,`#version 300 es
precision highp float;
precision highp int;
uniform highp sampler2D exposure;
out vec4 pixel;
void main(){
  ivec2 p=ivec2(gl_FragCoord.xy);
  p.y=textureSize(exposure,0).y-1-p.y;
  pixel=texelFetch(exposure,p,0);
}`);
        if(!gl.getProgramParameter(program,gl.LINK_STATUS)){
          gl.deleteProgram(program);
          return false;
        }
        this.transfer=program;
        gl.useProgram(program);
        gl.uniform1i(gl.getUniformLocation(program,"exposure"),4);
        gl.disable(gl.DITHER);
      }else gl.useProgram(this.transfer);
      gl.activeTexture(gl.TEXTURE4);
      if(!this.upload){
        this.upload=gl.createTexture();
        gl.bindTexture(gl.TEXTURE_2D,this.upload);
        gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.NEAREST);
        gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,gl.NEAREST);
      }else gl.bindTexture(gl.TEXTURE_2D,this.upload);
      gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA8,gl.RGBA,gl.UNSIGNED_BYTE,source);
      gl.viewport(x,h-y-vh,vw,vh);
      gl.drawArrays(gl.TRIANGLES,0,3);
      gl.useProgram(this.program);
    }
    this.exposed=false;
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
    // Only the position within an orbit cell is material-dependent.
    const material=globalThis.window?.__aquariusStage?.material;
    if(material)gl.uniform3ui(gl.getUniformLocation(program,"materialKey"),material[4096],material[4097],material[4098]);
    this.program = program;
    this.params = gl.getUniformLocation(program,"u[0]");
    this.origin = gl.getUniformLocation(program,"pixelOrigin");
    gl.disable(gl.DITHER);
    gl.disable(gl.DEPTH_TEST);
    for(let i=0;i<4;i++) gl.uniform1i(gl.getUniformLocation(program,"plane"+i),i);
  }

  private orbitEpoch = -1;
  draw(ex: PlateMachine, fullW: number, fullH: number, orbitEpoch: number): boolean {
    const {width:w,height:h}=this.surface;
    if(w+this.ox>fullW || h+this.oy>fullH)return false;
    if (this.unavailable || this.lost) return false;
    const gl = this.gl;
    if (!gl || gl.isContextLost?.()) {
      if (gl?.isContextLost?.()) this.lost = true;
      return false;
    }
    try {
      if (!this.program) this.init(ex);
      if (gl.isContextLost?.()) { this.lost = true; return false; }
      if(gl.drawingBufferWidth!==w || gl.drawingBufferHeight!==h) throw Error("native raster unavailable");
      gl.viewport(0,0,w,h);
      gl.uniform2f(this.origin,this.ox,fullH-this.oy-h);
      const offset = ex.ss_plate_prepare();
      if (!offset) return false;
      const buf = ex.memory.buffer;
      const cmd = new Uint32Array(buf,offset+512,27);
      gl.uniform4fv(this.params,new Float32Array(buf,offset,128));
      for(let i=0;i<cmd[0];i++){
        const o=1+6*i,ptr=cmd[o],nx=cmd[o+1],ny=cmd[o+2],nz=cmd[o+3],ch=cmd[o+4];
        const target=nz>1?gl.TEXTURE_3D:gl.TEXTURE_2D;
        const internal=ch===4?gl.RGBA32F:ch===2?gl.RG32F:gl.R32F;
        const format=ch===4?gl.RGBA:ch===2?gl.RG:gl.RED;
        const linear=cmd[o+5]!==0;
        if(linear && !this.linear) throw Error("optical field requires linear float sampling");
        gl.activeTexture(gl.TEXTURE0+i);
        const key=[nx,ny,nz,ch,linear].join("/");
        const same=this.layout[i]===key;
        const reuse=same && orbitEpoch===this.orbitEpoch;
        if(this.layout[i]!==key){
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
        if(reuse)continue;
        // The producer compared against its immediately preceding orbit.
        // A skipped epoch, a recreated context or any new layout mandates
        // the complete plane. The open texture spans physical orbit data.
        const prefix=cmd[25],valid=cmd[26];
        if(same && i===0 && nz===1 && ch===4 && orbitEpoch===this.orbitEpoch+1 &&
           prefix>0 && prefix<=valid && valid<=nx*ny){
          if(prefix===valid)continue;
          const row=Math.floor(prefix/nx),end=Math.floor((valid-1)/nx);
          const col=row===end?prefix%nx:0;
          const width=row===end?valid-prefix:nx,height=end-row+1;
          const suffix=new Float32Array(buf,ptr+16*(nx*row+col),width*height*4);
          gl.texSubImage2D(target,0,col,row,width,height,format,gl.FLOAT,suffix);
          continue;
        }
        const data=new Float32Array(buf,ptr,nx*ny*nz*ch);
        if(nz>1)gl.texSubImage3D(target,0,0,0,0,nx,ny,nz,format,gl.FLOAT,data);
        else gl.texSubImage2D(target,0,0,0,nx,ny,format,gl.FLOAT,data);
      }
      // A lens-only projection leaves the prior texture untouched.
      // Its epoch remains that of the last actual plane.
      if(cmd[0])this.orbitEpoch=orbitEpoch;
      const clip=this.vw!==w || this.vh!==h;
      if(clip){
        gl.enable(gl.SCISSOR_TEST);
        gl.scissor(this.x,h-this.y-this.vh,this.vw,this.vh);
      }
      gl.drawArrays(gl.TRIANGLES,0,3);
      if(clip)gl.disable(gl.SCISSOR_TEST);
      this.exposed=false;
      if (this.checkedRevision!==this.revision) {
        this.checkedRevision=this.revision;
        this.checkPending=true;
      }
      this.copied=-1;
      this.submitted++;
      return true;
    } catch (e) {
      if (this.lost || this.gl?.isContextLost()) return false;
      console.warn("Using native CPU optics",e);
      this.unavailable=true;
      return false;
    }
  }

  dispose(): void {
    if (this.surface && this.onLostListener) {
      this.surface.removeEventListener?.("webglcontextlost", this.onLostListener);
    }
    if (this.surface && this.onRestoredListener) {
      this.surface.removeEventListener?.("webglcontextrestored", this.onRestoredListener);
    }
    for(const t of this.textures)this.gl?.deleteTexture(t);
    if(this.program)this.gl?.deleteProgram(this.program);
    if(this.linking)this.gl?.deleteProgram(this.linking);
    if(this.transfer)this.gl?.deleteProgram(this.transfer);
    this.gl?.deleteTexture(this.upload);
    this.gl?.getExtension("WEBGL_lose_context")?.loseContext();
    this.gl=null;
    this.unavailable=true;
  }
}
