import { DETAIL_BATCH, PointReader } from './points.js';

// Two RGBA8 targets at the canvas resolution. Bound the total independently of hardware limits.
const TARGET_BYTES_MAX = 128 * 1024 * 1024;

export class PointDrawError extends Error {
  constructor(message) {
    super(message);
    this.name = 'PointDrawError';
  }
}

function check(gl, operation) {
  const error = gl.getError();
  if (error !== gl.NO_ERROR) {
    throw new PointDrawError(`${operation} failed (WebGL error 0x${error.toString(16)}).`);
  }
}

export function createPointBuffer(gl, capacity) {
  const vao = gl.createVertexArray();
  const buffer = gl.createBuffer();
  try {
    if (!vao || !buffer) {
      throw new PointDrawError('Could not create a particle position buffer.');
    }
    gl.bindVertexArray(vao);
    gl.bindBuffer(gl.ARRAY_BUFFER, buffer);
    gl.bufferData(gl.ARRAY_BUFFER, capacity * 3 * Float32Array.BYTES_PER_ELEMENT, gl.DYNAMIC_DRAW);
    gl.enableVertexAttribArray(0);
    gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 0, 0);
    check(gl, 'Allocating a particle position buffer');
    return { vao, buffer };
  } catch (error) {
    gl.deleteBuffer(buffer);
    gl.deleteVertexArray(vao);
    throw error;
  } finally {
    gl.bindVertexArray(null);
    gl.bindBuffer(gl.ARRAY_BUFFER, null);
  }
}

export function deletePointBuffer(gl, storage) {
  gl.deleteBuffer(storage.buffer);
  gl.deleteVertexArray(storage.vao);
}

export function uploadPoints(gl, storage, positions, count) {
  gl.bindBuffer(gl.ARRAY_BUFFER, storage.buffer);
  gl.bufferSubData(gl.ARRAY_BUFFER, 0, positions, 0, count * 3);
}

/**
 * Accumulates one paused view. Each command batch is fenced before reusing its position buffer.
 * Neither a binding nor the default drawing buffer is assumed to survive between animation frames.
 */
export class DetailDraw {
  #gl;
  #targets = [];
  #storage = null;
  #positions = null;
  #reader;
  #target;
  #fence = null;
  #pending = 0;
  #prepared = 0;
  #completed = 0;
  #presenting = false;
  #ready = false;

  constructor(gl, points, target, width, height, renderScene) {
    this.#gl = gl;
    if (!Number.isSafeInteger(target) || target <= 0 || target > points.base) {
      throw new PointDrawError('The detailed draw exceeds the available particle ranks.');
    }
    const maxSize = gl.getParameter(gl.MAX_TEXTURE_SIZE);
    if (width > maxSize || height > maxSize || width * height * 8 > TARGET_BYTES_MAX) {
      throw new PointDrawError(`The ${width} × ${height} detailed view exceeds the render-target limit.`);
    }
    this.#target = target;
    this.#reader = new PointReader(points, target);

    try {
      const capacity = Math.min(DETAIL_BATCH, target);
      this.#positions = new Float32Array(capacity * 3);
      this.#storage = createPointBuffer(gl, capacity);
      const scene = this.#createTarget(width, height);
      const coverage = this.#createTarget(width, height);
      gl.bindFramebuffer(gl.FRAMEBUFFER, scene.framebuffer);
      renderScene();
      gl.bindFramebuffer(gl.FRAMEBUFFER, coverage.framebuffer);
      gl.clearBufferfv(gl.COLOR, 0, new Float32Array(4));
      check(gl, 'Preparing the detailed view');
    } catch (error) {
      this.release();
      throw error;
    } finally {
      gl.bindFramebuffer(gl.FRAMEBUFFER, null);
      gl.bindTexture(gl.TEXTURE_2D, null);
    }
  }

  #createTarget(width, height) {
    const gl = this.#gl;
    const texture = gl.createTexture();
    const framebuffer = gl.createFramebuffer();
    const target = { texture, framebuffer };
    this.#targets.push(target);
    if (!texture || !framebuffer) {
      throw new PointDrawError('Could not create a detailed render target.');
    }
    gl.bindTexture(gl.TEXTURE_2D, texture);
    gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGBA8, width, height);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
    gl.bindFramebuffer(gl.FRAMEBUFFER, framebuffer);
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, texture, 0);
    if (gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE) {
      throw new PointDrawError('A detailed render target is incomplete.');
    }
    return target;
  }

  get scene() { return this.#targets[0].texture; }
  get coverage() { return this.#targets[1].texture; }
  get completed() { return this.#completed; }
  get allPointsDrawn() { return this.#completed === this.#target; }
  get ready() { return this.#ready; }

  // bufferSubData has copied the data by the time it returns. While the GPU
  // draws that batch, the CPU can reuse the same array to decode the next one.
  #prepare() {
    const remaining = this.#target - this.#completed - this.#pending;
    if (this.#prepared !== 0 || remaining === 0) {
      return;
    }
    const count = this.#reader.read(this.#positions);
    if (count === 0 || count > remaining) {
      throw new PointDrawError('The detailed particle ranks do not cover the expected count.');
    }
    this.#prepared = count;
  }

  advance(drawPoints) {
    const gl = this.#gl;
    if (this.#fence !== null) {
      const status = gl.clientWaitSync(this.#fence, 0, 0);
      if (status === gl.TIMEOUT_EXPIRED) {
        this.#prepare();
        return;
      }
      if (status !== gl.ALREADY_SIGNALED && status !== gl.CONDITION_SATISFIED) {
        throw new PointDrawError('Waiting for the detailed view on the GPU failed.');
      }
      gl.deleteSync(this.#fence);
      this.#fence = null;
      this.#completed += this.#pending;
      this.#pending = 0;
      if (this.#presenting) {
        this.#ready = true;
      }
    }

    if (this.allPointsDrawn) {
      return;
    }
    this.#prepare();
    const count = this.#prepared;
    this.#prepared = 0;
    gl.bindFramebuffer(gl.FRAMEBUFFER, this.#targets[1].framebuffer);
    try {
      uploadPoints(gl, this.#storage, this.#positions, count);
      drawPoints(this.#storage.vao, count);
      this.#pending = count;
      this.#insertFence();
    } finally {
      gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    }
  }

  presented() {
    if (!this.allPointsDrawn || this.#presenting) {
      return;
    }
    // Includes errors from drawing accumulated points and compositing the final canvas.
    check(this.#gl, 'Drawing the detailed view');
    deletePointBuffer(this.#gl, this.#storage);
    this.#storage = null;
    this.#positions = null;
    this.#reader = null;
    this.#presenting = true;
    this.#insertFence();
  }

  #insertFence() {
    const gl = this.#gl;
    this.#fence = gl.fenceSync(gl.SYNC_GPU_COMMANDS_COMPLETE, 0);
    if (this.#fence === null) {
      throw new PointDrawError('Could not track completion of the detailed view on the GPU.');
    }
    gl.flush();
  }

  release() {
    const gl = this.#gl;
    if (this.#fence !== null) {
      gl.deleteSync(this.#fence);
      this.#fence = null;
    }
    if (this.#storage !== null) {
      deletePointBuffer(gl, this.#storage);
      this.#storage = null;
    }
    for (const { texture, framebuffer } of this.#targets) {
      gl.deleteFramebuffer(framebuffer);
      gl.deleteTexture(texture);
    }
    this.#targets.length = 0;
    this.#positions = null;
    this.#reader = null;
  }
}
