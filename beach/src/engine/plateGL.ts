// Both the early document and the renderer use the same canvas and linker.
// Only the simulation issues a draw, after checking its embedded shader.
export type OpticalCanvas = HTMLCanvasElement & {
  pendingOptics?: {
    gl: WebGL2RenderingContext;
    program: WebGLProgram;
    source: string;
  };
};

export function openPlate(canvas: HTMLCanvasElement) {
  return canvas.getContext("webgl2", {
    alpha: false, antialias: false, depth: false, stencil: false, preserveDrawingBuffer: false
  });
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
  attach(gl.VERTEX_SHADER,"#version 300 es\nvoid main(){gl_Position=vec4(gl_VertexID==1?3.:-1.,gl_VertexID==2?3.:-1.,0.,1.);}");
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

export function startOptics(canvas: OpticalCanvas, source: string) {
  // Begin translation while the entry script and the vessel are in flight.
  // If no context can be created the regular CPU path is still available.
  const gl = openPlate(canvas);
  if (!gl) return;
  gl.getExtension("KHR_parallel_shader_compile");
  canvas.pendingOptics = {gl, program: linkPlate(gl, source), source};
}
