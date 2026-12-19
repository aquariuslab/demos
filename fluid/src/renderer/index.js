/**
 * Raw WebGL2 renderer for the glass tank and the driver's particle positions. The camera and
 * the particle shading can change between frames. The positions come from the newest frame.
 *
 * Public API (the binding contract for the UI; nothing else of this directory is public):
 *
 *   createRenderer(canvas: HTMLCanvasElement, hello) -> Renderer
 *     `hello` is the `type: 'hello'` object of protocol.js `decodeMessage`. All dimensions, the
 *     field size and the obstacle and spray limits come from it (architecture P7). Throws
 *     synchronously:
 *       WebGL2UnavailableError  WebGL2 is unavailable or the particle buffer allocation failed
 *       ShaderError             a shader did not compile or link; `log` is the shader's info log
 *     The first draw waits for the scene program. Parallel linking errors arrive as error events.
 *     The newest frame, changed views and unfinished detail work request an animation frame.
 *
 *   Renderer extends EventTarget
 *     Event 'error': CustomEvent whose `detail` describes a drawing error. Drawing has stopped.
 *     For a context loss the detail is a ContextLostError. Recovery creates a renderer on a new
 *     canvas. After the event, or after `destroy()`, the
 *     methods below do nothing and the queries return -1, null or zero rates.
 *
 *     updateFrame(frame)        displays the direct particle sample or decodes the derived
 *                               point records, and copies the obstacles and particle selection.
 *                               No reference to the supplied frame is kept. Throws RangeError
 *                               on a mismatch.
 *     setDetail(enabled, onStatus)
 *                               Enables progressive drawing for a suitable paused frame. Reports
 *                               (state, completedCount, reason): idle, drawing, ready, cancelled.
 *                               A new frame or view invalidates the previous result.
 *     setHello(hello)           a new driver or new dimensions: discards the frame, the drag
 *                               preview and the selection (as `clearFrame()`, `setDragPreview(null)`
 *                               and `setSelected(-1)`); buffers are reallocated only
 *                               when the sizes differ. May throw ShaderError (the renderer keeps
 *                               the previous hello) or WebGL2UnavailableError (the graphics driver
 *                               cannot hold the new sizes: the empty tank is drawn once and the
 *                               renderer is then as after `destroy()`).
 *     setDragPreview(obstacle | null, index = selected)
 *                               {kind, cx, cy, r, x1, y1} in tank metres. Replaces the
 *                               obstacle's visible and pickable pose until that frame slot
 *                               confirms it (compared as f32) or the preview is cleared. A
 *                               pending addition at the end of the list uses an outline.
 *     setSelected(index | -1)   outlines that obstacle's cross-section in the same plane.
 *     hitObstacle(clientX, clientY) -> index | -1
 *     planePoint(clientX, clientY) -> {x, y} | null
 *                               the point of the near pane's plane under a viewport position, in
 *                               tank metres (not clamped to the tank); null when the ray does not
 *                               meet the plane. Obstacle indices always refer to the `obstacles`
 *                               array of the newest `updateFrame` frame.
 *     pickParticle(clientX, clientY) -> {id, epoch, step} | null
 *     nextParticle(direction) -> {id, epoch, step} | null
 *                               Selects a sample from the last drawn image. Negative and positive
 *                               directions step from the confirmed selection in exact ID order.
 *                               Zero returns the confirmed visible sample or the first one.
 *     orbit(dxPx, dyPx)         turns the camera by a drag of that many CSS pixels.
 *     zoom(deltaY)              wheel delta; positive moves away. Both stay within the look's
 *                               limits. The renderer listens to no pointer, mouse, wheel or key
 *                               events: the UI owns them and tells a click from a drag.
 *     setDimmed(dimmed)         draws desaturated (the "driver exited" state).
 *     clearFrame({keepObstacles}?)
 *                               discards the frame: the tank is drawn without particles.
 *                               Without `keepObstacles` the obstacles go too (a fatal error: the
 *                               old frame must not be shown). With `keepObstacles: true` the
 *                               newest frame's obstacles stay drawn and `hitObstacle`, the
 *                               indices, the preview and the selection keep working on them (an
 *                               initialisation: the next `updateFrame` replaces them with the
 *                               frame's own). Allocates nothing.
 *     stats() -> {drawFps, frameFps}
 *                               draws and `updateFrame` calls during the last second.
 *     resize()                  call when the canvas's CSS size or the device pixel ratio changes.
 *     destroy()                 stops drawing and frees the GPU resources.
 *
 * Exports: createRenderer, WebGL2UnavailableError, ShaderError, ContextLostError, DETAIL_POINTS.
 */

import { MAX_PARTICLE_SAMPLES } from '../protocol.js';
import { DetailDraw, PointDrawError, createPointBuffer, deletePointBuffer, uploadPoints } from './detail.js';
import { DETAIL_POINTS, PointReader, copyPointSource } from './points.js';
import { LOOK } from './look.js';
import { SprayVolume, WaterLightMap } from './optics.js';
import { createCameraState, createPose, orbitCamera, pixelRay, refitCamera, updatePose, zoomCamera } from './camera.js';
import { frameFitsHello } from './field.js';
import { ObstacleSet, nearGlassZ, rayPlanePoint, writeSegment } from './geometry.js';
import { PickablePoints, projectVisibleParticle } from './picking.js';
import { RateMeter } from './rate.js';
import { PICKABLE_POINT_VERTEX, QUAD_VERTEX, detailFragment, pointFragment, pointVertex, sceneFragment, studioFragment } from './shaders.js';

export { DETAIL_POINTS };

// Draw at the display's resolution to keep the particle edges crisp.


const MARKER_COLOR = new Float32Array([...LOOK.particleMarker.color, 1]);

/** Four narrow clears leave the particles inside the square visible. */
function drawMarker(gl, x, y, pxScale) {
  const stroke = Math.max(1, Math.round(LOOK.particleMarker.strokePx * pxScale));
  const size = Math.max(2 * stroke + 1, Math.round(LOOK.particleMarker.sizePx * pxScale));
  const left = Math.round(x - size / 2);
  const bottom = Math.round(y - size / 2);
  gl.enable(gl.SCISSOR_TEST);
  try {
    gl.scissor(left, bottom, size, stroke);
    gl.clearBufferfv(gl.COLOR, 0, MARKER_COLOR);
    gl.scissor(left, bottom + size - stroke, size, stroke);
    gl.clearBufferfv(gl.COLOR, 0, MARKER_COLOR);
    gl.scissor(left, bottom + stroke, stroke, size - 2 * stroke);
    gl.clearBufferfv(gl.COLOR, 0, MARKER_COLOR);
    gl.scissor(left + size - stroke, bottom + stroke, stroke, size - 2 * stroke);
    gl.clearBufferfv(gl.COLOR, 0, MARKER_COLOR);
  } finally {
    gl.disable(gl.SCISSOR_TEST);
  }
}

export class WebGL2UnavailableError extends Error {
  constructor(reason, options) {
    super(reason, options);
    this.name = 'WebGL2UnavailableError';
  }
}

export class ShaderError extends Error {
  /**
   * @param {string} stage what failed: 'vertex shader', 'fragment shader' or 'program link'
   * @param {string} log the shader or program info log
   */
  constructor(stage, log) {
    super(`${stage} failed: ${log}`);
    this.name = 'ShaderError';
    this.stage = stage;
    this.log = log;
  }
}

export class ContextLostError extends Error {
  constructor() {
    super('the WebGL context was lost; drawing has stopped');
    this.name = 'ContextLostError';
  }
}

function compileShader(gl, type, source) {
  const shader = gl.createShader(type);
  gl.shaderSource(shader, source);
  gl.compileShader(shader);
  if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) {
    const log = gl.getShaderInfoLog(shader) ?? '';
    gl.deleteShader(shader);
    throw new ShaderError(type === gl.VERTEX_SHADER ? 'vertex shader' : 'fragment shader', log.trim());
  }
  return shader;
}

const GL_ERROR_NAMES = ['INVALID_ENUM', 'INVALID_VALUE', 'INVALID_OPERATION', 'INVALID_FRAMEBUFFER_OPERATION', 'OUT_OF_MEMORY', 'CONTEXT_LOST_WEBGL'];

/**
 * Reads and clears the context's error flags; returns their names joined, or '' when there are
 * none. `getError` waits for the GPU process, so this is for allocation time only, never a frame.
 */
function takeGlErrors(gl) {
  const names = [];
  // A context holds one flag per error kind; the bound only guards against a broken driver.
  for (let i = 0; i <= GL_ERROR_NAMES.length; i++) {
    const code = gl.getError();
    if (code === gl.NO_ERROR) {
      break;
    }
    names.push(GL_ERROR_NAMES.find((name) => gl[name] === code) ?? `error 0x${code.toString(16)}`);
    if (code === gl.CONTEXT_LOST_WEBGL) {
      break;
    }
  }
  return names.join(', ');
}

/** Links a program and looks up its uniforms; returns `{program, uniforms}`. */
function buildProgram(gl, vertexSource, fragmentSource, attributes, uniformNames, parallel = null) {
  const vertex = compileShader(gl, gl.VERTEX_SHADER, vertexSource);
  let fragment;
  try {
    fragment = compileShader(gl, gl.FRAGMENT_SHADER, fragmentSource);
  } catch (error) {
    gl.deleteShader(vertex);
    throw error;
  }
  const program = gl.createProgram();
  gl.attachShader(program, vertex);
  gl.attachShader(program, fragment);
  attributes.forEach((name, index) => gl.bindAttribLocation(program, index, name));
  gl.linkProgram(program);
  gl.deleteShader(vertex);
  gl.deleteShader(fragment);
  if (parallel) {
    // LINK_STATUS and getUniformLocation can both block the page until the GPU
    // process finishes compiling the entire scene. Poll completion first.
    gl.flush();
    return { program, uniforms: null };
  }
  try {
    return { program, uniforms: linkedUniforms(gl, program, uniformNames) };
  } catch (error) {
    gl.deleteProgram(program);
    throw error;
  }
}

function linkedUniforms(gl, program, uniformNames) {
  if (!gl.getProgramParameter(program, gl.LINK_STATUS)) {
    throw new ShaderError('program link', (gl.getProgramInfoLog(program) ?? '').trim());
  }
  const uniforms = {};
  for (const name of uniformNames) {
    uniforms[name] = gl.getUniformLocation(program, name);
  }
  return uniforms;
}

const CAMERA_UNIFORMS = [
  'uRes', 'uCenter', 'uPxScale', 'uTanFov', 'uCam', 'uCamM', 'uTank', 'uObsA', 'uObsR', 'uObsCount', 'uSaturation',
];
const SCENE_UNIFORMS = [...CAMERA_UNIFORMS, 'uOrigin', 'uMaterial', 'uEnvironment', 'uSelected', 'uPreviewA', 'uPreviewR', 'uGlassZ', 'uImpact', 'uSpray', 'uSprayBounds', 'uSprayBands', 'uWaterLight', 'uHasWater'];
const POINT_UNIFORMS = [...CAMERA_UNIFORMS, 'uOrigin', 'uWindow', 'uPointPx', 'uOpacity', 'uWaterLight', 'uHasWater'];
const DETAIL_VIEW_SETTLE_MS = 120;

class Renderer extends EventTarget {
  #canvas;
  #cameraWidth=0;
  #cameraHeight=0;
  #left=0;
  #bottom=0;
  #rect() {
    return globalThis.window?.__aquariusStage?.display?.rect?.(this.#canvas) ?? this.#canvas.getBoundingClientRect();
  }
  #gl;
  /** False after the context was lost or destroy() was called. */
  #alive = true;
  #dirty = false;
  #parallel;

  // From hello.
  #tank = new Float32Array(3);
  #target = new Float64Array(3);
  #maxObstacles = -1;
  #sprayMax = 0;
  #pointRecordMax = 0;
  #helloDims = null;

  // GPU resources.
  #scene = null;
  #quadVao = null;
  #quadBuffer = null;
  #pointProgram = null;
  #liveBuffer = null;
  #livePositions = null;
  #liveCapacity = 0;
  #composeProgram = null;
  #pickableProgram = null;
  #pickableBuffer = null;
  #environment = null;
  #waterTexture = null;
  #sprayTexture = null;
  #sprayVolume = new SprayVolume();
  #waterLight = new WaterLightMap();
  #step = 0;
  #epoch = 0;

  // The newest frame (copied or uploaded, never referenced).
  #hasFrame = false;
  #pointSource = null;
  #liveCount = 0;
  #liveDirty = false;
  #pickable = new PickablePoints();
  #hasParticle = false;
  #particle = new Float32Array(3);
  #particlePixel = { x: 0, y: 0 };
  #obstacles = new ObstacleSet(0);
  #displayed = new ObstacleSet(0);
  #obsA = new Float32Array(4);
  #obsR = new Float32Array(1);

  // UI state.
  #selected = -1;
  #preview = null;
  #previewA = new Float32Array(4);
  #dimmed = false;
  #detailEnabled = false;
  #detailStatus = null;
  #detail = null;
  #detailStartAt = 0;

  // Camera and view.
  #camera;
  #pose = createPose();
  #view = { width: 1, height: 1, centerX: 0.5, centerY: 0.5, tanHalfFov: Math.tan(LOOK.camera.fovY / 2) };
  #particleView = {};
  #pxScale = 1;
  #viewVisible = false;
  #ray = new Float64Array(3);
  #point = new Float64Array(2);

  // Clocks.
  #drawRate = new RateMeter();
  #frameRate = new RateMeter();

  #onContextLost = () => {
    if (!this.#alive) {
      return;
    }
    // No preventDefault: the browser must not restore the context behind the UI's back.
    this.#failDraw(new ContextLostError());
  };

  // Worker commits and camera edits only invalidate the view. The
  // display reads the latest complete state once, before the next grant.
  #requestDraw() {
    if(this.#alive && this.#viewVisible)this.#dirty=true;
  }

  get pending() { return this.#dirty; }

  present(now) {
    if (!this.#alive || !this.#viewVisible || !this.#dirty) return false;
    this.#dirty=false;
    try {
      const scene = this.#scene;
      if (scene.uniforms === null) {
        const gl = this.#gl;
        if (!gl.getProgramParameter(scene.program, this.#parallel.COMPLETION_STATUS_KHR)) {
          this.#requestDraw();
          return;
        }
        scene.uniforms = linkedUniforms(gl, scene.program, SCENE_UNIFORMS);
      }
      this.#draw(now);
      if (this.#detailEnabled && !this.#dimmed && this.#pointSource?.base >= DETAIL_POINTS && !this.#detail?.ready) {
        this.#requestDraw();
      }
      return true;
    } catch (error) {
      this.#failDraw(this.#gl.isContextLost() ? new ContextLostError() : error);
    }
  };

  constructor(canvas, hello) {
    super();
    this.#canvas = canvas;
    let gl;
    try {
      gl = canvas.getContext('webgl2', { preserveDrawingBuffer: true, antialias: false, alpha: false, depth: false, stencil: false, powerPreference: 'high-performance' });
    } catch (cause) {
      throw new WebGL2UnavailableError('creating a WebGL2 context failed', { cause });
    }
    if (!gl) {
      throw new WebGL2UnavailableError('WebGL2 is not available in this browser or with this graphics driver');
    }
    if (gl.isContextLost()) {
      throw new WebGL2UnavailableError('the WebGL2 context of this canvas is already lost');
    }
    this.#gl = gl;
    this.#retained = !!gl.getContextAttributes?.()?.preserveDrawingBuffer;
    this.#parallel = gl.getExtension('KHR_parallel_shader_compile');
    this.#camera = createCameraState(1, LOOK.camera);

    this.#quadVao = gl.createVertexArray();
    gl.bindVertexArray(this.#quadVao);
    this.#quadBuffer = gl.createBuffer();
    gl.bindBuffer(gl.ARRAY_BUFFER, this.#quadBuffer);
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 3, -1, -1, 3]), gl.STATIC_DRAW);
    gl.enableVertexAttribArray(0);
    gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);

    gl.bindVertexArray(null);
    gl.disable(gl.DEPTH_TEST);

    try {
      this.#environment = this.#studioCube();
      this.#waterTexture = this.#lightTexture(gl.RGBA8, WaterLightMap);
      this.#sprayTexture = this.#lightTexture(gl.R8, SprayVolume);
      this.#applyHello(hello);
    } catch (error) {
      this.#release();
      throw error;
    }
    canvas.addEventListener('webglcontextlost', this.#onContextLost);
    this.resize();
  }

  /**
   * Allocates or reuses the bounded particle buffer and obstacle uniforms from hello.
   */
  #applyHello(hello) {
    this.#steady=false;
    const gl = this.#gl;
    const capacity = Math.max(hello.sprayMax, hello.maxPointRecords);
    let replacement = null;
    if (this.#liveBuffer === null || capacity !== this.#liveCapacity) {
      try {
        replacement = createPointBuffer(gl, capacity);
      } catch (cause) {
        throw new WebGL2UnavailableError(`allocating the buffer of ${capacity} particles failed`, { cause });
      }
    }
    if (hello.maxObstacles !== this.#maxObstacles) {
      const limits = { maxObstacles: hello.maxObstacles };
      let points, scene;
      try {
        points = buildProgram(gl, pointVertex(LOOK, limits), pointFragment(LOOK.droplets), ['aP'], POINT_UNIFORMS);
        scene = buildProgram(gl, QUAD_VERTEX, sceneFragment(LOOK, limits), ['aPos'], SCENE_UNIFORMS, this.#parallel);
      } catch (error) {
        if (points) gl.deleteProgram(points.program);
        if (replacement) deletePointBuffer(gl, replacement);
        throw error;
      }
      if (this.#scene !== null) {
        gl.deleteProgram(this.#scene.program);
        gl.deleteProgram(this.#pointProgram.program);
      }
      this.#scene = scene;
      this.#pointProgram = points;
      this.#maxObstacles = hello.maxObstacles;
      const slots = Math.max(1, hello.maxObstacles);
      this.#obstacles = new ObstacleSet(hello.maxObstacles);
      this.#displayed = new ObstacleSet(hello.maxObstacles);
      this.#obsA = new Float32Array(4 * slots);
      this.#obsR = new Float32Array(slots);
    }

    if (replacement) {
      if (this.#liveBuffer !== null) deletePointBuffer(gl, this.#liveBuffer);
      this.#liveBuffer = replacement;
      this.#liveCapacity = capacity;
    }
    if (this.#pointRecordMax !== hello.maxPointRecords) {
      this.#livePositions = null;
      this.#pointRecordMax = hello.maxPointRecords;
    }
    this.#sprayMax = hello.sprayMax;
    this.#helloDims = { gx: hello.gx, gy: hello.gy, gz: hello.gz };
    this.#tank[0] = hello.tankW;
    this.#tank[1] = hello.tankH;
    this.#tank[2] = hello.tankD;
    this.#target[0] = hello.tankW / 2;
    this.#target[1] = LOOK.camera.targetY;
    this.#target[2] = hello.tankD / 2;
    this.clearFrame();
    // A preview or a selection would point at the previous driver's obstacles.
    this.#preview = null;
    this.#selected = -1;
  }

  setHello(hello) {
    if (!this.#alive) {
      return;
    }
    this.#cancelDetail('The driver changed.');
    try {
      this.#applyHello(hello);
    } catch (error) {
      if (error instanceof WebGL2UnavailableError) {
        // Nothing of this driver can be shown, and the previous frame must not stay on the canvas.
        this.clearFrame();
        this.#preview = null;
        this.#selected = -1;
        if (this.#scene.uniforms !== null) {
          this.#draw(performance.now());
        } else {
          // A replacement may still be linking. Discard the previous driver's image.
          this.#gl.clear(this.#gl.COLOR_BUFFER_BIT);
        }
        this.destroy();
      }
      throw error;
    }
  }

  updateFrame(frame) {
    if (!this.#alive) {
      return;
    }
    if (!frame.hwmCavity && !frameFitsHello(frame, this.#helloDims)) {
      const { gx, gy, gz } = this.#helloDims;
      throw new RangeError(`frame field ${frame.gx}x${frame.gy}x${frame.gz} does not fit hello's ${gx}x${gy}x${gz}`);
    }
    if (frame.spray.length > 3 * this.#sprayMax) {
      throw new RangeError(`${frame.spray.length / 3} direct particles exceed hello's maximum ${this.#sprayMax}`);
    }
    if (frame.points?.count > this.#pointRecordMax) {
      throw new RangeError(`${frame.points.count} derived records exceed hello's maximum ${this.#pointRecordMax}`);
    }
    if (frame.samples.length > MAX_PARTICLE_SAMPLES) {
      throw new RangeError(`${frame.samples.length} selectable particles exceed the maximum ${MAX_PARTICLE_SAMPLES}`);
    }
    // Throws RangeError when there are more obstacles than hello allows.
    const sameRun = this.#epoch === frame.epoch && frame.step >= this.#step;
    const sameCount = this.#obstacles.count === frame.obstacles.length;
    this.#obstacles.replace(frame.obstacles);
    const preview = this.#preview;
    if (preview !== null && (!sameRun || !sameCount || this.#obstacles.confirms(preview, preview.index))) {
      this.#preview = null;
    }
    this.#updateDisplayedObstacles();
    this.#step = frame.step;
    this.#epoch = frame.epoch;
    if (!frame.spray.length && !frame.points?.count) this.#waterLight.resetSurface();
    this.#cancelDetail('A newer frame arrived.');
    this.#pointSource = frame.points == null ? null : copyPointSource(frame.points);
    this.#liveCount = frame.spray.length / 3;
    this.#liveDirty = this.#pointSource !== null;
    this.#pickable.update(frame);
    if (this.#liveCount > 0) {
      uploadPoints(this.#gl, this.#liveBuffer, frame.spray, this.#liveCount);
      if (!this.#liveDirty) {
        this.#updateWaterLight(frame.spray, this.#liveCount, frame.memory?.n2Particles);
      }
    }
    const particle = frame.population ?? frame.particle;
    this.#hasParticle = frame.selected === true && particle != null && !particle.waiting;
    if (this.#hasParticle) {
      this.#particle[0] = particle.x;
      this.#particle[1] = particle.y;
      this.#particle[2] = particle.z;
    }

    this.#hasFrame = true;
    const now = performance.now();
    this.#frameRate.mark(now);
    this.#requestDraw();
  }

  clearFrame(options) {
    if (!this.#alive) {
      return;
    }
    this.#cancelDetail('The frame was cleared.');
    this.#waterLight.resetSurface();
    this.#hasFrame = false;
    this.#steady=false;
    this.#pickable.clear();
    this.#pointSource = null;
    this.#liveCount = 0;
    this.#liveDirty = false;
    this.#hasParticle = false;
    if (options?.keepObstacles !== true) {
      this.#obstacles.clear();
      this.#preview = null;
    }
    this.#updateDisplayedObstacles();
    this.#frameRate.reset();
    this.#requestDraw();
  }

  setDetail(enabled, onStatus) {
    if (!this.#alive) {
      return;
    }
    this.#detailStatus = onStatus;
    if (enabled === this.#detailEnabled) {
      return;
    }
    this.#detailEnabled = enabled;
    this.#requestDraw();
    if (this.#detail !== null) {
      this.#cancelDetail('The detailed view is no longer active.');
    } else {
      this.#detailStatus?.('idle', 0);
    }
  }

  #cancelDetail(reason) {
    const detail = this.#detail;
    if (detail === null) {
      return;
    }
    this.#detail = null;
    const { completed, ready } = detail;
    detail.release();
    if (ready) {
      this.#detailStatus?.('idle', 0);
    } else {
      this.#detailStatus?.('cancelled', completed, reason);
    }
  }

  #viewChanged(reason) {
    this.#steady=false;
    this.#requestDraw();
    this.#pickable.invalidate();
    this.#detailStartAt = performance.now() + DETAIL_VIEW_SETTLE_MS;
    this.#cancelDetail(reason);
  }

  setDragPreview(obstacle, index = this.#selected) {
    if (!this.#alive) return;
    let preview = null;
    if (obstacle !== null && Number.isInteger(index) && index >= 0 &&
        index <= this.#obstacles.count && index < this.#obstacles.capacity &&
        !this.#obstacles.confirms(obstacle, index)) {
      const { kind, cx, cy, r, x1 = 0, y1 = 0 } = obstacle;
      preview = { index, kind, cx, cy, r, x1, y1 };
    }
    if (preview === null && this.#preview === null) return;
    this.#preview = preview;
    this.#updateDisplayedObstacles();
    this.#pickable.invalidate();
    this.#cancelDetail('The obstacle preview changed.');
    this.#requestDraw();
  }

  setSelected(index) {
    if (!Number.isInteger(index) || index < -1) {
      throw new RangeError(`selected obstacle index ${index} is not an integer of at least -1`);
    }
    if (index !== this.#selected) {
      this.#cancelDetail('The obstacle selection changed.');
      this.#selected = index;
      this.#requestDraw();
    }
  }

  setDimmed(dimmed) {
    const next = Boolean(dimmed);
    if (next !== this.#dimmed) {
      this.#cancelDetail('The connection display changed.');
      this.#dimmed = next;
      this.#requestDraw();
      if (next) {
        this.#pickable.hide();
      }
    }
  }

  orbit(dxPx, dyPx) {
    const { yaw, pitch } = this.#camera;
    orbitCamera(this.#camera, dxPx, dyPx, LOOK.camera);
    if (yaw !== this.#camera.yaw || pitch !== this.#camera.pitch) {
      this.#viewChanged('The camera moved.');
    }
  }

  zoom(deltaY) {
    const { distance } = this.#camera;
    zoomCamera(this.#camera, deltaY, LOOK.camera);
    if (distance !== this.#camera.distance) {
      this.#viewChanged('The camera zoom changed.');
    }
  }

  /**
   * Writes the near-pane point under a viewport position into #point; returns the ray length to
   * it in metres, or -1 when the ray does not meet the plane.
   */
  #castToPlane(clientX, clientY) {
    const rect = this.#rect();
    if (rect.width <= 0 || rect.height <= 0) {
      return -1;
    }
    this.#measureView(rect.width, rect.height);
    updatePose(this.#camera, this.#target, this.#pose);
    pixelRay(this.#pose, this.#view, clientX - rect.left, clientY - rect.top, this.#ray);
    const planeZ = nearGlassZ(this.#pose.position[2], this.#tank[2]);
    if (rayPlanePoint(this.#pose.position, this.#ray, planeZ, this.#point) === null) {
      return -1;
    }
    return (planeZ - this.#pose.position[2]) / this.#ray[2];
  }

  planePoint(clientX, clientY) {
    if (!this.#alive || this.#castToPlane(clientX, clientY) < 0) {
      return null;
    }
    return { x: this.#point[0], y: this.#point[1] };
  }

  hitObstacle(clientX, clientY) {
    if (!this.#alive) {
      return -1;
    }
    const distance = this.#castToPlane(clientX, clientY);
    if (distance < 0) {
      return -1;
    }
    const metresPerPx = (distance * 2 * this.#view.tanHalfFov) / this.#view.height;
    return this.#displayed.hit(this.#point[0], this.#point[1], LOOK.outline.hitSlackPx * metresPerPx);
  }

  pickParticle(clientX, clientY) {
    if (!this.#alive || this.#dimmed || !this.#viewVisible) {
      return null;
    }
    const rect = this.#rect();
    const x = clientX - rect.left;
    const y = clientY - rect.top;
    if (!(x >= 0 && x < rect.width && y >= 0 && y < rect.height)) {
      return null;
    }
    return this.#pickable.pick(x, y, rect.width, rect.height);
  }

  nextParticle(direction) {
    return this.#alive && !this.#dimmed && this.#viewVisible ? this.#pickable.next(direction) : null;
  }

  stats() {
    if (!this.#alive) {
      return { drawFps: 0, frameFps: 0 };
    }
    const now = performance.now();
    return { drawFps: this.#drawRate.rate(now), frameFps: this.#frameRate.rate(now) };
  }

  #measureView(width, height) {
    if (width !== this.#view.width || height !== this.#view.height) {
      this.#pickable.invalidate();
    }
    this.#view.width = width;
    this.#view.height = height;
    this.#view.centerX = width / 2;
    this.#view.centerY = height / 2 - LOOK.camera.centerRaisePx;
  }

  resize(width, height, area) {
    if (!this.#alive) {
      return;
    }
    const canvas = this.#canvas;
    const rect = this.#rect();
    const wasVisible = this.#viewVisible;
    this.#viewVisible = rect.width > 0 && rect.height > 0;
    if (!this.#viewVisible) {
      this.#dirty=false;
      this.#pickable.hide();
      this.#viewChanged('The view is no longer visible.');
      return;
    }
    const scale = globalThis.devicePixelRatio || 1;
    width ??= Math.max(1, Math.round(rect.width * scale));
    height ??= Math.max(1, Math.round(rect.height * scale));
    const w = area?.width ?? width, h = area?.height ?? height;
    const left = area?.x ?? 0, bottom = height - (area?.y ?? 0) - h;
    if (!wasVisible || canvas.width !== w || canvas.height !== h ||
        left !== this.#left || bottom !== this.#bottom ||
        width !== this.#cameraWidth || height !== this.#cameraHeight ||
        this.#view.width !== rect.width || this.#view.height !== rect.height) {
      this.#viewChanged('The visible rays changed.');
    }
    this.#left=left;
    this.#bottom=bottom;
    this.#cameraWidth=width;
    this.#cameraHeight=height;
    if (canvas.width !== w || canvas.height !== h) {
      this.#steady=false;
      if (canvas.width !== w) canvas.width=w;
      if (canvas.height !== h) canvas.height=h;
      this.#pickable.hide();
    }
    this.#measureView(rect.width, rect.height);
    this.#pxScale = width / rect.width;
    refitCamera(this.#camera, rect.width / rect.height, LOOK.camera);
  }

  #updateDisplayedObstacles() {
    this.#displayed.copyFrom(this.#obstacles);
    const preview = this.#preview;
    if (preview !== null) {
      if (preview.index < this.#displayed.count) {
        this.#displayed.set(preview.index, preview);
      } else {
        writeSegment(preview.kind, preview.cx, preview.cy, preview.x1, preview.y1, this.#previewA, 0);
      }
    }
    this.#displayed.writeSegments(this.#obsA, this.#obsR);
  }

  #retained = false;
  #steady = false;
  // One optical dependency cone contains the entire tank and its direct
  // observations. The other includes the moving light on the floor. Each
  // box has positive eye depth, so extrema project from its corners.
  #wake() {
    const {basis:b,position:c} = this.#pose;
    const [w,h,d] = this.#tank;
    const v = this.#view;
    const f = this.#cameraHeight * 0.5 / v.tanHalfFov;
    const cx = v.centerX * this.#pxScale - this.#left;
    const cy = (v.height - v.centerY) * this.#pxScale - this.#bottom;
    let loX = Infinity, hiX = -Infinity, loY = Infinity, hiY = -Infinity;
    for (let k=0; k<12; k++) {
      const margin=k<8 ? 0 : LOOK.studio.causticReach;
      const x=((k&1) ? w+margin : -margin)-c[0];
      const y=(k<8 ? (k&4 ? h : 0) : -LOOK.plinth.height)-c[1];
      const z=((k&2) ? d+margin : -margin)-c[2];
      const depth=-(x*b[6]+y*b[7]+z*b[8]);
      if (!(depth>0.01)) return false;
      const u=cx+f*(x*b[0]+y*b[1]+z*b[2])/depth;
      const t=cy+f*(x*b[3]+y*b[4]+z*b[5])/depth;
      loX=Math.min(loX,u);hiX=Math.max(hiX,u);
      loY=Math.min(loY,t);hiY=Math.max(hiY,t);
    }
    const pad=Math.ceil(0.5*this.#pxScale*LOOK.droplets.maxPx)+2;
    const l=Math.max(0,Math.floor(loX)-pad),r=Math.min(this.#canvas.width,Math.ceil(hiX)+pad);
    const a=Math.max(0,Math.floor(loY)-pad),b1=Math.min(this.#canvas.height,Math.ceil(hiY)+pad);
    if (!(r>l && b1>a) ||
        (r-l===this.#canvas.width && b1-a===this.#canvas.height)) return false;
    const gl=this.#gl;
    gl.enable(gl.SCISSOR_TEST);
    gl.scissor(l,a,r-l,b1-a);
    return true;
  }

  #draw(now) {
    const gl = this.#gl;
    this.#drawRate.mark(now);
    updatePose(this.#camera, this.#target, this.#pose);
    gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    gl.viewport(0, 0, this.#canvas.width, this.#canvas.height);
    this.#prepareLivePoints();

    let started = false;
    if (this.#detail === null && this.#detailEnabled && !this.#dimmed && this.#viewVisible &&
        this.#pointSource?.base >= DETAIL_POINTS && now >= this.#detailStartAt) {
      this.#startDetail();
      started = true;
    }
    const detail = this.#detail;
    const eligible=this.#retained && this.#hasFrame && !this.#dimmed && !this.#hasParticle && detail===null;
    // This is the original native drawing buffer. A release of the
    // view, any change of its rays, or a marker wakes the full aperture.
    const waking=eligible && this.#steady && this.#wake();
    this.#steady=eligible;
    const previousCount = detail?.completed;
    const previousReady = detail?.ready;
    if (detail === null) {
      this.#drawScene();
    } else {
      detail.advance((vao, count) => this.#drawPoints(vao, count, true));
      this.#composeDetail(detail);
    }

    // Keep the larger live droplets legible over the one-pixel detail, even after the last batch.
    if (this.#hasFrame && this.#liveCount > 0) {
      this.#drawPoints(this.#liveBuffer.vao, this.#liveCount, false);
    }
    if (waking) gl.disable(gl.SCISSOR_TEST);
    if (this.#viewVisible && !this.#dimmed) {
      // Match the existing particle uniforms, including drawing-buffer rounding at fractional DPR.
      const width=this.#cameraWidth, height=this.#cameraHeight;
      const view = this.#particleView;
      const css = this.#view;
      view.width = width;
      view.height = height;
      view.centerX = css.centerX * this.#pxScale;
      view.centerY = height - (css.height - css.centerY) * this.#pxScale;
      view.tanHalfFov = css.tanHalfFov;
      this.#drawPickable();
      this.#drawSelection();
    }

    if (detail !== null) {
      detail.presented();
      if (detail.ready && !previousReady) {
        this.#detailStatus?.('ready', detail.completed);
      } else if (started || detail.completed !== previousCount) {
        this.#detailStatus?.('drawing', detail.completed);
      }
    }
  }

  #prepareLivePoints() {
    if (!this.#liveDirty) {
      return;
    }
    const source = this.#pointSource;
    if (source.count > 0) {
      this.#livePositions ??= new Float32Array(this.#pointRecordMax * 3);
      const reader = new PointReader(source);
      const count = reader.read(this.#livePositions);
      if (count !== source.count) {
        throw new PointDrawError('The particle ranks do not cover the expected live draw.');
      }
      uploadPoints(this.#gl, this.#liveBuffer, this.#livePositions, count);
      this.#updateWaterLight(this.#livePositions, count, source.physical);
    }
    this.#liveCount = source.count;
    this.#liveDirty = false;
  }

  // Six 192-square RGBA8 faces (864 KiB). The actual glass, water and
  // obstacle normals still determine which direction each pixel sees.
  #studioCube() {
    const gl = this.#gl;
    const side = 192;
    const light = buildProgram(gl, QUAD_VERTEX, studioFragment(LOOK), ['aPos'], ['uSide', 'uFace']);
    const cube = gl.createTexture();
    const target = gl.createFramebuffer();
    try {
      if (!cube || !target) throw new WebGL2UnavailableError('Creating the studio reflection map failed');
      gl.bindTexture(gl.TEXTURE_CUBE_MAP, cube);
      gl.texStorage2D(gl.TEXTURE_CUBE_MAP, 1, gl.RGBA8, side, side);
      gl.texParameteri(gl.TEXTURE_CUBE_MAP, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
      gl.texParameteri(gl.TEXTURE_CUBE_MAP, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
      gl.bindFramebuffer(gl.FRAMEBUFFER, target);
      gl.bindVertexArray(this.#quadVao);
      gl.viewport(0, 0, side, side);
      gl.useProgram(light.program);
      gl.uniform1f(light.uniforms.uSide, side);
      for (let face = 0; face < 6; face++) {
        gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_CUBE_MAP_POSITIVE_X + face, cube, 0);
        gl.uniform1i(light.uniforms.uFace, face);
        gl.drawArrays(gl.TRIANGLES, 0, 3);
      }
      const errors = takeGlErrors(gl);
      if (errors) throw new WebGL2UnavailableError('Drawing the studio reflection map failed: ' + errors);
      return cube;
    } catch (error) {
      gl.deleteTexture(cube);
      throw error;
    } finally {
      gl.bindFramebuffer(gl.FRAMEBUFFER, null);
      gl.bindTexture(gl.TEXTURE_CUBE_MAP, null);
      gl.useProgram(null);
      gl.deleteFramebuffer(target);
      gl.deleteProgram(light.program);
    }
  }

  #lightTexture(format, size) {
    const gl = this.#gl;
    const texture = gl.createTexture();
    if (texture === null) throw new WebGL2UnavailableError('creating the water lighting texture failed');
    gl.bindTexture(gl.TEXTURE_2D, texture);
    gl.texStorage2D(gl.TEXTURE_2D, 1, format, size.width, size.height);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
    gl.bindTexture(gl.TEXTURE_2D, null);
    const errors = takeGlErrors(gl);
    if (errors) {
      gl.deleteTexture(texture);
      throw new WebGL2UnavailableError('allocating the water lighting texture failed: ' + errors);
    }
    return texture;
  }

  #updateWaterLight(positions, count, capacity) {
    // A paused edit changes the collider, but the driver republishes the
    // same water. A new mask would turn the old solid's footprint into a hole.
    if (this.#waterLight.matches(this.#step, this.#epoch)) return;
    const pixels = this.#waterLight.update(positions, count, this.#tank, LOOK.studio.keyLight, this.#obstacles);
    this.#waterLight.admit(this.#step,this.#epoch);
    const spray = this.#sprayVolume;
    const impact = this.#waterLight.impact;
    spray.update(positions, count, this.#tank, pixels, impact[2], impact[0], capacity);
    this.#waterLight.resolve(this.#tank, LOOK.studio.keyLight, this.#obstacles, capacity);
    const gl = this.#gl;
    if (this.#waterLight.dirtyCount > 0) {
      gl.bindTexture(gl.TEXTURE_2D, this.#waterTexture);
      gl.pixelStorei(gl.UNPACK_ROW_LENGTH, WaterLightMap.width);
      try {
        const boxes = this.#waterLight.dirtyBoxes;
        for (let i = 0, n = this.#waterLight.dirtyCount * 4; i < n; i += 4) {
          const x = boxes[i], y = boxes[i + 1], w = boxes[i + 2], h = boxes[i + 3];
          gl.texSubImage2D(
            gl.TEXTURE_2D, 0, x, y, w, h, gl.RGBA, gl.UNSIGNED_BYTE,
            pixels, (y * WaterLightMap.width + x) * 4,
          );
        }
      } finally {
        gl.pixelStorei(gl.UNPACK_ROW_LENGTH, 0);
      }
    }
    // Upload strictly dirty slice sub-rectangles of the spray volume.
    if (spray.dirtyCount > 0) {
      gl.bindTexture(gl.TEXTURE_2D, this.#sprayTexture);
      gl.pixelStorei(gl.UNPACK_ROW_LENGTH, SprayVolume.width);
      try {
        const boxes = spray.dirtyBoxes;
        for (let i = 0, n = spray.dirtyCount * 4; i < n; i += 4) {
          const x = boxes[i], y = boxes[i + 1], w = boxes[i + 2], h = boxes[i + 3];
          gl.texSubImage2D(
            gl.TEXTURE_2D, 0, x, y, w, h, gl.RED, gl.UNSIGNED_BYTE,
            spray.pixels, y * SprayVolume.width + x,
          );
        }
      } finally {
        gl.pixelStorei(gl.UNPACK_ROW_LENGTH, 0);
      }
    }
    gl.bindTexture(gl.TEXTURE_2D, null);
  }

  #bindWaterLight(u) {
    const gl = this.#gl;
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, this.#waterTexture);
    gl.uniform1i(u.uWaterLight, 0);
    gl.uniform1i(u.uHasWater, this.#liveCount > 0 ? 1 : 0);
  }

  #startDetail() {
    const gl = this.#gl;
    if (this.#composeProgram === null) {
      this.#composeProgram = buildProgram(
        gl, QUAD_VERTEX, detailFragment(LOOK), ['aPos'], ['uScene', 'uCoverage', 'uShowCoverage'],
      );
    }
    this.#detail = new DetailDraw(
      gl, this.#pointSource, DETAIL_POINTS, this.#canvas.width, this.#canvas.height, () => this.#drawScene(),
    );
  }

  #composeDetail(detail) {
    const gl = this.#gl;
    const { program, uniforms } = this.#composeProgram;
    gl.disable(gl.BLEND);
    gl.useProgram(program);
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, detail.scene);
    gl.uniform1i(uniforms.uScene, 0);
    gl.activeTexture(gl.TEXTURE1);
    gl.bindTexture(gl.TEXTURE_2D, detail.coverage);
    gl.uniform1i(uniforms.uCoverage, 1);
    gl.uniform1i(uniforms.uShowCoverage, detail.allPointsDrawn ? 1 : 0);
    gl.bindVertexArray(this.#quadVao);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    gl.bindTexture(gl.TEXTURE_2D, null);
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, null);
  }

  #drawPoints(vao, count, detailed) {
    const gl = this.#gl;
    const { program, uniforms } = this.#pointProgram;
    const look = LOOK.droplets;
    gl.useProgram(program);
    this.#setParticleUniforms(uniforms);
    this.#bindWaterLight(uniforms);
    gl.uniform2f(uniforms.uOrigin,this.#left,this.#bottom);
    gl.uniform1f(uniforms.uPointPx, detailed ? look.detailSizePx : 0);
    gl.uniform1f(uniforms.uOpacity, detailed ? look.detailOpacity : look.opacity);
    gl.enable(gl.BLEND);
    // Heavy overlap is expected at 100M. Cap the contribution without moving points.
    gl.blendEquation(detailed ? gl.MAX : gl.FUNC_ADD);
    gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
    gl.bindVertexArray(vao);
    gl.uniform2f(uniforms.uWindow, this.#canvas.width, this.#canvas.height);
    gl.drawArrays(gl.POINTS, 0, count);
    gl.bindTexture(gl.TEXTURE_2D, null);
  }

  #setParticleUniforms(u) {
    const gl = this.#gl;
    const view = this.#view;
    const pose = this.#pose;
    gl.uniform2f(u.uRes, this.#cameraWidth, this.#cameraHeight);
    gl.uniform2f(u.uCenter, view.centerX * this.#pxScale, (view.height - view.centerY) * this.#pxScale);
    gl.uniform1f(u.uPxScale, this.#pxScale);
    gl.uniform1f(u.uTanFov, view.tanHalfFov);
    gl.uniform3f(u.uCam, pose.position[0], pose.position[1], pose.position[2]);
    gl.uniformMatrix3fv(u.uCamM, false, pose.basis);
    gl.uniform3fv(u.uTank, this.#tank);
    gl.uniform4fv(u.uObsA, this.#obsA);
    gl.uniform1fv(u.uObsR, this.#obsR);
    gl.uniform1i(u.uObsCount, this.#obstacles.count);
    gl.uniform1f(u.uSaturation, this.#dimmed ? LOOK.dimmedSaturation : 1);
  }

  #drawScene() {
    const gl = this.#gl;
    gl.disable(gl.BLEND);
    const u = this.#scene.uniforms;
    gl.useProgram(this.#scene.program);
    gl.uniform2f(u.uOrigin,this.#left,this.#bottom);
    this.#setParticleUniforms(u);
    this.#bindWaterLight(u);
    gl.activeTexture(gl.TEXTURE1);
    gl.bindTexture(gl.TEXTURE_2D, this.#sprayTexture);
    gl.uniform1i(u.uSpray, 1);
    gl.uniform4fv(u.uSprayBounds, this.#sprayVolume.bounds);
    gl.uniform4fv(u.uSprayBands, this.#sprayVolume.bands);
    gl.activeTexture(gl.TEXTURE2);
    gl.bindTexture(gl.TEXTURE_CUBE_MAP, this.#environment);
    gl.uniform1i(u.uEnvironment, 2);
    gl.uniform1ui(u.uMaterial,globalThis.window?.__aquariusStage?.material?.[6144]??0);
    gl.activeTexture(gl.TEXTURE0);
    if (this.#liveCount > 0) gl.uniform3fv(u.uImpact, this.#waterLight.impact);
    else gl.uniform3f(u.uImpact, 0, 0, 0);
    const adding = this.#preview?.index === this.#displayed.count;
    gl.uniform1i(u.uSelected, adding ? -1 : this.#selected);
    gl.uniform4fv(u.uPreviewA, this.#previewA);
    gl.uniform1f(u.uPreviewR, adding ? this.#preview.r : 0);
    gl.uniform1f(u.uGlassZ, nearGlassZ(this.#pose.position[2], this.#tank[2]));
    gl.bindVertexArray(this.#quadVao);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    gl.bindTexture(gl.TEXTURE_2D, null);
  }

  #drawPickable() {
    const points = this.#pickable;
    const changed = points.prepare(this.#pose, this.#particleView, this.#displayed, this.#tank[2]);
    if (points.count === 0) {
      return;
    }
    const gl = this.#gl;
    if (this.#pickableProgram === null) {
      this.#pickableProgram = buildProgram(
        gl, PICKABLE_POINT_VERTEX, pointFragment(LOOK.pickablePoints), ['aP'], ['uPointPx', 'uOpacity', 'uSaturation', 'uClip'],
      );
      this.#pickableBuffer = createPointBuffer(gl, MAX_PARTICLE_SAMPLES);
    }
    if (changed) {
      uploadPoints(gl, this.#pickableBuffer, points.positions, points.count);
    }
    const { program, uniforms } = this.#pickableProgram;
    gl.useProgram(program);
    gl.uniform1f(uniforms.uPointPx, LOOK.pickablePoints.sizePx * this.#pxScale);
    gl.uniform1f(uniforms.uOpacity, LOOK.pickablePoints.opacity);
    gl.uniform1f(uniforms.uSaturation, 1);
    gl.enable(gl.BLEND);
    gl.blendEquation(gl.FUNC_ADD);
    gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
    gl.bindVertexArray(this.#pickableBuffer.vao);
    const w = this.#canvas.width, h = this.#canvas.height;
    gl.uniform4f(uniforms.uClip, this.#cameraWidth / w, this.#cameraHeight / h,
      (this.#cameraWidth - 2 * this.#left - w) / w, (this.#cameraHeight - 2 * this.#bottom - h) / h);
    gl.drawArrays(gl.POINTS, 0, points.count);
  }

  #drawSelection() {
    if (!this.#hasParticle) {
      return;
    }
    const view = this.#particleView;
    const pixel = projectVisibleParticle(this.#pose, view, this.#particle, this.#displayed, this.#tank[2], this.#particlePixel);
    if (pixel !== null) {
      drawMarker(this.#gl, pixel.x - this.#left, view.height - pixel.y - this.#bottom, this.#pxScale);
    }
  }

  #failDraw(error) {
    this.#stop();
    this.#cancelDetail('Drawing stopped.');
    this.#release();
    this.dispatchEvent(new CustomEvent('error', { detail: error }));
  }

  /** Stops drawing and listening; the GPU objects are left to `#release`. */
  #stop() {
    this.#alive = false;
    this.#dirty=false;
    this.#canvas.removeEventListener('webglcontextlost', this.#onContextLost);
  }

  #release() {
    const gl = this.#gl;
    if (this.#scene !== null) {
      gl.deleteProgram(this.#scene.program);
    }
    if (this.#pointProgram !== null) {
      gl.deleteProgram(this.#pointProgram.program);
    }
    if (this.#composeProgram !== null) {
      gl.deleteProgram(this.#composeProgram.program);
    }
    if (this.#liveBuffer !== null) {
      deletePointBuffer(gl, this.#liveBuffer);
    }
    if (this.#pickableProgram !== null) {
      gl.deleteProgram(this.#pickableProgram.program);
    }
    if (this.#pickableBuffer !== null) {
      deletePointBuffer(gl, this.#pickableBuffer);
    }
    this.#pointSource = null;
    this.#livePositions = null;
    gl.deleteTexture(this.#environment);
    gl.deleteTexture(this.#sprayTexture);
    gl.deleteTexture(this.#waterTexture);
    gl.deleteBuffer(this.#quadBuffer);
    gl.deleteVertexArray(this.#quadVao);
  }

  destroy() {
    if (!this.#alive) {
      return;
    }
    this.#stop();
    this.#cancelDetail('The renderer was closed.');
    this.#release();
  }
}

/**
 * Creates the renderer on a canvas. See the header comment for the contract.
 * @param {HTMLCanvasElement} canvas
 * @param {object} hello the decoded hello message
 */
export function createRenderer(canvas, hello) {
  return new Renderer(canvas, hello);
}
