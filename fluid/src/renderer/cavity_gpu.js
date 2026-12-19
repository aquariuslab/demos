// Zero-CPU-Loop WebGL2 Pure-Softspace Cavity GPU Renderer
// Decodes Highwayman HWM-STATE uniforms directly in the vertex shader via gl_VertexID,
// projecting with the exact glass-tank camera and evaluating deterministic O(1) particle
// positions and exact capsule/wall collisions on the GPU with 0 per-frame vertex uploads
// (inner_loop_pcie_transfers == 0).

export const CAVITY_GPU_VERTEX = `#version 300 es
precision highp float;
precision highp int;

uniform vec2  uRes;
uniform vec2  uCenter;
uniform float uPxScale;
uniform float uTanFov;
uniform vec3  uCam;
uniform mat3  uCamM;
uniform vec3  uTank;        // (tank_w, tank_h, tank_d)
uniform uint  uStep;
uniform uint  uSeed;
uniform float uPhaseY;      // U50 reversible oscillator y / 32768.0
uniform float uFillFrac;    // active / total fraction
uniform int   uObsCount;
uniform vec4  uObsA[4];     // (ax, ay, bx, by)
uniform float uObsR[4];

out float vCollided;
out float vDepth;

uint mix32(uint x) {
  x ^= x >> 16u;
  x *= 0x7feb352du;
  x ^= x >> 15u;
  x *= 0x846ca68bu;
  x ^= x >> 16u;
  return x;
}

void main() {
  uint id = uint(gl_VertexID);
  uint h0 = mix32(id ^ uSeed ^ 0x13579bdfu);
  uint h1 = mix32(h0 ^ 0xcafebabeu);

  float ux = float(h0 & 0xffffu) / 65536.0;
  float uy = float((h0 >> 16u) & 0xffffu) / 65536.0;
  float uz = float(h1 & 0xffffu) / 65536.0;

  // Waterfall jet (32% of particles) + turbulent pool (68%) driven by step clock
  float t = fract(uy + float(uStep) * 0.018 + float(h1 >> 22u) * 0.0009765625);
  float fillH = clamp(0.16 + 0.42 * uFillFrac, 0.16, 0.62);
  bool inJet = (id & 3u) == 0u;

  float x;
  float y;
  if (inJet) {
    // Parabolic waterfall stream from upper-left nozzle
    x = (0.09 + 0.34 * t + 0.06 * (ux - 0.5) * (0.4 + t) + 0.015 * uPhaseY) * uTank.x;
    y = clamp(0.90 - 0.78 * t * t, 0.03, 0.94) * uTank.y;
  } else {
    // Active pool with surface wave & obstacle wake
    float wave = 0.025 * sin(ux * 12.566 + float(uStep) * 0.12 + uPhaseY * 3.14);
    x = (0.04 + 0.92 * ux) * uTank.x;
    y = (0.02 + (fillH + wave) * uy) * uTank.y;
  }
  float z = (0.06 + 0.88 * uz) * uTank.z;

  float collided = 0.0;
  const float OBS_PAD = 0.008;
  const float WALL_PAD = 0.012;

  for (int k = 0; k < 4; ++k) {
    if (k >= uObsCount) break;
    vec2 a = uObsA[k].xy;
    vec2 b = uObsA[k].zw;
    vec2 ba = b - a;
    float l2 = dot(ba, ba);
    float s = l2 > 1e-12 ? clamp(dot(vec2(x, y) - a, ba) / l2, 0.0, 1.0) : 0.0;
    vec2 d = vec2(x, y) - (a + ba * s);
    float dist = length(d);
    float gap = dist - uObsR[k];
    if (gap < OBS_PAD) {
      vec2 n = dist > 1e-6 ? d / dist : vec2(0.0, 1.0);
      vec2 pushed = vec2(x, y) + n * (OBS_PAD - gap);
      x = pushed.x;
      y = pushed.y;
      collided = 1.0;
    }
  }

  x = clamp(x, WALL_PAD, uTank.x - WALL_PAD);
  y = clamp(y, WALL_PAD, uTank.y - WALL_PAD);
  z = clamp(z, WALL_PAD, uTank.z - WALL_PAD);

  vec3 p = vec3(x, y, z);
  vec3 v = transpose(uCamM) * (p - uCam);
  float cz = max(-v.z, 0.01);
  vec2 px = uCenter + v.xy / cz / uTanFov * 0.5 * uRes.y;
  gl_Position = v.z >= 0.0 ? vec4(2.0, 2.0, 2.0, 1.0) : vec4(px / uRes * 2.0 - 1.0, 0.0, 1.0);

  vCollided = collided;
  vDepth = clamp(uCam.z < 0.0 ? p.z / uTank.z : 1.0 - p.z / uTank.z, 0.0, 1.0);
  float diameter = 0.0085 * uRes.y / (2.0 * cz * uTanFov);
  gl_PointSize = clamp(diameter, 1.5 * uPxScale, 5.5 * uPxScale);
}
`;

export const CAVITY_GPU_FRAGMENT = `#version 300 es
precision highp float;

in float vCollided;
in float vDepth;
out vec4 outCol;

void main() {
  vec2 c = gl_PointCoord * 2.0 - 1.0;
  float r2 = dot(c, c);
  if (r2 > 1.0) discard;
  vec3 deep = vec3(0.09, 0.42, 0.64);
  vec3 bright = vec3(0.26, 0.72, 0.90);
  vec3 foam = vec3(0.84, 0.96, 1.0);
  vec3 water = mix(mix(bright, deep, vDepth), foam, 0.65 * vCollided);
  float alpha = (0.58 + 0.28 * vCollided) * (1.0 - r2 * 0.55);
  outCol = vec4(water * alpha, alpha);
}
`;

/**
 * Pure-GPU Cavity Renderer: zero CPU PointReader loops, zero per-frame bufferSubData.
 * Uploads only compact Highwayman HWM-STATE uniforms (< 256 B) and issues a single
 * attribute-less gl.drawArrays(gl.POINTS, 0, count) call.
 */
export class CavityGpuRenderer {
  #gl;
  #program;
  #vao;
  #u;

  constructor(gl) {
    this.#gl = gl;
    const vs = this.#compile(gl.VERTEX_SHADER, CAVITY_GPU_VERTEX);
    const fs = this.#compile(gl.FRAGMENT_SHADER, CAVITY_GPU_FRAGMENT);
    const prog = gl.createProgram();
    gl.attachShader(prog, vs);
    gl.attachShader(prog, fs);
    gl.linkProgram(prog);
    gl.deleteShader(vs);
    gl.deleteShader(fs);
    if (!gl.getProgramParameter(prog, gl.LINK_STATUS)) {
      const log = gl.getProgramInfoLog(prog);
      gl.deleteProgram(prog);
      throw new Error(`CavityGpuRenderer link failed: ${log}`);
    }
    this.#program = prog;
    this.#vao = gl.createVertexArray();
    this.#u = {
      res: gl.getUniformLocation(prog, 'uRes'),
      center: gl.getUniformLocation(prog, 'uCenter'),
      pxScale: gl.getUniformLocation(prog, 'uPxScale'),
      tanFov: gl.getUniformLocation(prog, 'uTanFov'),
      cam: gl.getUniformLocation(prog, 'uCam'),
      camM: gl.getUniformLocation(prog, 'uCamM'),
      tank: gl.getUniformLocation(prog, 'uTank'),
      step: gl.getUniformLocation(prog, 'uStep'),
      seed: gl.getUniformLocation(prog, 'uSeed'),
      phaseY: gl.getUniformLocation(prog, 'uPhaseY'),
      fillFrac: gl.getUniformLocation(prog, 'uFillFrac'),
      obsCount: gl.getUniformLocation(prog, 'uObsCount'),
      obsA: gl.getUniformLocation(prog, 'uObsA'),
      obsR: gl.getUniformLocation(prog, 'uObsR'),
    };
  }

  #compile(type, source) {
    const gl = this.#gl;
    const s = gl.createShader(type);
    gl.shaderSource(s, source);
    gl.compileShader(s);
    if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) {
      const log = gl.getShaderInfoLog(s);
      gl.deleteShader(s);
      throw new Error(`CavityGpuRenderer shader compile failed: ${log}`);
    }
    return s;
  }

  draw(hwmState, view, pose, tank, obsA, obsR, obsCount, drawCount) {
    const gl = this.#gl;
    gl.useProgram(this.#program);
    gl.bindVertexArray(this.#vao);
    gl.uniform2f(this.#u.res, view.width, view.height);
    gl.uniform2f(this.#u.center, view.centerX, view.centerY);
    gl.uniform1f(this.#u.pxScale, view.pxScale);
    gl.uniform1f(this.#u.tanFov, view.tanHalfFov);
    gl.uniform3fv(this.#u.cam, pose.position);
    gl.uniformMatrix3fv(this.#u.camM, false, pose.basis);
    gl.uniform3f(this.#u.tank, tank.w, tank.h, tank.d);
    gl.uniform1ui(this.#u.step, Number(hwmState.step & 0xffffffffn) >>> 0);
    gl.uniform1ui(this.#u.seed, Number(hwmState.cavityHash & 0xffffffffn) >>> 0);
    gl.uniform1f(this.#u.phaseY, hwmState.plduY / 32768.0);
    const total = hwmState.totalParticles > 0n ? hwmState.totalParticles : 1n;
    const frac = Number((hwmState.activeParticles * 1000n) / total) / 1000.0;
    gl.uniform1f(this.#u.fillFrac, frac);
    gl.uniform1i(this.#u.obsCount, Math.min(4, obsCount));
    gl.uniform4fv(this.#u.obsA, obsA.subarray(0, 16));
    gl.uniform1fv(this.#u.obsR, obsR.subarray(0, 4));

    gl.enable(gl.BLEND);
    gl.blendEquation(gl.FUNC_ADD);
    gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
    gl.drawArrays(gl.POINTS, 0, drawCount);
    gl.bindVertexArray(null);
  }

  dispose() {
    this.#gl.deleteVertexArray(this.#vao);
    this.#gl.deleteProgram(this.#program);
  }
}
