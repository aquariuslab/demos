// Both the early document and the renderer use the same canvas and linker.
// Only the simulation issues a draw, after checking its embedded shader.
export type OpticalCanvas = HTMLCanvasElement & {
  pendingOptics?: {
    gl: WebGL2RenderingContext;
    resolve: WebGLProgram;
    intact: WebGLProgram;
    source: string;
    resolveSource: string;
  };
};

export function openPlate(canvas: HTMLCanvasElement) {
  return canvas.getContext("webgl2", {
    alpha: false, antialias: false, depth: false, stencil: false, preserveDrawingBuffer: true
  });
}

// Keep the shader's own preprocessor in charge of #ifdef CONTAINED.
// Omit the long spill-only regions from the initial document. The same
// operation on the embedded source validates every included line on boot.
export function contained(source: string) {
  const lines: string[] = [];
  let skip = 0;
  for (const row of source.split("\n")) {
    if (skip) {
      if (/^\s*#\s*if(?:n?def)?\b/.test(row)) ++skip;
      if (/^\s*#\s*endif\b/.test(row)) --skip;
    } else if (/^\s*#ifndef CONTAINED\s*$/.test(row)) {
      skip = 1;
    } else {
      lines.push(row);
    }
  }
  if (skip) throw Error("Unterminated water shader block");
  return lines.join("\n").replace("#version 300 es", "#version 300 es\n#define CONTAINED 1");
}

export function linkPlate(gl: WebGL2RenderingContext, source: string): WebGLProgram {
  const program = gl.createProgram()!;
  const attach = (type: number, text: string) => {
    const shader = gl.createShader(type)!;
    gl.shaderSource(shader, text);
    gl.compileShader(shader);
    gl.attachShader(program, shader);
    gl.deleteShader(shader);
  };
  attach(gl.VERTEX_SHADER,`#version 300 es
uniform vec4 wake[64];
void main(){
 int i=gl_VertexID;
 if(i<3){
   gl_Position=vec4(i==1?3.:-1.,i==2?3.:-1.,0.,1.);
 }else{
   vec4 span=wake[(i-3)/6];
   int k=(i-3)%6;
   gl_Position=vec4(k==1||k>=4?span.z:span.x,k==2||k==3||k==5?span.w:span.y,0.,1.);
 }
}`);
  // Resolve uses a normalized color target. Only physical float fields
  // need the explicit interpolation variant, including the early program.
  if (source.includes("#ifdef FIELD_FETCH") && !gl.getExtension("OES_texture_float_linear")) {
    source = source.replace("#version 300 es", "#version 300 es\n#define FIELD_FETCH 1");
  }
  attach(gl.FRAGMENT_SHADER,source);
  gl.linkProgram(program);
  gl.flush();
  return program;
}

export function startOptics(canvas: OpticalCanvas, source: string, resolveSource: string) {
  // Begin translation while the entry script and the vessel are in flight.
  // If no context can be created the regular CPU path is still available.
  const gl = openPlate(canvas);
  if (!gl) return;
  gl.getExtension("KHR_parallel_shader_compile");
  const resolve = linkPlate(gl, resolveSource);
  const intact = linkPlate(gl, source);
  canvas.pendingOptics = {gl, resolve, intact, source, resolveSource};
}
