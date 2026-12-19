/**
 * Picking and obstacle geometry. Pure functions, no DOM and no WebGL.
 *
 * Obstacles are 2D shapes in the tank's x–y plane that extend through the whole depth
 * (docs/protocol.md, Obstacle record): a pillar is a circle, a capsule is a segment with a radius.
 * Picking and the selection outline use the plane of the glass pane nearest to the camera,
 * where refraction does not shift the picture.
 */

import { OBSTACLE_KIND } from '../protocol.js';

/** Values kept per obstacle: cx, cy, r, x1, y1 (the f32 fields of the protocol's record). */
const STRIDE = 5;

/**
 * z of the tank's glass pane nearest to the camera.
 * @param {number} cameraZ camera position in tank coordinates
 * @param {number} tankD tank depth from hello
 */
export function nearGlassZ(cameraZ, tankD) {
  return cameraZ >= tankD / 2 ? tankD : 0;
}

/**
 * Where a ray meets the plane z = planeZ: writes [x, y] to `out` and returns it, or returns null
 * when the ray is parallel to the plane or the plane is behind the origin.
 */
export function rayPlanePoint(origin, direction, planeZ, out) {
  if (Math.abs(direction[2]) < 1e-9) {
    return null;
  }
  const t = (planeZ - origin[2]) / direction[2];
  if (!(t > 0)) {
    return null;
  }
  out[0] = origin[0] + direction[0] * t;
  out[1] = origin[1] + direction[1] * t;
  return out;
}

/** Signed distance from (x, y) to a capsule's outline; a zero-length segment is a circle. */
function segmentSdf(x, y, ax, ay, bx, by, r) {
  const ex = bx - ax;
  const ey = by - ay;
  const px = x - ax;
  const py = y - ay;
  const length2 = ex * ex + ey * ey;
  const h = length2 > 0 ? Math.min(1, Math.max(0, (px * ex + py * ey) / length2)) : 0;
  return Math.hypot(px - ex * h, py - ey * h) - r;
}

/** True when two segments cross in their interiors. Endpoint contacts are handled by the SDF. */
function segmentsCross(ax, ay, bx, by, cx, cy, dx, dy) {
  const abx = bx - ax;
  const aby = by - ay;
  const cdx = dx - cx;
  const cdy = dy - cy;
  const cSide = abx * (cy - ay) - aby * (cx - ax);
  const dSide = abx * (dy - ay) - aby * (dx - ax);
  const aSide = cdx * (ay - cy) - cdy * (ax - cx);
  const bSide = cdx * (by - cy) - cdy * (bx - cx);
  return cSide * dSide < 0 && aSide * bSide < 0;
}

// The shortest distance between two spines is zero at a crossing or occurs at an endpoint.
function segmentsWithin(ax, ay, bx, by, cx, cy, dx, dy, distance) {
  return segmentSdf(ax, ay, cx, cy, dx, dy, distance) < 0 ||
    segmentSdf(bx, by, cx, cy, dx, dy, distance) < 0 ||
    segmentSdf(cx, cy, ax, ay, bx, by, distance) < 0 ||
    segmentSdf(dx, dy, ax, ay, bx, by, distance) < 0 ||
    segmentsCross(ax, ay, bx, by, cx, cy, dx, dy);
}

/** Check both rounded ends and the sides using the coordinates the driver will receive. */
export function obstaclesOverlap(a, b) {
  const segments = new Float32Array(8);
  writeSegment(a.kind, a.cx, a.cy, a.x1, a.y1, segments, 0);
  writeSegment(b.kind, b.cx, b.cy, b.x1, b.y1, segments, 4);
  return segmentsWithin(...segments, Math.fround(a.r) + Math.fround(b.r));
}

/**
 * Writes an obstacle's segment ends (ax, ay, bx, by) into `out` at `at`: the form both the
 * shaders and the distance functions use. A pillar's segment has both ends at its centre.
 */
export function writeSegment(kind, cx, cy, x1, y1, out, at) {
  const capsule = kind === OBSTACLE_KIND.CAPSULE;
  out[at] = cx;
  out[at + 1] = cy;
  out[at + 2] = capsule ? x1 : cx;
  out[at + 3] = capsule ? y1 : cy;
}

/**
 * Signed distance (metres, negative inside) from a point of the tank's plane to an obstacle's
 * cross-section.
 * @param {{kind: number, cx: number, cy: number, r: number, x1: number, y1: number}} obstacle
 */
export function obstacleSdf(obstacle, x, y) {
  if (obstacle.kind === OBSTACLE_KIND.CAPSULE) {
    return segmentSdf(x, y, obstacle.cx, obstacle.cy, obstacle.x1, obstacle.y1, obstacle.r);
  }
  return segmentSdf(x, y, obstacle.cx, obstacle.cy, obstacle.cx, obstacle.cy, obstacle.r);
}

/**
 * The obstacles of the newest frame, copied into fixed storage so that nothing refers to the
 * frame's buffer and a new frame allocates nothing. Indices are those of the newest frame's
 * `obstacles` array.
 */
export class ObstacleSet {
  /** @param {number} capacity hello's `maxObstacles` */
  constructor(capacity) {
    this.capacity = capacity;
    this.count = 0;
    this.kinds = new Uint8Array(capacity);
    /** Per obstacle cx, cy, r, x1, y1 exactly as the frame's f32 values. */
    this.values = new Float32Array(STRIDE * capacity);
  }

  /** Replaces the set with a frame's obstacles. */
  replace(obstacles) {
    if (obstacles.length > this.capacity) {
      throw new RangeError(`${obstacles.length} obstacles exceed hello's maximum ${this.capacity}`);
    }
    this.count = obstacles.length;
    for (let i = 0; i < obstacles.length; i++) {
      this.set(i, obstacles[i]);
    }
  }

  /** Updates the pose at a validated index without changing the order or count. */
  set(index, obstacle) {
    this.kinds[index] = obstacle.kind;
    const at = STRIDE * index;
    this.values[at] = obstacle.cx;
    this.values[at + 1] = obstacle.cy;
    this.values[at + 2] = obstacle.r;
    this.values[at + 3] = obstacle.x1 ?? 0;
    this.values[at + 4] = obstacle.y1 ?? 0;
  }

  clear() {
    this.count = 0;
  }

  /**
   * Writes every obstacle's segment ends into `segments` (4 values each) and its radius into
   * `radii`, in index order.
   */
  writeSegments(segments, radii) {
    const v = this.values;
    for (let i = 0; i < this.count; i++) {
      const at = STRIDE * i;
      writeSegment(this.kinds[i], v[at], v[at + 1], v[at + 3], v[at + 4], segments, 4 * i);
      radii[i] = v[at + 2];
    }
  }

  /** Copy a pose without retaining a reference to a decoded frame. */
  copyFrom(other) {
    this.count = other.count;
    this.kinds.set(other.kinds);
    this.values.set(other.values);
  }

  /** Signed distance from (x, y) to obstacle `index`. */
  sdf(index, x, y) {
    const v = this.values;
    const at = STRIDE * index;
    if (this.kinds[index] === OBSTACLE_KIND.CAPSULE) {
      return segmentSdf(x, y, v[at], v[at + 1], v[at + 3], v[at + 4], v[at + 2]);
    }
    return segmentSdf(x, y, v[at], v[at + 1], v[at], v[at + 1], v[at + 2]);
  }

  /**
   * Index of the obstacle whose cross-section contains (x, y), allowing `slack` metres outside
   * it; the nearest one when several qualify; -1 when none does.
   */
  hit(x, y, slack) {
    let best = -1;
    let bestDistance = slack;
    for (let i = 0; i < this.count; i++) {
      const distance = this.sdf(i, x, y);
      if (distance <= bestDistance) {
        bestDistance = distance;
        best = i;
      }
    }
    return best;
  }

  /** Whether an obstacle blocks the part of the sightline that lies between the tank panes. */
  blocksSightLine(origin, point, tankDepth) {
    if (this.count === 0) {
      return false;
    }
    const dz = point[2] - origin[2];
    let start = 0;
    let end = 1;
    if (dz === 0) {
      if (origin[2] < 0 || origin[2] > tankDepth) {
        return false;
      }
    } else {
      const front = (tankDepth - origin[2]) / dz;
      const back = -origin[2] / dz;
      start = Math.max(start, Math.min(front, back));
      end = Math.min(end, Math.max(front, back));
      if (end < start) {
        return false;
      }
    }

    const dx = point[0] - origin[0];
    const dy = point[1] - origin[1];
    const sx = origin[0] + start * dx;
    const sy = origin[1] + start * dy;
    const ex = origin[0] + end * dx;
    const ey = origin[1] + end * dy;
    const v = this.values;
    for (let i = 0; i < this.count; i++) {
      const at = STRIDE * i;
      const ax = v[at];
      const ay = v[at + 1];
      const r = v[at + 2];
      const capsule = this.kinds[i] === OBSTACLE_KIND.CAPSULE;
      const bx = capsule ? v[at + 3] : ax;
      const by = capsule ? v[at + 4] : ay;
      if (segmentsWithin(sx, sy, ex, ey, ax, ay, bx, by, r)) {
        return true;
      }
    }
    return false;
  }

  /**
   * Match the specified obstacle, or any obstacle when no index is given. The frame values are
   * f32, so the preview's doubles are rounded with Math.fround before comparing.
   * @param {{kind: number, cx: number, cy: number, r: number, x1?: number, y1?: number}} preview
   */
  confirms(preview, index = -1) {
    const v = this.values;
    const cx = Math.fround(preview.cx);
    const cy = Math.fround(preview.cy);
    const r = Math.fround(preview.r);
    const x1 = Math.fround(preview.x1 ?? 0);
    const y1 = Math.fround(preview.y1 ?? 0);
    for (let i = 0; i < this.count; i++) {
      const at = STRIDE * i;
      if ((index < 0 || index === i) && this.kinds[i] === preview.kind && v[at] === cx && v[at + 1] === cy && v[at + 2] === r && v[at + 3] === x1 && v[at + 4] === y1) {
        return true;
      }
    }
    return false;
  }
}
