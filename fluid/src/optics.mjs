/*
 * Every commit enters the renderer as its own epoch. That turns off the renderer's (step, epoch)
 * light cache and its step-to-step waterline filter, so the light is a function of the committed
 * positions, box and poses alone: a state reached forward and the same state reached by undo
 * upload the same textures.
 *
 * pick, project, unproject and grip use the renderer's camera functions and the drawing-buffer
 * view of its droplet pass, so they answer in the frame that is drawn.
 *
 * Pick rule: among the committed particles in front of the camera, inside the canvas and with a
 * sightline clear of the committed obstacles, the one nearest the camera whose centre is within
 * the largest droplet radius of the tap; otherwise the nearest centre within the look's hit
 * radius; then the nearer; then the lower id.
 */

import { OBSTACLE_KIND } from './protocol.js';
import {
  createCameraState, createPose, orbitCamera, pixelRay, projectPoint, refitCamera, updatePose, zoomCamera,
} from './renderer/camera.js';
import { ObstacleSet, nearGlassZ, rayPlanePoint } from './renderer/geometry.js';
import { createRenderer } from './renderer/index.js';
import { LOOK } from './renderer/look.js';

const CAPACITY = 65_536;
const MAX_OBSTACLES = 4;
const POSE_FLOATS = 6;
const EMPTY_FIELD = new Uint8Array(0);
const NO_SAMPLES = Object.freeze([]);

export function createOptics(canvas) {
  // These views belong to one grant.
  const tank = new Float32Array([1.6, 0.9, 0.14]);
  let xyz, ids, serial;
  const slots = Array.from({ length: MAX_OBSTACLES }, () => ({ kind: 0, cx: 0, cy: 0, r: 0, x1: 0, y1: 0 }));
  const obstacles = new ObstacleSet(MAX_OBSTACLES);
  let shown = [];
  let spray;
  let count = 0;
  let step = 0;
  let marked = null;

  // The renderer's camera and views, kept with its own pure functions and the same inputs.
  const eyeState = createCameraState(1, LOOK.camera);
  const pose = createPose();
  const target = new Float64Array(3);
  const tanHalfFov = Math.tan(LOOK.camera.fovY / 2);
  // CSS pixels, as measured by the renderer's resize().
  const view = { width: 1, height: 1, centerX: 0.5, centerY: 0.5, tanHalfFov };
  // Drawing-buffer pixels, as the renderer's #draw builds them for the droplets and the marker.
  const screen = { width: 1, height: 1, centerX: 0.5, centerY: 0.5, tanHalfFov };
  const ray = new Float64Array(3);
  const plane = new Float64Array(2);
  const point = new Float64Array(3);
  const pixel = {};
  let pxScale = 1;
  let visible = false;

  let epoch = 0;
  // True while the renderer's frame is not this commit.
  let stale = true;
  let error = null;
  let closed = false;

  const frame = {
    gx: 0, gy: 0, gz: 0, field: EMPTY_FIELD,
    spray, points: null, samples: NO_SAMPLES,
    epoch, step, obstacles: shown,
    selected: false, particle: null, population: null,
  };

  function hello() {
    return {
      sprayMax: CAPACITY, maxPointRecords: 0, maxObstacles: MAX_OBSTACLES, videoFps: 30,
      gx: 0, gy: 0, gz: 0, tankW: tank[0], tankH: tank[1], tankD: tank[2],
    };
  }

  function aim() {
    target[0] = tank[0] / 2;
    target[1] = LOOK.camera.targetY;
    target[2] = tank[2] / 2;
  }

  // The same rectangle and the same arithmetic as the renderer's resize().
  function measure(width=canvas.width, height=canvas.height) {
    const rect = globalThis.window?.__aquariusStage?.display?.rect?.(canvas) ?? canvas.getBoundingClientRect();
    visible = rect.width > 0 && rect.height > 0;
    if (!visible) {
      return;
    }
    view.width = rect.width;
    view.height = rect.height;
    view.centerX = rect.width / 2;
    view.centerY = rect.height / 2 - LOOK.camera.centerRaisePx;
    screen.width = width;
    screen.height = height;
    pxScale = width / rect.width;
    refitCamera(eyeState, rect.width / rect.height, LOOK.camera);
  }

  // The pose and buffer view of the next drawn frame.
  function sight() {
    const height = screen.height;
    screen.centerX = view.centerX * pxScale;
    screen.centerY = height - (view.height - view.centerY) * pxScale;
    updatePose(eyeState, target, pose);
  }

  function onError(event) {
    error = event.detail ?? new Error('the renderer stopped drawing');
  }

  aim();
  const renderer = createRenderer(canvas, hello());
  renderer.addEventListener('error', onError);
  measure();

  function readBox(box) {
    if (box == null) {
      return false;
    }
    const w = Math.fround(box[0]);
    const h = Math.fround(box[1]);
    const d = Math.fround(box[2]);
    if (w === tank[0] && h === tank[1] && d === tank[2]) {
      return false;
    }
    if (!(w > 0 && h > 0 && d > 0)) {
      throw new RangeError(`box ${box[0]} x ${box[1]} x ${box[2]} m is not a tank`);
    }
    tank[0] = w;
    tank[1] = h;
    tank[2] = d;
    aim();
    // The renderer discards its frame with the old dimensions.
    stale = true;
    renderer.setHello(hello());
    return true;
  }

  // The writer grants its whole parked interval to the reader. Input
  // picks are evaluated during that grant. No replica of XYZ or IDs.
  function readParticles(state) {
    const changed = state.seq !== serial;
    serial=state.seq;
    xyz=spray=state.xyz;
    ids=state.ids;
    count=state.count;
    frame.active=count;
    frame.memory={n2Particles:CAPACITY};
    return changed;
  }

  function readPoses(source) {
    const records = source == null ? 0 : Math.floor(source.length / POSE_FLOATS);
    let present = 0;
    for (let i = 0; i < records; i++) {
      const kind = source[i * POSE_FLOATS];
      if (!(kind >= 0)) {
        continue;
      }
      if (kind !== OBSTACLE_KIND.PILLAR && kind !== OBSTACLE_KIND.CAPSULE) {
        throw new RangeError(`obstacle kind ${kind} is neither a pillar nor a capsule`);
      }
      present++;
    }
    if (present > MAX_OBSTACLES) {
      throw new RangeError(`${present} obstacles exceed the maximum ${MAX_OBSTACLES}`);
    }

    let used = 0;
    let changed = present !== shown.length;
    for (let i = 0; i < records; i++) {
      const at = i * POSE_FLOATS;
      const kind = source[at];
      if (!(kind >= 0)) {
        continue;
      }
      const capsule = kind === OBSTACLE_KIND.CAPSULE;
      const cx = source[at + 1];
      const cy = source[at + 2];
      const r = source[at + 3];
      const x1 = capsule ? source[at + 4] : 0;
      const y1 = capsule ? source[at + 5] : 0;
      const slot = slots[used++];
      if (slot.kind !== kind || slot.cx !== cx || slot.cy !== cy || slot.r !== r || slot.x1 !== x1 || slot.y1 !== y1) {
        slot.kind = kind;
        slot.cx = cx;
        slot.cy = cy;
        slot.r = r;
        slot.x1 = x1;
        slot.y1 = y1;
        changed = true;
      }
    }
    if (changed) {
      shown = slots.slice(0, used);
      obstacles.replace(shown);
    }
    return changed;
  }

  function slotOf(id) {
    for (let i = 0; i < count; i++) {
      if (ids[i] === id) {
        return i;
      }
    }
    return -1;
  }

  function submit() {
    const index = marked === null ? -1 : slotOf(marked);
    frame.epoch = ++epoch;
    frame.step = Number.isFinite(step) ? step : 0;
    frame.spray = spray;
    frame.obstacles = shown;
    frame.selected = index >= 0;
    frame.particle = index < 0 ? null : { id: marked, x: xyz[3 * index], y: xyz[3 * index + 1], z: xyz[3 * index + 2] };
    renderer.updateFrame(frame);
    stale = false;
  }

  function draw(state) {
    if (closed || error !== null) {
      return;
    }
    const n = state.count;
    if (!Number.isInteger(n) || n < 0 || n > CAPACITY) {
      throw new RangeError(`count ${n} is outside 0..${CAPACITY}`);
    }
    if (state.xyz.length < 3 * n) {
      throw new RangeError(`xyz holds ${state.xyz.length} values for ${n} particles`);
    }
    if (state.ids != null && state.ids.length < n) {
      throw new RangeError(`ids holds ${state.ids.length} values for ${n} particles`);
    }
    let changed = readBox(state.box);
    changed = readParticles(state) || changed;
    changed = readPoses(state.obstacle) || changed;
    step = state.step;
    // An equal commit is already in the renderer.
    if (changed || stale) {
      submit();
    }
  }

  function pick(u, v) {
    if (closed || error !== null || !visible || count === 0) {
      return null;
    }
    if (!(u >= 0 && u < 1 && v >= 0 && v < 1)) {
      return null;
    }
    sight();
    const m = pose.basis;
    const eye = pose.position;
    const ex = eye[0];
    const ey = eye[1];
    const ez = eye[2];
    const { width, height, centerX, centerY } = screen;
    // projectPoint's arithmetic, in the same order.
    const focal = (0.5 * height) / tanHalfFov;
    const tapX = u * width;
    const tapY = v * height;
    const sprite = (0.5 * LOOK.droplets.maxPx * pxScale) ** 2;
    const reach = (LOOK.pickablePoints.hitRadiusPx * pxScale) ** 2;

    let front = -1;
    let frontDepth = Infinity;
    let near = -1;
    let nearGap = Infinity;
    let nearDepth = Infinity;
    for (let i = 0, at = 0; i < count; i++, at += 3) {
      const px = xyz[at] - ex;
      const py = xyz[at + 1] - ey;
      const pz = xyz[at + 2] - ez;
      const depth = -(m[6] * px + m[7] * py + m[8] * pz);
      if (!(depth > 0)) {
        continue;
      }
      const k = focal / depth;
      const x = centerX + (m[0] * px + m[1] * py + m[2] * pz) * k;
      const y = centerY - (m[3] * px + m[4] * py + m[5] * pz) * k;
      if (!(x >= 0 && x < width && y >= 0 && y < height)) {
        continue;
      }
      const gap = (x - tapX) ** 2 + (y - tapY) ** 2;
      if (!(gap <= reach)) {
        continue;
      }
      const id = ids[i];
      const leads = gap <= sprite &&
        (depth < frontDepth || (depth === frontDepth && id < ids[front]));
      const nearer = gap < nearGap ||
        (gap === nearGap && (depth < nearDepth || (depth === nearDepth && id < ids[near])));
      if (!leads && !nearer) {
        continue;
      }
      point[0] = xyz[at];
      point[1] = xyz[at + 1];
      point[2] = xyz[at + 2];
      if (obstacles.blocksSightLine(eye, point, tank[2])) {
        continue;
      }
      if (leads) {
        front = i;
        frontDepth = depth;
      }
      if (nearer) {
        near = i;
        nearGap = gap;
        nearDepth = depth;
      }
    }
    const best = front >= 0 ? front : near;
    if (best < 0) {
      return null;
    }
    const at = 3 * best;
    return { x: xyz[at], y: xyz[at + 1], z: xyz[at + 2], id: ids[best], index: best, step };
  }

  function project(x, y, z) {
    if (closed || !visible) {
      return null;
    }
    sight();
    point[0] = x;
    point[1] = y;
    point[2] = z;
    if (projectPoint(pose, screen, point, pixel) === null) {
      return null;
    }
    return { u: pixel.x / screen.width, v: pixel.y / screen.height, depth: pixel.depth };
  }

  function unproject(u, v, z) {
    if (closed || !visible) {
      return null;
    }
    sight();
    const eye = pose.position;
    pixelRay(pose, screen, u * screen.width, v * screen.height, ray);
    const planeZ = z == null ? nearGlassZ(eye[2], tank[2]) : z;
    if (rayPlanePoint(eye, ray, planeZ, plane) === null) {
      return null;
    }
    return { x: plane[0], y: plane[1], z: planeZ };
  }

  function grip(u, v) {
    const at = unproject(u, v);
    if (at === null) {
      return null;
    }
    // `ray` still holds the direction through (u, v).
    const distance = (at.z - pose.position[2]) / ray[2];
    const metresPerPx = (distance * 2 * tanHalfFov) / screen.height;
    at.hit = obstacles.hit(at.x, at.y, LOOK.outline.hitSlackPx * pxScale * metresPerPx);
    return at;
  }

  function orbit(dxPx, dyPx) {
    if (closed || !Number.isFinite(dxPx) || !Number.isFinite(dyPx)) {
      return;
    }
    orbitCamera(eyeState, dxPx, dyPx, LOOK.camera);
    renderer.orbit(dxPx, dyPx);
  }

  function zoom(deltaY) {
    if (closed || !Number.isFinite(deltaY)) {
      return;
    }
    zoomCamera(eyeState, deltaY, LOOK.camera);
    renderer.zoom(deltaY);
  }

  function camera(next) {
    if (!closed && next != null) {
      const limits = LOOK.camera;
      const yaw = Number.isFinite(next.yaw) ? next.yaw : eyeState.yaw;
      const pitch = Number.isFinite(next.pitch) ? next.pitch : eyeState.pitch;
      if (yaw !== eyeState.yaw || pitch !== eyeState.pitch) {
        orbit((eyeState.yaw - yaw) / limits.yawPerPx, (pitch - eyeState.pitch) / limits.pitchPerPx);
      }
      if (Number.isFinite(next.distance) && next.distance > 0 && next.distance !== eyeState.distance) {
        zoom(Math.log(next.distance / eyeState.distance) / limits.zoomPerDelta);
      }
    }
    return { yaw: eyeState.yaw, pitch: eyeState.pitch, distance: eyeState.distance };
  }

  function resize(width, height, area) {
    if (!closed) {
      renderer.resize(width,height,area);
      measure(width,height);
    }
    return { width: canvas.width, height: canvas.height, scale: pxScale };
  }

  function mark(id) {
    const next = id == null ? null : id >>> 0;
    if (next === marked) {
      return;
    }
    marked = next;
    if (!closed && error === null && !stale) {
      submit();
    }
  }

  function dispose() {
    if (closed) {
      return;
    }
    closed = true;
    renderer.removeEventListener('error', onError);
    renderer.destroy();
  }

  return Object.freeze({
    resize, draw, pick, project, unproject, grip, orbit, zoom, camera, mark, dispose,
    present: now=>renderer.present(now),
    get pending(){return renderer.pending},
    get error() {
      return error;
    },
  });
}
