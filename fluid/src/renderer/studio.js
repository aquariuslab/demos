import { CONVERGENCE_GLSL } from './convergence.js';

// The studio lights depend only on direction. Bake their radiance into a cube
// once per context, in WebGL's positive-X through negative-Z face order.
export function environmentFragment(studio, num, vec) {
  return `#version 300 es
precision highp float;
uniform int uFace;
uniform float uSide;
out vec4 outColor;
const vec3 WALL = ${vec(studio.wall)};
const vec3 FLOORC = ${vec(studio.floorNear)};

float rectMask(vec2 p, vec2 c, vec2 hf, float soft) {
  vec2 q = abs(p - c) - hf;
  return 1.0 - smoothstep(0.0, soft, max(q.x, q.y));
}
vec3 env(vec3 d) {
  // Pure optical darkroom environment: black chamber with calibrated key/rim specular softboxes.
  float horizon = d.y + 0.065 * d.x;
  vec3 c = mix(vec3(0.006, 0.011, 0.016), vec3(0.014, 0.026, 0.036), smoothstep(-0.45, 0.40, horizon));
  float flag = smoothstep(0.24, 0.81, d.x) * (1.0 - smoothstep(-0.12, 0.56, d.y));
  c *= (1.0 - 0.82 * flag) * (0.22 + 0.78 * smoothstep(0.014, 0.18, abs(horizon + 0.13)));
  c += vec3(0.22, 0.30, 0.36) * exp(-900.0 * horizon * horizon);
  if (d.y > 0.04) {
    vec2 p = d.xz / d.y * ${num(studio.ceilingLight.scale)};
    float strip = rectMask(p, ${vec(studio.ceilingLight.center)}, ${vec(studio.ceilingLight.half)}, ${num(studio.ceilingLight.soft)});
    c = mix(c, vec3(1.0, 0.99, 0.97) * ${num(studio.ceilingLight.radiance)}, strip);
  }
  if (d.z > 0.15) {
    vec2 p = d.xy / d.z * ${num(studio.uprightLight.scale)};
    float key = rectMask(p, ${vec(studio.uprightLight.center)}, ${vec(studio.uprightLight.half)}, ${num(studio.uprightLight.soft)});
    float fill = rectMask(p, vec2(-2.2, -0.75), vec2(0.44, 1.18), 0.73);
    c += vec3(0.93, 0.98, 1.0) * ${num(studio.uprightLight.radiance)} * key;
    c += vec3(0.42, 0.38, 0.34) * fill;
  }
  // A low rear strip catches the sides of droplets and the ends of the bevels.
  if (d.x < -0.34) {
    float back = rectMask(d.zy / -d.x, vec2(-0.56, -0.56), vec2(0.038, 0.53), 0.086);
    c += vec3(1.15, 0.98, 0.84) * back;
  }
  return c;
}

void main() {
  vec2 p = gl_FragCoord.xy * (2.0 / uSide) - 1.0;
  vec3 d;
  if (uFace == 0) d = vec3(1.0, -p.y, -p.x);
  else if (uFace == 1) d = vec3(-1.0, -p.y, p.x);
  else if (uFace == 2) d = vec3(p.x, 1.0, p.y);
  else if (uFace == 3) d = vec3(p.x, -1.0, -p.y);
  else if (uFace == 4) d = vec3(p.x, -p.y, 1.0);
  else d = vec3(-p.x, -p.y, -1.0);
  outColor = vec4(env(normalize(d)) * 0.25, 1.0);
}`;
}

/** Studio, glass and opaque material lighting shared by the tank rays. */
export function studioLight(look, num, vec) {
  const { studio, plinth, glass, tiles, obstacle } = look;
  return `uniform samplerCube uEnvironment;
${CONVERGENCE_GLSL}
vec3 env(vec3 direction) {
  return 4.0 * textureLod(uEnvironment, direction, 0.0).rgb;
}
// Width of the portion of a fine highlight covered by this pixel.
float polishedLine(float x, float halfWidth, float aa) {
  return smoothstep(-aa, aa, x + halfWidth) - smoothstep(-aa, aa, x - halfWidth);
}
// Long, staggered scratches in two gauges. Average them out as they become subpixel.
float brushGrain(vec2 uv, float pixel) {
  vec2 q = uv * vec2(660.0, 37.0);
  vec2 cell = floor(q);
  vec2 t = smoothstep(vec2(0.0), vec2(1.0), fract(q));
  float coarse = mix(mix(hash(cell), hash(cell + vec2(1, 0)), t.x),
                     mix(hash(cell + vec2(0, 1)), hash(cell + vec2(1, 1)), t.x), t.y);
  float fine = hash(floor(uv * vec2(1630.0, 42.0)));
  return 0.43 * (coarse - 0.5) * (1.0 - smoothstep(0.0011, 0.0030, pixel))
       + (fine - 0.5) * (1.0 - smoothstep(0.0004, 0.0014, pixel));
}
vec3 wetSteel(vec3 p, vec3 steel) {
  if (!uHasWater) return steel;
  vec4 water = texture(uWaterLight, clamp(p.xy / uTank.xy, 0.0, 1.0));
  // The column height cannot tell whether there is an air gap next to the steel.
  return steel * mix(vec3(1.0), vec3(0.69, 0.89, 0.97), 0.38 * water.r);
}
vec3 capMetal(vec3 p, vec3 rd, vec3 nI, int cap, float inset) {
  vec4 axis = uObsA[cap];
  float r = uObsR[cap];
  vec2 span = axis.zw - axis.xy;
  float len = length(span);
  // Keep the brush direction fixed to the cut face. A pillar has no longitudinal axis.
  vec2 dir = len > 0.0 ? span / len : normalize(vec2(0.94, -0.34));
  mat2 basis = mat2(dir, vec2(-dir.y, dir.x));
  vec2 uv = (p.xy - 0.5 * (axis.xy + axis.zw)) * basis;
  vec2 local = uv / vec2(0.5 * len + r, r);
  vec2 eye = -rd.xy * basis;
  float pixel = 2.0 * distance(p, uCam) * uTanFov / uRes.y / max(0.22, abs(dot(rd, nI)));
  // Fine, interrupted strokes parallel to the brush, fixed to the metal.
  // Limit frequency at small sizes, then fade out on distant faces.
  vec2 brush = uv + uv.yx * vec2(0.14, 0.0);
  float grain = brushGrain(brush, pixel);
  vec2 stroke = brush * vec2(575.0, 34.0);
  vec2 row = floor(stroke);
  float scratch = mix(hash(row), hash(row + vec2(0.0, 1.0)), fract(stroke.y)) - 0.5;
  grain += 1.36 * scratch * (1.0 - smoothstep(0.0026, 0.0065, pixel));

  // The elongated softbox is blurred along the polish. A dark card below
  // it stays visible between the key and the much narrower reflected strip.
  float pillar = 1.0 - smoothstep(0.0, r, len);
  float x = local.x + 0.50 * eye.x;
  float y = local.y + 0.15 * x - 0.56 * eye.y + 0.045 * grain;
  float key = exp(-1.6 * (x + 0.58) * (x + 0.58) - 5.7 * (y - 0.27) * (y - 0.27));
  float strip = exp(-35.0 * (y - 0.27) * (y - 0.27));
  float flag = exp(-3.7 * (y + 0.17) * (y + 0.17));
  float bounce = exp(-8.1 * (y + 0.82) * (y + 0.82));
  vec3 steel = ${vec(obstacle.color)} * (0.87 + 0.36 * pillar) + vec3(0.085, 0.056, 0.048) * pillar;
  steel *= 1.0 - (0.36 - 0.18 * pillar) * flag;
  steel += vec3(0.99, 0.97, 0.96) * ((0.16 + 0.25 * pillar) * key + (0.032 + 0.043 * pillar) * strip);
  steel += vec3(0.13, 0.15, 0.16) * bounce * (0.62 - 0.31 * x);
  steel += (0.064 + 0.092 * key) * grain;

  float width = min(0.006, 0.15 * r);
  float aa = 0.62 * pixel;
  if (inset < width + aa) {
    vec3 side = vec3(obsNormal(axis, r, p.xy), 0.0);
    float bevel = 1.0 - smoothstep(0.0, width + aa, inset);
    vec3 polished = reflect(rd, normalize(mix(nI, side, 0.84 * bevel)));
    float shine = polishedLine(inset - 0.70 * width, 0.15 * width, aa);
    vec3 edge = vec3(0.023, 0.032, 0.040) + 0.33 * env(polished);
    steel = mix(steel, edge, 1.0 - smoothstep(width - aa, width + aa, inset));
    steel += vec3(1.0, 0.87, 0.72) * shine * (0.30 + 0.88 * abs(dot(side, KEY)));
  }
  return wetSteel(p, steel);
}
vec3 shadeObs(vec3 p, vec3 n, vec3 d) {
  // Nearby cards have parallax across the long flat side of the capsule.
  vec3 probe = normalize(reflect(d, n) + (p / uTank - 0.5) * vec3(1.38, 0.27, 0.25));
  float dif = max(dot(n, KEY), 0.0);
  float rim = schlick(dot(-d, n), 0.09);
  float spec = pow(max(dot(probe, KEY), 0.0), ${num(obstacle.glossPower)});
  float band = probe.x - 0.27 * probe.y;
  float silver = exp(-96.0 * (band + 0.21) * (band + 0.21));
  float warm = exp(-52.0 * (band - 0.45) * (band - 0.45));
  float pixel = 2.0 * distance(p, uCam) * uTanFov / uRes.y;
  float grain = brushGrain(vec2(dot(p.xy, vec2(0.63, 0.77)), p.z), pixel);

  vec3 steel = 0.29 * ${vec(obstacle.color)} * (${num(obstacle.ambient)} + ${num(obstacle.diffuse)} * dif);
  steel += env(probe) * (0.29 + 0.21 * rim) + ${vec(obstacle.rimColor)} * rim;
  steel += vec3(0.23, 0.27, 0.28) * silver + vec3(0.24, 0.20, 0.16) * warm;
  steel += ${num(obstacle.glossStrength)} * spec + 0.051 * grain;
  float lip = min(p.z, uTank.z - p.z);
  float sweep = p.z / uTank.z - 0.70 + 0.31 * probe.x;
  float roll = exp(-12.0 * sweep * sweep) * smoothstep(0.04, 0.93, n.y);
  steel += vec3(0.16, 0.185, 0.20) * roll;
  steel *= 0.48 + 0.52 * smoothstep(0.001, 0.009, lip);
  steel += vec3(0.73, 0.77, 0.79) * polishedLine(lip - 0.0040, 0.0007, pixel) * (0.32 + 0.53 * roll);
  if (uHasWater && n.y > 0.0) {
    vec2 colW = poolColumn(clamp(p.x / uTank.x, 0.0, 1.0));
    float sub = colW.y * smoothstep(-0.01, 0.06, colW.x * uTank.y - p.y);
    float cGain = max(0.0, convergence(clamp(p.xy / uTank.xy, 0.0, 1.0)) - 1.0);
    steel += ${vec(studio.causticTint)} * (0.28 * sub * dif * cGain);
  }
  return wetSteel(p, steel);
}
float sdRect(vec2 p, vec2 hf) {
  vec2 q = abs(p) - hf;
  return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
}
vec2 boxHit(vec3 ro, vec3 rd, vec3 mn, vec3 mx, out vec3 nIn, out vec3 nOut) {
  vec3 inv = 1.0 / rd;
  vec3 t0 = (mn - ro) * inv, t1 = (mx - ro) * inv;
  vec3 tn = min(t0, t1), tf = max(t0, t1);
  float a = max(max(tn.x, tn.y), tn.z), b = min(min(tf.x, tf.y), tf.z);
  nIn = -sign(rd) * step(tn.yzx, tn.xyz) * step(tn.zxy, tn.xyz);
  nOut = sign(rd) * step(tf.xyz, tf.yzx) * step(tf.xyz, tf.zxy);
  return vec2(a, b);
}
vec3 plinthMin() { return vec3(-PLINTH_M, -PLINTH_H, -PLINTH_M); }
vec3 plinthMax() { return vec3(uTank.x + PLINTH_M, 0.0, uTank.z + PLINTH_M); }
// Distance to the nearest opaque thing outside the tank (plinth or floor).
float outsideT(vec3 ro, vec3 rd) {
  float t = 1e9;
  vec3 a, b;
  vec2 tp = boxHit(ro, rd, plinthMin(), plinthMax(), a, b);
  if (tp.x < tp.y && tp.x > 0.0) t = tp.x;
  if (rd.y < 0.0) { float tfl = (-PLINTH_H - ro.y) / rd.y; if (tfl > 0.0) t = min(t, tfl); }
  return t;
}
float floorReflection(vec3 p, vec3 rd) {
  vec3 bounced = reflect(rd, vec3(0.0, 1.0, 0.0));
  vec3 low = plinthMin(), high = plinthMax();
  vec3 center = 0.5 * (low + high), halfSize = 0.5 * (high - low);
  vec2 face = mix(low.xz, high.xz, step(bounced.xz, vec2(0.0)));
  vec2 t = (face - p.xz) / bounced.xz;
  vec3 a = p + bounced * max(t.x, 0.0);
  vec3 b = p + bounced * max(t.y, 0.0);
  vec2 d = vec2(sdRect(a.zy - center.zy, halfSize.zy), sdRect(b.xy - center.xy, halfSize.xy));
  vec2 softness = vec2(0.010) + 0.048 * max(t, 0.0);
  vec2 reflection = step(0.0, t) * (1.0 - smoothstep(-softness, softness, d)) * exp(-4.2 * max(t, 0.0));
  return max(reflection.x, reflection.y);
}
vec3 outsideCaustics(vec2 p) {
  if (!uHasWater) return vec3(0.0);
  vec2 edge = clamp(p, vec2(0.0), uTank.xz);
  vec2 offset = p - edge;
  float distanceOut = length(offset);
  if (distanceOut >= ${num(studio.causticReach)}) return vec3(0.0);
  vec2 projected = clamp((edge - 0.52 * offset + KEY.xz * distanceOut * 0.48) / uTank.xz, 0.0, 1.0);
  vec2 water = poolColumn(projected.x);
  float energy = water.y * smoothstep(0.012, 0.10, water.x);
  float reach = ${num(studio.causticReach)} * (0.37 + 0.39 * smoothstep(0.016, 0.22, water.x));
  if (energy <= 0.0 || distanceOut >= reach) return vec3(0.0);

  // The glow keeps its place towards the front of the sweep, and only the foci go warm.
  // Its folds are the gain measured on the tank floor at the column this point projects to.
  float side = dot(offset / max(distanceOut, 0.0001), -normalize(KEY.xz));
  float falloff = (1.0 - smoothstep(0.055, reach, distanceOut)) * smoothstep(0.021, 0.075, distanceOut);
  float ridges = clamp(0.5 * (convergence(vec2(projected.x, 0.0)) - 1.0), 0.0, 1.49);
  float glow = falloff * (0.05 + 0.95 * smoothstep(-0.02, 0.64, side)) * energy;
  return glow * (${vec(studio.causticTint)} * (0.045 + 0.58 * ridges)
    + vec3(0.56, 0.33, 0.11) * ridges * ridges);
}
// Pure #000000 optical darkroom backdrop (zero pale studio wash or background dither lift).
vec3 studioBackdrop(vec3 base) {
  return base;
}
vec3 shadeOutside(vec3 ro, vec3 rd) {
  vec3 a, b;
  vec2 tp = boxHit(ro, rd, plinthMin(), plinthMax(), a, b);
  if (tp.x < tp.y && tp.x > 0.0) {
    const vec4 side = vec4(${plinth.faceLight.slice(1).map(num).join(', ')});   // front, back, left, right
    float l = a.y > 0.5 ? ${num(plinth.faceLight[0])} : (abs(a.z) > 0.5 ? (a.z > 0.0 ? side.x : side.y) : (a.x < 0.0 ? side.z : side.w));
    vec3 p = ro + rd * tp.x;
    vec3 c = ${vec(plinth.color)} * l;
    vec3 center = 0.5 * (plinthMin() + plinthMax());
    vec3 halfSize = 0.5 * (plinthMax() - plinthMin());
    float bevel = ${num(plinth.bevel)};
    vec3 rounded = sign(p - center) * max(abs(p - center) - halfSize + bevel, 0.0);
    vec3 n = normalize(rounded + a * 1e-5);
    float along = abs(a.z) > 0.5 ? p.x : p.z;
    float height = clamp(1.0 + p.y / PLINTH_H, 0.0, 1.0);
    float pixel = 2.0 * distance(p, uCam) * uTanFov / uRes.y;
    float grain = brushGrain(vec2(p.y, along), pixel);
    vec3 probe = normalize(reflect(rd, n) + 0.63 * (p - center));
    float stripe = probe.x + 0.28 * probe.y;
    float fill = exp(-12.0 * (stripe + 0.37) * (stripe + 0.37));
    float flag = exp(-20.0 * (stripe - 0.18) * (stripe - 0.18));
    c *= 0.58 + 0.28 * height - 0.25 * flag + 0.058 * grain;
    c += env(probe) * (0.21 + 0.37 * schlick(dot(-rd, n), 0.17));
    c += vec3(0.32, 0.29, 0.26) * fill;
    float lip = polishedLine(p.y + 0.003, 0.00090, max(0.00001, 0.62 * pixel));
    c += vec3(0.92, 0.76, 0.62) * lip * (0.41 + 0.59 * fill);
    if (a.y > 0.5) {
      float gap = sdRect(p.xz - 0.5 * uTank.xz, 0.5 * uTank.xz);
      c *= 0.48 + 0.52 * smoothstep(0.0, PLINTH_M, gap);
    } else {
      c *= 0.30 + 0.70 * smoothstep(0.0, 0.18, height);
    }
    return c + (hash((gl_FragCoord.xy + uOrigin)) - 0.5) * 0.014;
  }
  if (rd.y < 0.0) {
    float t = (-PLINTH_H - ro.y) / rd.y;
    if (t > 0.0) {
      vec3 p = ro + rd * t;
      vec2 c = 0.5 * uTank.xz;
      float distC = length(p.xz - c);
      float fade = 1.0 - smoothstep(${num(studio.floorBlendStart)}, ${num(studio.floorBlendEnd)}, distC);
      vec3 col = mix(WALL, FLOORC, fade);
      vec2 extent = c + vec2(PLINTH_M);
      float contact = max(sdRect(p.xz - c, extent), 0.0);
      float offset = max(sdRect(p.xz - c - ${vec(studio.shadowOffset)}, extent), 0.0);
      // The soft shadow from the key is offset, the contact shadow stays under the foot.
      float shadow = ${num(studio.shadowTight)} * exp(-1.7 * contact * ${num(studio.shadowTightFalloff)})
        + ${num(studio.shadowWide)} * exp(-1.4 * offset * ${num(studio.shadowWideFalloff)});
      float reflection = floorReflection(p, rd) * fade;
      col = mix(col, ${vec(plinth.color)} * 0.78, 0.42 * reflection);
      col *= 1.0 - vec3(1.0, 0.95, 0.89) * shadow;
      col *= 1.0 - 0.72 * exp(-240.0 * contact);
      float grain = hash(floor(p.xz * vec2(736.0, 1810.0))) - 0.5;
      float textureFade = (1.0 - smoothstep(0.01, 0.62, contact)) * fade;
      return col * (1.0 + grain * 0.030 * textureFade) + outsideCaustics(p.xz);
    }
  }
  return studioBackdrop(WALL);
}
// Project each extrusion towards the floor along the same key as the water.
// Use the closest point on its projected axis for the penumbra and depth.
float floorShadow(vec2 p) {
  float shadow = 0.0;
  for (int i = 0; i < uObsCount; i++) {
    vec4 axis = uObsA[i];
    vec2 projected = axis.xz - axis.yw * (KEY.x / KEY.y);
    float span = projected.y - projected.x;
    float t = abs(span) > 1e-6 ? clamp((p.x - projected.x) / span, 0.0, 1.0) : 0.5;
    vec2 center = mix(axis.xy, axis.zw, t);
    float travel = max(0.0, dot(center - vec2(p.x, 0), KEY.xy) / dot(KEY.xy, KEY.xy));
    vec3 hit = vec3(p.x, 0.0, p.y) + travel * KEY;
    float gap = max(obsSdf(axis, uObsR[i], hit.xy), max(-hit.z, hit.z - uTank.z));
    float blur = 0.008 + 0.21 * travel;
    shadow = max(shadow, 1.0 - smoothstep(-blur, blur, gap));
  }
  return shadow;
}
vec3 floorColor(vec3 p, vec3 rd) {
  vec2 uv = clamp(p.xz / uTank.xz, 0.0, 1.0);
  float contact = min(min(uv.x, 1.0 - uv.x) * uTank.x, min(uv.y, 1.0 - uv.y) * uTank.z);
  float grain = hash((gl_FragCoord.xy + uOrigin)) - 0.5;
  vec3 c = mix(${vec(tiles.colorB)}, ${vec(tiles.colorA)}, 0.58 + 0.21 * uv.y);
  c *= 0.96 - 0.23 * exp(-160.0 * contact) + 0.017 * grain;
  c += env(reflect(rd, vec3(0, 1, 0))) * 0.24 * schlick(-rd.y, 0.07);
  if (uHasWater) {
    vec2 texel = 1.0 / vec2(textureSize(uWaterLight, 0));
    vec4 water = texture(uWaterLight, uv);
    float neighbours = texture(uWaterLight, uv + vec2(texel.x, 0)).g
      + texture(uWaterLight, uv - vec2(texel.x, 0)).g
      + texture(uWaterLight, uv + vec2(0, texel.y)).g
      + texture(uWaterLight, uv - vec2(0, texel.y)).g;
    float focus = max(water.g - 0.25 * neighbours, 0.0);
    // The folds are the gain of the key under this commit's free surface: 0 under a level pool, below 0 between foci.
    float folds = convergence(vec2(uv.x, 0.0)) - 1.0;
    float posFolds = max(folds, 0.0);
    vec2 column = poolColumn(uv.x);
    float wet = max(0.35 * water.g, column.y * smoothstep(0.006, 0.075, column.x));
    c *= mix(vec3(1.0), vec3(0.72, 0.90, 0.95), wet);
    c *= 1.0 + 0.28 * folds * wet;
    c += ${vec(studio.causticTint)} * (0.72 * focus + 0.14 * water.g + 0.36 * posFolds * wet)
      + vec3(0.44, 0.27, 0.10) * posFolds * posFolds * wet;
  }
  return c * (1.0 - 0.38 * floorShadow(p.xz));
}
vec3 edgeGaps(vec3 p, vec3 n) {
  vec3 hh = 0.5 * uTank;
  return hh - abs(p - hh) + abs(n) * 1e3;
}
float edgeDist(vec3 p, vec3 n) {
  vec3 e = edgeGaps(p, n);
  return min(min(e.x, e.y), e.z);
}
vec3 glassEdge(vec3 p, vec3 n, vec3 rd, float aa, inout vec3 thr) {
  vec3 gaps = edgeGaps(p, n);
  float e = min(min(gaps.x, gaps.y), gaps.z);
  float incidence = abs(dot(rd, n));
  if (e > 2.0 * GLASS_T + aa / max(incidence, 0.10)) return vec3(0.0);

  // The cut face of the glass is visible from above. On the upright faces
  // only the bevel runs across the open mouth, with full panes at the sides.
  vec3 side = e == gaps.x ? vec3(1, 0, 0) : (e == gaps.y ? vec3(0, 1, 0) : vec3(0, 0, 1));
  side *= sign(p - 0.5 * uTank);
  bool mouth = side.y > 0.5;
  float w = ${num(glass.edgeWidth)};
  float slope = dot(rd, side) / max(incidence, 0.10);
  aa = max(1e-6, aa * sqrt(1.0 + slope * slope));
  // Integrate the strip over the projected footprint on the top face.
  bool top = mouth || n.y > 0.5;
  if (top) aa *= 1.65;

  // Intersect the refracted ray with the inner wall. The two polished
  // contours separate on one end of the tank and converge on the other.
  vec3 bent = refract(rd, faceforward(n, rd, n), 1.0 / GLASS_IOR);
  float travel = GLASS_T * dot(bent, side) / max(abs(dot(bent, n)), 0.10);
  float width = mouth ? w : (n.y > 0.5 ? GLASS_T : GLASS_T + travel);
  float band = 1.0 - smoothstep(width - aa, width + aa, e);
  float cut = polishedLine(e - 0.24 * w, 0.24 * w, aa);
  // A small spread of the oblique inner reflection gives a warm/cool fringe.
  vec3 x = vec3(e - width) + vec3(0.025, 0.0, -0.025) * travel;
  vec3 inner = smoothstep(vec3(-aa), vec3(aa), x + 0.29 * w)
             - smoothstep(vec3(-aa), vec3(aa), x - 0.29 * w);
  float core = smoothstep(0.0, w + aa, e) * (1.0 - smoothstep(width - w - aa, width + aa, e));
  float graze = schlick(incidence, ${num(glass.f0)});
  vec3 bevel = normalize(n + side * 0.71);
  vec3 bounce = reflect(rd, bevel);
  vec3 lamp = env(bounce);
  float key = max(dot(bounce, KEY), 0.0);
  float card = dot(p - 0.5 * uTank + 0.46 * rd, cross(n, side));
  float glint = exp(-9.0 * (card + 0.45) * (card + 0.45)) + exp(-19.0 * (card - 0.63) * (card - 0.63));

  // Longer paths through the joint are cooler and absorb more of the backdrop.
  float weight = (mouth ? 0.50 : 0.61) * band + 0.11 * core;
  float chamfer = e / max(0.0002, width);
  float caustic = 0.0;
  if (uHasWater) {
    vec2 pool = poolColumn(p.x / uTank.x);
    float wet = pool.y * (1.0 - smoothstep(-0.01, 0.14, p.y - pool.x * uTank.y));
    caustic = wet * clamp(0.5 * (convergence(p.xy / uTank.xy) - 1.0), 0.0, 1.0);
  }
  thr *= mix(vec3(1.0), ${vec(glass.edgeTint)}, min(1.0, weight));
  vec3 edge = ${vec(glass.edgeColor)} * (0.12 + 0.32 * glint) * core * (0.54 + sqrt(lamp));
  edge += cut * (vec3(0.96, 0.84, 0.70) * (0.09 + 0.63 * key) + 0.36 * lamp);
  edge += inner * (vec3(0.81, 0.94, 1.0) * (0.18 + 0.68 * glint + 0.29 * graze) + 0.40 * lamp);
  float bounceLine = polishedLine(chamfer - 0.34 - 0.19 * card, 0.043, aa / max(0.001, width));
  edge += (0.31 + 0.78 * glint) * vec3(0.47, 0.59, 0.61) * bounceLine;
  edge += ${vec(studio.causticTint)} * (1.35 * caustic) * band;
  // A polished return on the adjacent wall is visible through the seam.
  float detail = 1.0 - smoothstep(0.06, 0.25, aa / max(0.001, width));
  float reflection = 0.5 + 0.5 * detail * sin(10.0 * card + 3.4 * slope + 11.0 * chamfer);
  edge += vec3(0.14, 0.175, 0.19) * core * reflection * reflection;
  if (top) {
    float bevelLight = polishedLine(e - width * 0.77, width * 0.16, aa);
    vec3 polished = mix(vec3(0.09, 0.20, 0.24), vec3(0.18, 0.36, 0.41), glint);
    polished = polished * band + vec3(0.62, 0.72, 0.76) * bevelLight;
    edge = mix(edge, polished, 0.76 * (1.0 - detail));
  }
  return edge;
}
float paneFresnel(vec3 rd, vec3 n) {
  // Both boundaries of the clear pane contribute at ordinary viewing angles.
  float f = schlick(abs(dot(rd, n)), ${num(glass.f0)});
  return 2.0 * f / (1.0 + f);
}
vec3 paneShift(vec3 rd, vec3 n) {
  vec3 r = refract(rd, n, 1.0 / GLASS_IOR);
  vec3 shift = GLASS_T * (r / max(-dot(r, n), 0.08) - rd / max(-dot(rd, n), 0.08));
  return shift * min(1.0, 2.0 * GLASS_T / max(length(shift), 1e-5));
}

/* --- One segment of a ray inside the tank: where it ends and on what --- */`;
}
