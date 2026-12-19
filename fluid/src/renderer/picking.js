import { MAX_PARTICLE_SAMPLES } from '../protocol.js';
import { projectPoint } from './camera.js';
import { LOOK } from './look.js';

/** Projects a real particle centre in the drawing buffer, skipping clipped or occluded points. */
export function projectVisibleParticle(pose, view, point, obstacles, tankDepth, out) {
  const pixel = projectPoint(pose, view, point, out);
  if (pixel === null || !(pixel.x >= 0 && pixel.x < view.width && pixel.y >= 0 && pixel.y < view.height) ||
      obstacles.blocksSightLine(pose.position, point, tankDepth)) {
    return null;
  }
  return pixel;
}

/** Bounded data for the newest input frame and the last projected sample set. */
export class PickablePoints {
  #epoch = null;
  #step = null;
  #confirmedId = null;
  #sampleCount = 0;
  #samples = new Float32Array(MAX_PARTICLE_SAMPLES * 3);
  #ids = new Array(MAX_PARTICLE_SAMPLES);
  #dirty = false;

  count = 0;
  positions = new Float32Array(MAX_PARTICLE_SAMPLES * 3);
  #visibleIds = new Array(MAX_PARTICLE_SAMPLES);
  #depths = new Float64Array(MAX_PARTICLE_SAMPLES);
  #shownEpoch = null;
  #shownStep = null;
  #shownConfirmedId = null;
  #pixel = {};
  #point = new Float32Array(3);

  update({ samples, epoch, step, selected, population, particle }) {
    if (this.#epoch !== epoch) {
      this.clear();
    }
    this.#sampleCount = samples.length;
    for (let i = 0; i < samples.length; i++) {
      const { id, x, y, z } = samples[i];
      this.#ids[i] = id;
      this.#samples[3 * i] = x;
      this.#samples[3 * i + 1] = y;
      this.#samples[3 * i + 2] = z;
    }
    this.#epoch = epoch;
    this.#step = step;
    this.#confirmedId = selected ? (population ?? particle)?.id ?? null : null;
    this.invalidate();
  }

  invalidate() {
    this.#dirty = true;
  }

  hide() {
    this.count = 0;
    this.invalidate();
  }

  clear() {
    this.#epoch = null;
    this.#confirmedId = null;
    this.#sampleCount = 0;
    this.hide();
  }

  /** Updates the clip-space positions consumed by both WebGL and picking. */
  prepare(pose, view, obstacles, tankDepth) {
    if (!this.#dirty) {
      return false;
    }
    this.count = 0;
    for (let i = 0; i < this.#sampleCount; i++) {
      const at = 3 * i;
      this.#point[0] = this.#samples[at];
      this.#point[1] = this.#samples[at + 1];
      this.#point[2] = this.#samples[at + 2];
      const pixel = projectVisibleParticle(pose, view, this.#point, obstacles, tankDepth, this.#pixel);
      if (pixel !== null) {
        const index = this.count++;
        this.#visibleIds[index] = this.#ids[i];
        this.#depths[index] = pixel.depth;
        this.positions[3 * index] = pixel.x / view.width * 2 - 1;
        this.positions[3 * index + 1] = 1 - pixel.y / view.height * 2;
      }
    }
    this.#shownEpoch = this.#epoch;
    this.#shownStep = this.#step;
    this.#shownConfirmedId = this.#confirmedId;
    this.#dirty = false;
    return true;
  }

  pick(x, y, width, height) {
    let best = -1;
    let distance = LOOK.pickablePoints.hitRadiusPx ** 2;
    for (let i = 0; i < this.count; i++) {
      const px = (this.positions[3 * i] + 1) * width / 2;
      const py = (1 - this.positions[3 * i + 1]) * height / 2;
      const d = (x - px) ** 2 + (y - py) ** 2;
      if (d > distance) {
        continue;
      }
      if (best < 0 || d < distance || this.#inFront(i, best)) {
        best = i;
        distance = d;
      }
    }
    return best < 0 ? null : this.#address(this.#visibleIds[best]);
  }

  #inFront(index, best) {
    return this.#depths[index] < this.#depths[best] ||
      (this.#depths[index] === this.#depths[best] && this.#visibleIds[index] < this.#visibleIds[best]);
  }

  /** Step through exact IDs in a stable order even if the driver sends the samples out of order. */
  next(direction) {
    let first = null;
    let last = null;
    let next = null;
    const confirmedId = this.#shownConfirmedId;
    for (let i = 0; i < this.count; i++) {
      const id = this.#visibleIds[i];
      if (direction === 0 && id === confirmedId) {
        return this.#address(id);
      }
      if (first === null || id < first) {
        first = id;
      }
      if (last === null || id > last) {
        last = id;
      }
      if (confirmedId !== null) {
        if (direction > 0 && id > confirmedId && (next === null || id < next)) {
          next = id;
        } else if (direction < 0 && id < confirmedId && (next === null || id > next)) {
          next = id;
        }
      }
    }
    return this.#address(next ?? (direction < 0 ? last : first));
  }

  #address(id) {
    return id === null ? null : { id, epoch: this.#shownEpoch, step: this.#shownStep };
  }
}
