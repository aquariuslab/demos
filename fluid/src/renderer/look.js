/**
 * The look of the scene: every constant that is a design decision and not simulation data.
 *
 * The tank's dimensions, the obstacle limits and the obstacle shapes are never
 * here: they come from the `hello` and `frame` messages (architecture P7). The values below are
 * the approved cool-studio look (camera, glass, plinth, studio, tiles, droplets).
 *
 * Colours are display-referred RGB in 0..1 (the hex value divided by 255); lengths are metres,
 * angles radians, unless the name says otherwise.
 */

const DEG = Math.PI / 180;

/** `#RRGGBB` as [r, g, b] in 0..1. */
function hex(value) {
  const n = Number.parseInt(value.slice(1), 16);
  return Object.freeze([((n >> 16) & 0xff) / 255, ((n >> 8) & 0xff) / 255, (n & 0xff) / 255]);
}

function deepFreeze(object) {
  for (const value of Object.values(object)) {
    if (typeof value === 'object' && value !== null && !Object.isFrozen(value)) {
      deepFreeze(value);
    }
  }
  return Object.freeze(object);
}

export const LOOK = deepFreeze({
  camera: {
    /** Height of the orbit target; its x and z are the tank's centre (from hello). */
    targetY: 0.4,
    fovY: 30 * DEG,
    yaw: -22 * DEG,
    yawMin: -75 * DEG,
    yawMax: 75 * DEG,
    pitch: 14 * DEG,
    pitchMin: 2 * DEG,
    pitchMax: 55 * DEG,
    /** The default distance is fitted so that the view is this wide at the target. */
    viewWidth: 1.82,
    distanceMin: 1.2,
    distanceMax: 8.0,
    /** Radians per CSS pixel of an orbit drag. */
    yawPerPx: 0.006,
    pitchPerPx: 0.005,
    /** zoom(deltaY) multiplies the distance by e^(zoomPerDelta * deltaY). */
    zoomPerDelta: 0.001,
    /** The target is drawn this many CSS pixels above the canvas centre (room for the meter row). */
    centerRaisePx: 18,
  },

  studio: {
    wall: hex('#000000'),
    floorNear: hex('#060B10'),
    /** The floor colour reaches the pure #000000 darkroom boundary between these distances from the tank. */
    floorBlendStart: 0.18,
    floorBlendEnd: 1.55,
    /** Contact shadow under the plinth, shifted to the right and back: strength and falloff 1/m. */
    shadowOffset: [0.032, 0.018],
    shadowTight: 0.62,
    shadowTightFalloff: 31.0,
    shadowWide: 0.30,
    shadowWideFalloff: 3.5,
    /** Main light direction (towards the light). */
    keyLight: [-0.50, 0.83, -0.27],
    /** Long ceiling strip and upright softbox, visible in the materials' reflections. */
    ceilingLight: { radiance: 3.15, center: [0.20, -3.30], half: [3.15, 0.22], soft: 0.24, scale: 1.0 },
    uprightLight: { radiance: 1.85, center: [0.93, -0.73], half: [0.055, 1.12], soft: 0.20, scale: 3.2 },
    /** Maximum distance of water caustics from the tank; their hue also carries inside the glass. */
    causticReach: 0.78,
    causticTint: hex('#C8F4FF'),
  },

  plinth: {
    color: hex('#18222A'),
    /** How far the plinth extends past the tank on every side, and its height. */
    margin: 0.021,
    height: 0.039,
    bevel: 0.005,
    /** Flat shading per face: top, front, back, left, right. */
    faceLight: [1.15, 0.88, 0.68, 0.97, 0.73],
  },

  glass: {
    f0: 0.044,
    ior: 1.52,
    thickness: 0.013,
    /** Transmission of one pane. */
    tint: [0.980, 0.995, 0.999],
    /** Width of the blue-green tinted seam at a pane edge. */
    edgeWidth: 0.0040,
    edgeColor: hex('#84EEFF'),
    /** Transmission of the edge line (it darkens what is behind it). */
    edgeTint: [0.055, 0.16, 0.21],
  },

  tiles: {
    colorA: hex('#162834'),
    colorB: hex('#0A131A'),
  },

  droplets: {
    core: [0.86, 0.98, 1.0],
    rim: [0.12, 0.41, 0.54],
    opacity: 0.90,
    glint: 0.92,
    ior: 1.333,
    water: true,
    /** Perspective-scaled diameter with CSS pixel bounds for the live view. */
    diameterMetres: 0.006,
    minPx: 2.2,
    maxPx: 4.2,
    detailTint: [0.55, 0.84, 0.91],
    detailOpacity: 0.28,
    detailSizePx: 1.0,
  },

  /** The small blue dots identify the points with an address available for picking. */
  pickablePoints: {
    core: [0.17, 0.49, 0.62],
    rim: [0.56, 0.82, 0.89],
    glint: 0.0,
    sizePx: 3.5,
    opacity: 0.55,
    hitRadiusPx: 8,
  },

  /** Hollow outline around the selected address, in CSS pixels. */
  particleMarker: {
    color: hex('#E31523'),
    sizePx: 16,
    strokePx: 2,
  },

  obstacle: {
    color: hex('#22303A'),
    ambient: 0.42,
    diffuse: 0.64,
    glossStrength: 0.48,
    glossPower: 54.0,
    rimColor: [0.06, 0.12, 0.16],
  },

  outline: {
    color: hex('#F0A63C'),
    widthPx: 1.5,
    /** The drag preview is filled with this share of the outline colour. */
    previewFill: 0.14,
    /** hitObstacle accepts a point this many CSS pixels outside an obstacle's cross-section. */
    hitSlackPx: 4,
  },

  /** `setDimmed(true)` draws the last frame with this saturation so it does not look alive. */
  dimmedSaturation: 0.3,
});
