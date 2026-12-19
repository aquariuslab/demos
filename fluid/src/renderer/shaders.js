/**
 * GLSL sources of the renderer, as strings (no shader files: the static server serves only the
 * extensions of its own table). The look constants are written into the source from `LOOK`, and
 * the array and loop bounds from `hello`, so nothing is duplicated as a literal here.
 *
 * The scene traces the studio, plinth, glass, tile and obstacles. Separate passes draw the
 * particles, selectable samples and the paused detail composition.
 */

import { environmentFragment, studioLight } from './studio.js';
import { WATER_GLSL } from './water.js';
import { KeyConvergence } from './convergence.js';

function num(value) {
  if (!Number.isFinite(value)) {
    throw new RangeError(`shader constant ${value} is not a finite number`);
  }
  const text = String(value);
  return /[.e]/.test(text) ? text : `${text}.0`;
}

function vec(values) {
  return `vec${values.length}(${values.map(num).join(', ')})`;
}

export function studioFragment(look) {
  return environmentFragment(look.studio, num, vec);
}

/** Obstacle cross-section functions shared by both programs. */
const OBSTACLE_GLSL = `/* --- Obstacles: a segment with a radius in the x-y plane, through the whole depth --- */
float obsSdf(vec4 a, float r, vec2 q) {
  vec2 ba = a.zw - a.xy, pa = q - a.xy;
  float l2 = dot(ba, ba);
  float h = l2 > 0.0 ? clamp(dot(pa, ba) / l2, 0.0, 1.0) : 0.0;
  return length(pa - ba * h) - r;
}
vec2 obsNormal(vec4 a, float r, vec2 q) {
  vec2 ba = a.zw - a.xy, pa = q - a.xy;
  float l2 = dot(ba, ba);
  float h = l2 > 0.0 ? clamp(dot(pa, ba) / l2, 0.0, 1.0) : 0.0;
  vec2 v = pa - ba * h;
  float l = length(v);
  return l > 0.0 ? v / l : vec2(0.0, 1.0);
}
// Ray parameter of the first entry into the shape, or a negative value when there is none ahead.
float obsRay(vec4 a, float r, vec2 ro, vec2 rd) {
  float rdrd = dot(rd, rd);
  if (rdrd < 1e-12) return -1.0;
  vec2 ba = a.zw - a.xy, oa = ro - a.xy;
  float baba = dot(ba, ba);
  if (baba > 1e-10) {
    float bard = dot(ba, rd), baoa = dot(ba, oa);
    float qa = baba * rdrd - bard * bard;
    if (qa > 1e-12 * baba * rdrd) {
      float qb = baba * dot(rd, oa) - baoa * bard;
      float qc = baba * dot(oa, oa) - baoa * baoa - r * r * baba;
      float h = qb * qb - qa * qc;
      if (h < 0.0) return -1.0;
      float t = (-qb - sqrt(h)) / qa;
      float y = baoa + t * bard;
      if (y > 0.0 && y < baba) return t;
      if (y > 0.0) oa = ro - a.zw;
    } else if (bard < 0.0) {
      oa = ro - a.zw;
    }
  }
  float b = dot(rd, oa), c = dot(oa, oa) - r * r;
  float h = b * b - rdrd * c;
  if (h < 0.0) return -1.0;
  return (-b - sqrt(h)) / rdrd;
}`;

export const QUAD_VERTEX = `#version 300 es
in vec2 aPos;
void main() { gl_Position = vec4(aPos, 0.0, 1.0); }`;

/**
 * Fragment shader of the scene pass.
 * @param {object} look LOOK
 * @param {{maxObstacles: number}} limits hello's obstacle limit
 */
export function sceneFragment(look, limits) {
  const { studio, plinth, glass, outline } = look;
  // GLSL arrays cannot be empty; with a limit of 0 the single slot is never read (uObsCount = 0).
  const slots = Math.max(1, limits.maxObstacles);
  return `#version 300 es
precision highp float;
out vec4 outCol;

#define MAX_OBS ${slots}

uniform vec2 uOrigin;       // visible origin on the camera, px
uniform vec2 uRes;          // full camera size, px
uniform vec2 uCenter;       // principal point, px from the bottom-left corner
uniform float uPxScale;     // drawing buffer px per CSS px
uniform float uTanFov;
uniform vec3 uCam;
uniform mat3 uCamM;         // camera right, up, back
uniform vec3 uTank;         // tank size from hello, m
uniform vec4 uObsA[MAX_OBS];   // segment ends (ax, ay, bx, by); a pillar has both ends at its centre
uniform float uObsR[MAX_OBS];
uniform int uObsCount;
uniform int uSelected;         // index of the outlined obstacle, -1 for none
uniform vec4 uPreviewA;        // drag preview, same layout
uniform float uPreviewR;       // 0 = no preview
uniform float uGlassZ;         // z of the pane nearest to the camera
uniform float uSaturation;
uniform sampler2D uWaterLight;
uniform bool uHasWater;

const vec3 WALL = ${vec(studio.wall)};
const vec3 FLOORC = ${vec(studio.floorNear)};
const vec3 KEY = normalize(${vec(studio.keyLight)});
const vec3 GLASS_TINT = ${vec(glass.tint)};
const float PLINTH_M = ${num(plinth.margin)};
const float PLINTH_H = ${num(plinth.height)};
const float GLASS_T = ${num(glass.thickness)};
const float GLASS_IOR = ${num(glass.ior)};

uniform highp uint uMaterial;
float hash(vec2 p) {
  uvec2 v = floatBitsToUint(p);
  uint n = (v.x * 2246822519u) ^ (v.y * 3266489917u) ^ uMaterial;
  n = (n ^ (n >> 16)) * 2246822519u;
  n = (n ^ (n >> 13)) * 3266489917u;
  return float((n ^ (n >> 16)) >> 8) * (1.0/16777216.0);
}
float schlick(float c, float f0) { return f0 + (1.0 - f0) * pow(1.0 - clamp(c, 0.0, 1.0), 5.0); }

${OBSTACLE_GLSL}
int obsInside(vec2 q) {
  for (int i = 0; i < uObsCount; i++) {
    if (obsSdf(uObsA[i], uObsR[i], q) < 0.0) return i;
  }
  return -1;
}
/* --- Studio --- */
${studioLight(look, num, vec)}
// kind 0: a tank face with outward normal n; 1: an obstacle with surface normal n.
void segmentEnd(vec3 p, vec3 d, out float L, out int kind, out vec3 n) {
  vec3 nIn, nOut;
  vec2 tb = boxHit(p, d, vec3(0.0), uTank, nIn, nOut);
  L = max(tb.y, 0.0);
  kind = 0;
  n = nOut;
  for (int i = 0; i < uObsCount; i++) {
    float t = obsRay(uObsA[i], uObsR[i], p.xy, d.xy);
    if (t > 0.0 && t < L) {
      L = t;
      kind = 1;
      n = vec3(obsNormal(uObsA[i], uObsR[i], p.xy + d.xy * t), 0.0);
    }
  }
}

// Shade the first solid hit or the pane at the far end of the visible segment.
vec3 exitLight(vec3 q, vec3 rd, int kind, vec3 nEnd, float aa, vec3 shift) {
  if (kind == 1) return shadeObs(q, nEnd, rd);
  if (nEnd.y < -0.5) return floorColor(q + shift, rd);
  if (nEnd.y > 0.5) return studioBackdrop(WALL);
  float F = paneFresnel(rd, nEnd);
  vec3 pane = (1.0 - F) * GLASS_TINT;
  vec3 behind = F * env(reflect(rd, nEnd)) * 0.63;
  behind += glassEdge(q, nEnd, rd, aa, pane) * 0.60;
  return behind + pane * shadeOutside(q + shift + paneShift(rd, -nEnd), rd);
}

${WATER_GLSL}

// External air/glass return plus the internal glass/water return. The
// denominator sums further round trips between the two interfaces.
float wetPane(float cosine, float air) {
  const float ratio = (GLASS_IOR - 1.333) / (GLASS_IOR + 1.333);
  float inGlass = sqrt(1.0 - (1.0 - cosine * cosine) / (GLASS_IOR * GLASS_IOR));
  float back = schlick(inGlass, ratio * ratio);
  return air + (1.0 - air) * (1.0 - air) * back / (1.0 - air * back);
}

vec3 trace(vec3 ro, vec3 rd) {
  vec3 col = vec3(0.0), thr = vec3(1.0), shift = vec3(0.0);
  vec3 nI, nO;
  vec2 tb = boxHit(ro, rd, vec3(0.0), uTank, nI, nO);
  bool outside = tb.x > tb.y || tb.y < 0.0 || outsideT(ro, rd) < tb.x;
  // Blend the analytic box silhouette by the distance a ray travels
  // between the two adjacent faces within one pixel.
  float footprint = max(0.00001, tb.x * 2.0 * uTanFov / uRes.y);
  float edge = (tb.y - tb.x) * abs(dot(nI, rd) * dot(nO, rd)) / footprint;
  float coverage = outside ? 0.0 : smoothstep(0.0, 0.92, edge);
  vec3 background = vec3(0.0);
  if (coverage < 1.0) {
    background = shadeOutside(ro, rd);
    if (outside) return background;
  }
  vec3 p = ro + rd * max(tb.x, 0.0);
  float aa = max(tb.x, 0.0) * uTanFov / uRes.y * 1.4;
  col += glassEdge(p, nI, rd, aa, thr);
  float F = 0.0;
  vec3 paneReflection = vec3(0.0);
  if (nI.y <= 0.5) {
    F = paneFresnel(rd, nI);
    paneReflection = env(reflect(rd, nI));
    // Broad studio diffusion reflected in the upright sheet. The glints
    // slide along the cut glass when orbiting around it.
    float softbox = p.x / uTank.x + 0.16 * p.y - 0.37 * rd.x;
    float card = exp(-170.0 * (softbox - 0.32) * (softbox - 0.32));
    float fill = exp(-45.0 * (softbox - 0.96) * (softbox - 0.96));
    paneReflection += vec3(0.88, 0.93, 0.96) * (0.49 * card + 0.67 * fill) * abs(nI.z);
    col += F * paneReflection;
    thr *= (1.0 - F) * GLASS_TINT;
    shift = paneShift(rd, nI);
  } else {
    // The top is open. Only rays crossing the inset band hit the polished top edges.
    float rim = 1.0 - smoothstep(GLASS_T - aa, GLASS_T + aa, edgeDist(p, nI));
    col += rim * 0.33 * env(reflect(rd, nI));
    thr *= 1.0 - 0.42 * rim;
  }

  int cap = obsInside(p.xy);
  if (cap >= 0) {
    float inset = -obsSdf(uObsA[cap], uObsR[cap], p.xy);
    return mix(background, col + thr * capMetal(p, rd, nI, cap, inset), coverage);
  }

  float L; int kind; vec3 nEnd;
  segmentEnd(p, rd, L, kind, nEnd);
  vec3 q = p + rd * L;
  vec3 behind = exitLight(q, rd, kind, nEnd, aa, shift);
  if (uHasWater) {
    float contact;
    behind = sprayColor(p, q, rd, behind, contact);
    if (contact > SPRAY_BODY && nI.y <= 0.5 && F < 1.0) {
      float wet = smoothstep(SPRAY_BODY, 1.0, contact);
      float air = F / (2.0 - F);
      float inner = wetPane(abs(dot(rd, nI)), air);
      // Return the lost reflection to transmission. Only light reflected
      // at the inner face sees the refracted key and its shadow.
      float delta = wet * (inner - F);
      float change = convergence(p.xy / uTank.xy) - 1.0;
      col += (delta + wet * (inner - air) * change) * paneReflection;
      col += wet * max(change, 0.0) * ${vec(look.studio.causticTint)} * 0.12 * (1.0 - F);
      thr *= 1.0 - delta / (1.0 - F);
    }
  }
  return mix(background, col + thr * behind, coverage);
}

// Outline of an obstacle's cross-section in the plane of the near pane.
float outlineMask(float s, float px) {
  float hw = 0.5 * ${num(outline.widthPx)} * uPxScale * px;
  return 1.0 - smoothstep(hw - 0.5 * px, hw + 0.5 * px, abs(s));
}

void main() {
  vec2 px = (gl_FragCoord.xy + uOrigin) - uCenter;
  vec3 rd = normalize(uCamM * vec3(px / (0.5 * uRes.y) * uTanFov, -1.0));
  rd += vec3(1e-6);
  vec3 col = trace(uCam, rd);
  col = min(col, 0.91) + 0.09 * (1.0 - exp(-max(col - 0.91, 0.0) / 0.15));

  float tpl = (uGlassZ - uCam.z) / rd.z;
  if (tpl > 0.0 && (uSelected >= 0 || uPreviewR > 0.0)) {
    vec3 hp = uCam + rd * tpl;
    if (hp.x > 0.0 && hp.x < uTank.x && hp.y > 0.0 && hp.y < uTank.y) {
      float w = tpl * 2.0 * uTanFov / uRes.y;     // size of one drawing-buffer pixel in the plane, m
      const vec3 AMBER = ${vec(outline.color)};
      if (uPreviewR > 0.0) {
        float s = obsSdf(uPreviewA, uPreviewR, hp.xy);
        if (s < 0.0) col = mix(col, AMBER, ${num(outline.previewFill)});
        col = mix(col, AMBER, outlineMask(s, w));
      } else {
        if (uSelected >= 0 && uSelected < uObsCount) {
          col = mix(col, AMBER, outlineMask(obsSdf(uObsA[uSelected], uObsR[uSelected], hp.xy), w));
        }
      }
    }
  }
  col = clamp(col, 0.0, 1.0);
  col = mix(vec3(dot(col, vec3(0.2126, 0.7152, 0.0722))), col, uSaturation);
  outCol = vec4(col, 1.0);
}`;
}

/** World-space positions projected as droplets or as single-pixel detail points. */
export function pointVertex(look, limits) {
  const { diameterMetres, minPx, maxPx } = look.droplets;
  const slots = Math.max(1, limits.maxObstacles);
  return `#version 300 es
precision highp float;
#define MAX_OBS ${slots}
in vec3 aP;
flat out vec3 vKey;
flat out float vDepth;
flat out float vDensity;
flat out float vGain;
flat out vec3 vDisc;
uniform vec2 uOrigin;
uniform vec2 uWindow;
uniform float uPointPx;
uniform sampler2D uWaterLight;
uniform bool uHasWater;

uniform vec2 uRes;
uniform vec2 uCenter;
uniform float uPxScale;
uniform float uTanFov;
uniform vec3 uCam;
uniform mat3 uCamM;
uniform vec3 uTank;
uniform vec4 uObsA[MAX_OBS];
uniform float uObsR[MAX_OBS];
uniform int uObsCount;

${OBSTACLE_GLSL}

// True when the straight line from the camera to the particle passes through an obstacle.
bool hidden(vec3 p) {
  vec3 d = p - uCam;
  // The obstacles extend between the two depth planes.
  float t0 = 0.0;
  if (uCam.z > uTank.z) t0 = (uTank.z - uCam.z) / d.z;
  if (uCam.z < 0.0) t0 = -uCam.z / d.z;
  vec2 start = uCam.xy + d.xy * t0;
  vec2 rest = d.xy * (1.0 - t0);
  for (int i = 0; i < uObsCount; i++) {
    if (obsSdf(uObsA[i], uObsR[i], start) < 0.0) return true;
    float t = obsRay(uObsA[i], uObsR[i], start, rest);
    if (t > 0.0 && t < 1.0) return true;
  }
  return false;
}

void main() {
  vec3 v = transpose(uCamM) * (aP - uCam);
  float z = max(-v.z, 0.01);
  vec2 px = uCenter + v.xy / z / uTanFov * 0.5 * uRes.y;
  // The virtual camera can exceed the driver's largest viewport. Rasterise
  // only in the actual window. The disc still owns its full camera address.
  vec2 local = px - uOrigin;
  vKey = vec3(0.0, 0.0, 1.0);
  vDepth = 0.0;
  vDensity = 0.0;
  vGain = 0.0;
  if (uPointPx <= 0.0) {
    vKey = transpose(uCamM) * normalize(${vec(look.studio.keyLight)});
    vec4 water = uHasWater ? texture(uWaterLight, clamp(aP.xy / uTank.xy, 0.0, 1.0)) : vec4(0.0);
    float density = water.r;
    vDensity = smoothstep(0.24, 0.73, density);
    float front = clamp(uCam.z < 0.0 ? aP.z / uTank.z : 1.0 - aP.z / uTank.z, 0.0, 1.0);
    vDepth = density * front;
    // The key after the free surface, at this parcel's place in the same map.
    // Read in quarter bytes, so a level pool gives exactly zero.
    vec2 size = vec2(textureSize(uWaterLight, 0));
    vec2 node = clamp(aP.xy / uTank.xy, 0.0, 1.0) * (size - 1.0) + 0.5;
    float level = uHasWater ? floor(textureLod(uWaterLight, node / size, 0.0).a * (4.0 * 255.0) + 0.5) : ${4 * KeyConvergence.unit}.0;
    vGain = level / ${4 * KeyConvergence.unit}.0 - 1.0;
  }
  float diameter = ${num(diameterMetres)} * uRes.y / (2.0 * z * uTanFov);
  // A stable size on each point avoids shimmer when the camera moves.
  float seed = fract(float(gl_VertexID) * 0.618034);
  float spread = 0.66 + 0.61 * seed + 1.41 * pow(seed, 16.0);
  float pixels = diameter * mix(spread, 0.90, vDensity);
  gl_PointSize = uPointPx > 0.0 ? uPointPx : clamp(pixels, ${num(minPx)} * uPxScale, ${num(maxPx)} * uPxScale);
  vDisc = vec3(px, gl_PointSize);
  // A disc whose centre has crossed the edge can still light the window.
  // Move only the covering square. The fragment reads the original centre.
  vec2 centre = clamp(local, vec2(0.0), uWindow);
  bool outside = any(greaterThan(abs(local - centre), vec2(0.5 * gl_PointSize)));
  gl_Position = outside || v.z >= 0.0 || hidden(aP) ? vec4(2.0, 2.0, 2.0, 1.0)
    : vec4(centre / uWindow * 2.0 - 1.0, 0.0, 1.0);
}`;
}

/** The selectable points use the same positions for rasterisation and hit testing. */
export const PICKABLE_POINT_VERTEX = `#version 300 es
in vec3 aP;
uniform vec4 uClip;
uniform float uPointPx;
void main() {
  gl_Position = vec4(aP.xy * uClip.xy + uClip.zw, aP.z, 1.0);
  gl_PointSize = uPointPx;
}`;

export function pointFragment(material) {
  const inputs = material.water ? `uniform float uPointPx;\nflat in vec3 vKey;\nflat in float vDepth;\nflat in float vDensity;\nflat in float vGain;\nflat in vec3 vDisc;\nuniform vec2 uOrigin;\n` : '';
  const optical = material.water ? `
  if (uPointPx <= 0.0) {
    // Surface normal of the original circular sprite. The refracted and reflected
    // directions see different parts of the studio even at the scale of one drop.
    n.y = -n.y;
    vec3 transmission = refract(vec3(0.0, 0.0, -1.0), n, 1.0 / ${num(material.ior)});
    vec3 reflected = reflect(vec3(0.0, 0.0, -1.0), n);
    float through = smoothstep(-0.33, 0.34, transmission.y + 0.34 * transmission.x);
    vec3 clear = mix(${vec(material.rim)}, ${vec(material.core)}, 0.16 + 0.67 * through);
    float fresnel = 0.020 + 0.980 * pow(1.0 - n.z, 5.0);
    vec3 studio = mix(vec3(0.02, 0.05, 0.08), vec3(0.93, 0.98, 1.0),
      smoothstep(-0.40, 0.42, reflected.y));
    float highlight = pow(max(dot(reflected, vKey), 0.0), 13.0);
    vec3 bounce = normalize(vec3(0.66, -0.42, 0.55));
    float sparkle = pow(max(dot(reflected, bounce), 0.0), 18.0);
    float ribbon = exp(-24.0 * (reflected.x + 0.36) * (reflected.x + 0.36));
    ribbon *= smoothstep(-0.12, 0.55, reflected.z);
    tint = mix(clear, studio, fresnel) * (1.0 - 0.11 * vDepth)
      + ${num(material.glint)} * vec3(0.97, 0.99, 1.0) * (highlight + 0.32 * sparkle + 0.32 * ribbon);
    float sparkleArc = smoothstep(0.52, 0.74, r2) * max(0.0, n.x - n.y);
    tint += vec3(1.0, 0.95, 0.86) * (0.86 * sparkleArc + 0.27 * sparkle);
    tint = clamp(tint, 0.0, 1.0);
    alpha *= 0.28 + 0.47 * max(through, fresnel) + 0.25 * highlight;
    // Keep individual highlights in air and soften overlapping sprites in water.
    vec3 body = mix(vec3(0.10, 0.44, 0.58), vec3(0.35, 0.78, 0.86), 1.0 - vDepth);
    // The droplets stand in the same key as the body behind them: the gain term of spray.js.
    body = clamp(body + vec3(0.37, 0.41, 0.41) * (0.17 * vGain), 0.0, 1.0);
    tint = mix(tint, body, 0.73 * vDensity);
    alpha = mix(alpha, uOpacity * 0.127 * (1.0 - smoothstep(0.12, 1.0, r2)), vDensity);
  }` : `
  // A small, soft point indicates a selectable ID without implying trapped air.
  tint = mix(${vec(material.core)}, ${vec(material.rim)}, 0.34 * r2);
  alpha *= 1.0 - smoothstep(0.03, 0.92, r2);`;
  return `#version 300 es
precision highp float;
uniform float uSaturation;
uniform float uOpacity;
${inputs}
out vec4 outCol;
void main() {
  // The optical normal belongs to the full physical disc. A translated
  // window must not round its interpolated sprite coordinates differently.
  vec2 c = ${material.water ? '((gl_FragCoord.xy + uOrigin) - vDisc.xy) * vec2(2.0,-2.0) / vDisc.z' : 'gl_PointCoord * 2.0 - 1.0'};
  float r2 = dot(c, c);
  if (r2 >= 1.0) discard;
  // The projected hemisphere supplies a soft body colour and a small upper-left highlight.
  vec3 n = vec3(c, sqrt(1.0 - r2));
  float lit = max(dot(n, normalize(vec3(-0.42, -0.48, 0.77))), 0.0);
  vec3 tint = mix(${vec(material.rim)}, ${vec(material.core)}, 0.43 * n.z + 0.28 * lit);
  tint = mix(tint, vec3(1.0), ${num(material.glint)} * pow(lit, 20.0));
  float alpha = uOpacity * (1.0 - smoothstep(0.68, 1.0, r2));
  ${optical}
  vec3 color = mix(vec3(dot(tint, vec3(0.2126, 0.7152, 0.0722))), tint, uSaturation);
  outCol = vec4(color * alpha, alpha);
}`;
}

// Accumulate the bounded detail coverage separately from the tank scene.
export function detailFragment(look) {
  return `#version 300 es
precision highp float;
uniform sampler2D uScene;
uniform sampler2D uCoverage;
uniform bool uShowCoverage;
out vec4 outCol;
void main() {
  ivec2 px = ivec2(gl_FragCoord.xy);
  vec3 scene = texelFetch(uScene, px, 0).rgb;
  vec4 detail = uShowCoverage ? texelFetch(uCoverage, px, 0) : vec4(0.0);
  outCol = vec4(scene * (1.0 - detail.a) + detail.rgb * ${vec(look.droplets.detailTint)}, 1.0);
}`;
}
