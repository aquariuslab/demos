/**
 * Orbit camera math. Pure functions, no DOM and no WebGL.
 *
 * World coordinates are the tank's own (docs/protocol.md, Coordinate system): metres, x to the
 * right, y up, z towards the default camera. The camera orbits a target at the tank's centre and
 * always stays on the +z side (the yaw limits), so the tank's plane never turns edge-on.
 *
 * A camera state is `{yaw, pitch, distance, zoomed}`. A pose is `{position: Float64Array(3),
 * basis: Float32Array(9)}`: the basis holds the camera's right, up and back axes one after
 * another (the columns of a GLSL mat3), and is written in place so that drawing allocates nothing.
 */

function clamp(value, min, max) {
  return Math.min(max, Math.max(min, value));
}

/**
 * Distance at which the view is `camera.viewWidth` metres wide at the target, within the limits.
 * @param {number} aspect canvas width / height
 * @param {object} camera LOOK.camera
 */
export function fitDistance(aspect, camera) {
  const distance = camera.viewWidth / (2 * Math.tan(camera.fovY / 2) * aspect);
  return clamp(distance, camera.distanceMin, camera.distanceMax);
}

/** The default camera for a canvas of the given aspect ratio. */
export function createCameraState(aspect, camera) {
  return { yaw: camera.yaw, pitch: camera.pitch, distance: fitDistance(aspect, camera), zoomed: false };
}

/** Turns the camera by a pointer drag of (dxPx, dyPx) CSS pixels, within the limits. */
export function orbitCamera(state, dxPx, dyPx, camera) {
  state.yaw = clamp(state.yaw - dxPx * camera.yawPerPx, camera.yawMin, camera.yawMax);
  state.pitch = clamp(state.pitch + dyPx * camera.pitchPerPx, camera.pitchMin, camera.pitchMax);
}

/** Moves the camera closer (deltaY < 0) or further (deltaY > 0), within the limits. */
export function zoomCamera(state, deltaY, camera) {
  state.distance = clamp(state.distance * Math.exp(camera.zoomPerDelta * deltaY), camera.distanceMin, camera.distanceMax);
  state.zoomed = true;
}

/** Refits the distance after a resize, unless the user has already zoomed. */
export function refitCamera(state, aspect, camera) {
  if (!state.zoomed) {
    state.distance = fitDistance(aspect, camera);
  }
}

export function createPose() {
  return { position: new Float64Array(3), basis: new Float32Array(9) };
}

/**
 * Writes the camera position and basis for a state orbiting `target`.
 * @param {{yaw: number, pitch: number, distance: number}} state
 * @param {ArrayLike<number>} target orbit centre [x, y, z]
 * @param {{position: Float64Array, basis: Float32Array}} pose written in place
 */
export function updatePose(state, target, pose) {
  const cp = Math.cos(state.pitch);
  const sp = Math.sin(state.pitch);
  const sy = Math.sin(state.yaw);
  const cy = Math.cos(state.yaw);
  // Back axis: from the target towards the camera.
  const bx = sy * cp;
  const by = sp;
  const bz = cy * cp;
  pose.position[0] = target[0] + state.distance * bx;
  pose.position[1] = target[1] + state.distance * by;
  pose.position[2] = target[2] + state.distance * bz;
  // Right axis: horizontal, perpendicular to the view direction. The pitch limit keeps cp > 0.
  const rx = cy;
  const rz = -sy;
  // Up = back x right.
  const ux = by * rz;
  const uy = bz * rx - bx * rz;
  const uz = -by * rx;
  const m = pose.basis;
  m[0] = rx; m[1] = 0; m[2] = rz;
  m[3] = ux; m[4] = uy; m[5] = uz;
  m[6] = bx; m[7] = by; m[8] = bz;
}

/**
 * A view of the canvas: its size in CSS pixels and the principal point (where the target is
 * drawn), both measured from the canvas's top-left corner.
 * @typedef {{width: number, height: number, centerX: number, centerY: number, tanHalfFov: number}} View
 */

/**
 * Direction of the ray through a point of the canvas, normalised.
 * @param {{basis: Float32Array}} pose
 * @param {View} view
 * @param {number} x CSS pixels from the canvas's left edge
 * @param {number} y CSS pixels from the canvas's top edge
 * @param {Float64Array} out direction [x, y, z], written in place
 */
export function pixelRay(pose, view, x, y, out) {
  const k = view.tanHalfFov / (0.5 * view.height);
  const sx = (x - view.centerX) * k;
  const sy = (view.centerY - y) * k;
  const m = pose.basis;
  const dx = m[0] * sx + m[3] * sy - m[6];
  const dy = m[1] * sx + m[4] * sy - m[7];
  const dz = m[2] * sx + m[5] * sy - m[8];
  const length = Math.hypot(dx, dy, dz);
  out[0] = dx / length;
  out[1] = dy / length;
  out[2] = dz / length;
  return out;
}

/**
 * Canvas position (pixels from the top-left corner) and camera depth of a world point, or null
 * when the point is behind the camera. The inverse of `pixelRay`. Supply `out` to reuse it between draws.
 */
export function projectPoint(pose, view, point, out = {}) {
  const m = pose.basis;
  const px = point[0] - pose.position[0];
  const py = point[1] - pose.position[1];
  const pz = point[2] - pose.position[2];
  const depth = -(m[6] * px + m[7] * py + m[8] * pz);
  if (depth <= 0) {
    return null;
  }
  const k = (0.5 * view.height) / view.tanHalfFov / depth;
  out.x = view.centerX + (m[0] * px + m[1] * py + m[2] * pz) * k;
  out.y = view.centerY - (m[3] * px + m[4] * py + m[5] * pz) * k;
  out.depth = depth;
  return out;
}
