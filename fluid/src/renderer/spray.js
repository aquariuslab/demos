import { SprayVolume } from './optics.js';

// Included after the measured impact in the pool shader.
export const SPRAY_GLSL = `
uniform sampler2D uSpray;
uniform vec4 uSprayBounds;
uniform vec4 uSprayBands[${SprayVolume.bandCount}];
const int SPRAY_BANDS = ${SprayVolume.bandCount};
const float BAND_ROWS = ${SprayVolume.bandRows}.0;
const float SPRAY_BODY = ${SprayVolume.bodyThreshold};
const float SLICE_HEIGHT = 1.0 / ${SprayVolume.depth}.0;
const vec3 GRID = vec3(${SprayVolume.width - 1}.0, ${SprayVolume.height / SprayVolume.depth - 1}.0, ${SprayVolume.depth - 1}.0);
const vec3 TEXEL = vec3(1.0 / ${SprayVolume.width}.0, 1.0 / ${SprayVolume.height}.0, 1.0);
const vec3 TILE_MIN = vec3(0.5 * TEXEL.xy, 0.0);
const vec3 TILE_MAX = TILE_MIN + GRID * TEXEL;

// XY are already atlas coordinates in the first tile. On a full traversal
// with one sample per depth slice, each sample needs just one filtered read.
float sprayDensity(vec3 pos, bool onLayers) {
  float slice = onLayers ? round(pos.z) : min(floor(pos.z), GRID.z - 1.0);
  vec2 tc = pos.xy + vec2(0.0, slice * SLICE_HEIGHT);
  float nearValue = textureLod(uSpray, tc, 0.0).r;
  if (onLayers) return nearValue;
  float farValue = textureLod(uSpray, tc + vec2(0.0, SLICE_HEIGHT), 0.0).r;
  return mix(nearValue, farValue, pos.z - slice);
}

// Clamp the gradient stencil to the tile so a vertical offset cannot wrap
// into the next slice. The normal still interpolates between depth layers.
vec3 spraySlope(vec3 pos) {
  vec3 lo = max(TILE_MIN, pos - TEXEL);
  vec3 hi = min(TILE_MAX, pos + TEXEL);
  return vec3(
    sprayDensity(vec3(lo.x, pos.yz), false) - sprayDensity(vec3(hi.x, pos.yz), false),
    sprayDensity(vec3(pos.x, lo.y, pos.z), false) - sprayDensity(vec3(pos.x, hi.y, pos.z), false),
    sprayDensity(vec3(pos.xy, lo.z), false) - sprayDensity(vec3(pos.xy, hi.z), false));
}

// The scene clips each ray to the first solid or the glass. The point pass
// draws isolated drops even where the volume has no visible density.
vec3 sprayColor(vec3 p, vec3 q, vec3 rd, vec3 behind, out float paneDensity) {
  paneDensity = 0.0;
  // Reject whole rays only. Faint neighbours outside the visibility bounds
  // still contribute to the thickness and centre of a visible filament.
  if (uSprayBounds.x > uSprayBounds.z ||
      any(lessThan(max(p.xy, q.xy), uSprayBounds.xy * uTank.xy)) ||
      any(greaterThan(min(p.xy, q.xy), uSprayBounds.zw * uTank.xy))) return behind;

  // The rectangle above is the hull of the pool and the jet. Each band of
  // rows holds the extent of its own visible texels. A ray that meets no band
  // reads none of them, and the march below would leave it under the body.
  vec2 low = min(p.xy, q.xy), high = max(p.xy, q.xy);
  float rows = GRID.y / uTank.y;
  int firstBand = max(int(floor((low.y * rows - 0.5) / BAND_ROWS)), 0);
  int lastBand = min(int(floor((high.y * rows + 1.5) / BAND_ROWS)), SPRAY_BANDS - 1);
  bool met = false;
  for (int k = firstBand; k <= lastBand; ++k) {
    vec4 band = uSprayBands[k];
    if (band.x <= band.z &&
        all(greaterThanEqual(high, band.xy * uTank.xy)) &&
        all(lessThanEqual(low, band.zw * uTank.xy))) {
      met = true;
      break;
    }
  }
  if (!met) return behind;

  // Advance by at most one cell along the longest axis, up to the existing
  // grazing-angle limit. Keep the two clipped endpoints on partial rays.
  vec3 scale = GRID / uTank;
  vec3 firstCell = clamp(p * scale, vec3(0.0), GRID);
  vec3 lastCell = clamp(q * scale, vec3(0.0), GRID);
  vec3 extent = abs(lastCell - firstCell);
  int samples = clamp(int(ceil(max(max(extent.x, extent.y), extent.z))), 2, 32);
  bool onLayers = extent.z > GRID.z - 0.0001 && float(samples) == GRID.z;
  vec3 first = TILE_MIN + firstCell * TEXEL;
  vec3 last = TILE_MIN + lastCell * TEXEL;
  float dt = 1.0 / float(samples);
  // Keep the first measured slice for the inside of the near pane.
  // A drop between the two panes can light the water without wetting this glass.
  float peak = sprayDensity(first, onLayers);
  paneDensity = peak;
  vec3 moments = vec3(max(0.0, peak - 0.085), 0.0, 0.0);
  for (int i = 1; i <= samples; ++i) {
    float t = min(1.0, float(i) * dt);
    float density = sprayDensity(mix(first, last, t), onLayers);
    peak = max(peak, density);
    float weight = max(0.0, density - 0.085);
    moments += weight * vec3(1.0, t, t * t);
  }
  if (peak <= SPRAY_BODY) return behind;

  vec3 span = q - p;
  float centre = clamp(moments.y / moments.x, 0.0, 1.0);
  vec3 middle = p + centre * span;
  vec4 water = textureLod(uWaterLight, middle.xy / uTank.xy, 0.0);
  float thickness = moments.x * dt * length(span);
  float coverage = smoothstep(SPRAY_BODY, 0.42, peak) * smoothstep(0.0, 0.011, thickness);
  if (coverage <= 0.0) return behind;

  float radius = sqrt(max(0.0, moments.z / moments.x - centre * centre));
  float front = max(0.0, centre - radius);
  vec3 hit = p + front * span;
  vec3 slope = spraySlope(mix(first, last, front)) * scale;
  // Keep the normal facing the viewer even for a flat or clipped profile.
  vec3 n = normalize(slope - (max(0.0, dot(rd, slope)) + 0.01) * rd);

  // The projected density retains finer nozzle pulses than the filtered
  // volume. Use their phase to corrugate the surface across the flow.
  float across = n.x + 0.27 * n.z;
  // At the inlet, tiny density changes otherwise sweep a bright stripe
  // across the entire jet. Reduce phase sensitivity only near the contact.
  vec2 contact = (middle.xz - uImpact.xy) / vec2(0.082, 0.060);
  float impact = uImpact.z * exp(-dot(contact, contact))
               * (1.0 - smoothstep(0.018, 0.14, abs(middle.y - textureLod(uWaterLight, vec2(middle.x / uTank.x, 0.0), 0.0).b * uTank.y)));
  float phase = mix(7.0, 3.0, impact) * (water.r - 0.7) + 4.9 + 13.0 * hit.y;
  const vec2 frequency = vec2(10.0, 19.0);
  vec2 angle = frequency * across + vec2(phase, 1.71 * phase + 4.0 * peak);
  float pixel = 2.0 * distance(hit, uCam) * uTanFov / uRes.y;
  float fine = 1.0 - smoothstep(0.0014, 0.0038, pixel);
  vec2 strength = vec2(0.13, 0.065 * fine) * (1.0 - 0.55 * impact);
  vec2 folds = sin(angle);
  float turn = dot(strength, folds);
  // Where adjacent facets turn toward the same direction, a narrow image
  // of the light forms. Fade the finer ridges below the pixel footprint.
  float spread = 1.0 + (n.z - 0.27 * n.x) * dot(strength * frequency, cos(angle));
  float focus = (1.0 - smoothstep(0.04, 0.45, abs(spread))) * (0.5 + 0.5 * fine);
  vec3 ripple = vec3(turn * n.z, 0.0, -turn * n.x);
  n = normalize(n + ripple - dot(rd, ripple) * rd);

  // Approximate a locally round filament: the back interface bends the ray
  // again by the entry angle. The resulting direction samples the studio.
  float facing = max(dot(-rd, n), 0.0);
  float fresnel = schlick(facing, 0.0204);
  vec3 bent = refract(rd, n, 1.0 / 1.333);
  vec3 through = reflect(-rd, bent);
  vec3 reflected = env(reflect(rd, n));
  vec3 refracted = env(through);
  float bend = 1.0 - dot(through, rd);
  vec3 transmitted = mix(behind, refracted, 0.32 + 0.42 * smoothstep(0.0, 0.68, bend));
  transmitted *= exp(-vec3(3.2, 1.15, 0.47) * thickness);
  vec3 jet = mix(transmitted, reflected, 2.0 * fresnel / (1.0 + fresnel));
  // Preserve the bright softbox images between transparent folds.
  vec3 glint = max(reflected - 0.75, 0.0) + 0.54 * max(refracted - 0.80, 0.0);
  float highlight = n.x + 0.33 * n.z - 0.19 * n.y;
  float key = exp(-60.0 * (highlight - 0.63) * (highlight - 0.63));
  float fill = exp(-57.0 * (highlight + 0.26) * (highlight + 0.26));
  glint += vec3(0.99, 0.97, 0.94) * (0.67 * key + 0.33 * fill);
  glint += min(transmitted, vec3(0.75)) * (0.85 * focus);
  jet += glint * (0.76 - 0.27 * impact);

  // Thickness comes from occupied samples along this ray. Never fill from
  // a detached crest down to the floor, or draw a ring over an air gap.
  float bulk = smoothstep(0.007, 0.042, thickness);
  float top = clamp(n.y * 1.35, 0.0, 1.0);
  vec3 liquid = behind * exp(-vec3(10.0, 4.1, 2.8) * thickness);
  liquid += vec3(0.07, 0.53, 0.62) * (1.0 - exp(-8.0 * thickness));
  // Light in the body is the gain of the key where this ray's water is centred.
  liquid += vec3(0.37, 0.41, 0.41) * (0.17 * (convergence(middle.xy / uTank.xy) - 1.0) * bulk);
  liquid = mix(liquid, reflected, 0.12 + 0.27 * top) + glint * (0.045 + 0.28 * top);
  return mix(behind, mix(mix(transmitted, jet, 0.50), liquid, bulk), coverage * 0.84);
}
`;
