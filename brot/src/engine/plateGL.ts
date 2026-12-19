// Both the early document and the renderer use the same canvas and linker.
// Only the simulation issues a draw, after checking its embedded shader.
export type OpticalCanvas = HTMLCanvasElement & {
  pendingOptics?: {
    gl: WebGL2RenderingContext;
    program: WebGLProgram | null;
    source: string;
    earlyLost?: boolean;
    detachEarly?: () => void;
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
  attach(gl.FRAGMENT_SHADER,source);
  gl.linkProgram(program);
  gl.flush();
  return program;
}

export function startOptics(canvas: OpticalCanvas, source: string) {
  // Begin translation while the entry script and the vessel are in flight.
  // Register context-loss prevention immediately so a pre-frame-1 loss stays restorable.
  const gl = openPlate(canvas);
  if (!gl) return;
  const entry: NonNullable<OpticalCanvas["pendingOptics"]> = {
    gl,
    program: null,
    source,
    earlyLost: gl.isContextLost?.() === true,
  };
  const onEarlyLost = (e: Event) => {
    e.preventDefault();
    entry.earlyLost = true;
    entry.program = null;
  };
  const onEarlyRestored = () => {
    entry.earlyLost = false;
    entry.program = null;
  };
  canvas.addEventListener?.("webglcontextlost", onEarlyLost);
  canvas.addEventListener?.("webglcontextrestored", onEarlyRestored);
  entry.detachEarly = () => {
    canvas.removeEventListener?.("webglcontextlost", onEarlyLost);
    canvas.removeEventListener?.("webglcontextrestored", onEarlyRestored);
  };
  if (!entry.earlyLost) {
    gl.getExtension("KHR_parallel_shader_compile");
    entry.program = linkPlate(gl, source);
  }
  canvas.pendingOptics = entry;
}
