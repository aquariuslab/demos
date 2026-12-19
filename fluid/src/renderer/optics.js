import { KeyConvergence } from './convergence.js';
import { DERIVED_PARTICLES } from '../protocol.js';

// RG is the particle / projected light density. BA carries the normalized height
// and confidence of a pool supported from below, repeated along each column.
// The same allocation is reused even when the visible population changes.
const WIDTH = 160;
const HEIGHT = 96;
const DEPTH = 8;
const CHANNELS = 4;

function splat(field, x, y, channel, weight) {
  if (x < 0 || y < 0 || x > 1 || y > 1) {
    return;
  }
  const u = x * (WIDTH - 1);
  const v = y * (HEIGHT - 1);
  const a = Math.min(Math.floor(u), WIDTH - 2);
  const b = Math.min(Math.floor(v), HEIGHT - 2);
  const fx = u - a;
  const fy = v - b;
  const i = CHANNELS * (b * WIDTH + a) + channel;
  const row = WIDTH * CHANNELS;
  field[i] += weight * (1 - fx) * (1 - fy);
  field[i + CHANNELS] += weight * fx * (1 - fy);
  field[i + row] += weight * (1 - fx) * fy;
  field[i + row + CHANNELS] += weight * fx * fy;
}

// Walk wet runs upwards from the floor. A gap of two rows breaks vertical
// support. Join a wet run over a submerged solid only between supported
// sides or against a wall, so a slanting jet cannot climb its own trail.
function poolHeights(field, heights, support, mass, obstacles, dx, dy) {
  // A solid crossing the surface splits a wet row into two runs. Give each
  // side the same boundary condition as the tank wall, without connecting
  // the pools through the solid. The density filter spans two cells per side.
  const atSolid = (x, y) => obstacles?.count && obstacles.hit(x * dx, y * dy, 2 * dx) >= 0;
  heights.fill(-1);
  support.fill(0);
  let top = -1;
  for (let y = 0; y < HEIGHT && y <= top + 2; y++) {
    let start = 0;
    let left = -1, right = -1;
    for (let x = 0; x <= WIDTH; x++) {
      if (x < WIDTH) {
        // Keep five samples even at the walls. A single falling filament
        // splats into at most two columns and must not lift the pool.
        const first = Math.max(0, Math.min(x - 2, WIDTH - 5));
        let sum = 0, wet = 0;
        for (let i = first; i < first + 5; i++) {
          const density = field[(y * WIDTH + i) * CHANNELS];
          sum += density;
          if (density > 0.05) wet++;
        }
        if (sum >= 2.5 && wet >= 3) {
          mass[x] = sum;
          if (y <= heights[x] + 2) {
            if (left < 0) left = start === 0 ? 0 : x;
            right = x;
          }
          continue;
        }
      }
      if (left >= 0) {
        if (left > start && atSolid(start, y)) left = start;
        if (x === WIDTH || (right < x - 1 && atSolid(x - 1, y))) right = x - 1;
        for (let i = left; i <= right; i++) {
          heights[i] = y;
          support[i] += mass[i];
        }
        top = y;
        left = -1;
      }
      start = x + 1;
    }
  }
  for (let x = 0; x < WIDTH; x++) {
    if (support[x] < 7) heights[x] = 0;
  }

  // The top of a solid can break a thin film into disconnected samples.
  // Estimate the waterline across its hidden interior only where both
  // sides have reached the same row. Never use a solid as a source of water.
  if (!obstacles?.count) return;
  for (let y = 1; y <= top; y++) {
    let start = 0;
    for (let x = 0; x < WIDTH; x++) {
      if (heights[x] < y) continue;
      if (start > 0 && start < x) {
        let i = start;
        while (i < x && atSolid(i, y)) i++;
        if (i === x) heights.fill(y, start, x);
      }
      start = x + 1;
    }
  }
}

// Look for a column of spray feeding the surface, then use the actual
// low drops to locate its contact in depth. A crest alone must not trigger
// the inlet highlight, nor should a falling cluster that has yet to reach the pool.
const CONTACT_RADIUS = 12;
function locateImpact(impact, bands, feeders, rows, pixels, positions, count, tank) {
  impact.fill(0);
  feeders.fill(0);
  let peak = 0;
  let column = 0;
  for (let x = 0; x < WIDTH; x++) {
    const level = pixels[x * CHANNELS + 2];
    if (!level) continue;
    const surface = Math.round(level * (HEIGHT - 1) / 255);
    let feeder = 0;
    for (let y = surface + 8; y <= surface + 16 && y < HEIGHT; y++) {
      feeder += rows[y * WIDTH + x];
    }
    feeders[x] = feeder;
    if (feeder > peak) {
      peak = feeder;
      column = x;
    }
  }
  if (peak < 1) return;

  // A single highlight cannot represent two distant impacts. Fade it when
  // a competing stream is within a quarter of the strongest feeder.
  let rival = 0;
  for (let x = 0; x < WIDTH; x++) {
    if (Math.abs(x - column) >= CONTACT_RADIUS) rival = Math.max(rival, feeders[x]);
  }
  const dominance = Math.min(1, Math.max(0, 4 * (peak - rival) / peak));

  // Match each low group to a feeder in the same or a neighbouring depth
  // slice. Two disjoint jets can overlap in the projected texture.
  bands.fill(0);
  for (let j=0; j<count*3; j+=3) {
    const x = positions[j], y = positions[j + 1], z = positions[j + 2];
    const u = x / tank[0] * (WIDTH - 1);
    const distance = Math.abs(u - column);
    if (!(distance < CONTACT_RADIUS && u >= 0 && u <= WIDTH - 1 && z >= 0 && z <= tank[2])) continue;
    const level = pixels[Math.round(u) * CHANNELS + 2];
    const gap = (y / tank[1] - level / 255) * (HEIGHT - 1);
    if (!level) continue;
    const weight = 1 - distance / CONTACT_RADIUS;
    const k = Math.round(z / tank[2] * (DEPTH - 1));
    if (gap >= 7.5 && gap < 16.5) {
      bands[k] += weight;
    } else if (gap > 1.5 && gap < 6.5) {
      bands[DEPTH + k] += weight;
      bands[2 * DEPTH + k] += weight * x;
      bands[3 * DEPTH + k] += weight * z;
    }
  }
  let total = 0, cx = 0, cz = 0;
  for (let k = 0; k < DEPTH; k++) {
    const feed = bands[k] + (k > 0 ? bands[k - 1] : 0) + (k + 1 < DEPTH ? bands[k + 1] : 0);
    if (feed < 1) continue;
    total += bands[DEPTH + k];
    cx += bands[2 * DEPTH + k];
    cz += bands[3 * DEPTH + k];
  }
  if (total < 3) return;
  impact[0] = cx / total;
  impact[1] = cz / total;
  impact[2] = dominance * Math.min(1, peak / 2.5, total / 12);
}

export class WaterLightMap {
  static width = WIDTH;
  static height = HEIGHT;
  maxLevel = 0;
  // Contact x, z in metres and optical strength, reset for each frame.
  impact = new Float32Array(3);
  #feeders = new Float32Array(WIDTH);
  #bands = new Float32Array(4 * DEPTH);
  #rows = new Float32Array(WIDTH * HEIGHT);
  #heights = new Float32Array(WIDTH);
  #support = new Float32Array(WIDTH);
  #rowMass = new Float32Array(WIDTH);
  #energy = new Float32Array(WIDTH * HEIGHT * CHANNELS);
  #pixels = new Uint8Array(WIDTH * HEIGHT * CHANNELS);
  #admitted = new Uint8Array(WIDTH * HEIGHT * CHANNELS);
  #cur32 = new Uint32Array(this.#pixels.buffer);
  #prev32 = new Uint32Array(this.#admitted.buffer);
  #key = new KeyConvergence(this.#energy, this.#rows);
  dirtyBoxes = new Int16Array(4 * 4);
  dirtyCount = 0;

  invalidateTexture() {
    this.#admitted.fill(0);
    this.#step = null;
  }

  // Consume once, after spray has read the unpacked column heights.
  // The same 4 bytes carry density, shadow, column data and gain.
  resolve(tank, light, obstacles, capacity) {
    const pixels = this.#pixels;
    const gain = this.#key.update(this.#energy, tank, light, obstacles, capacity);
    for (let i = pixels.length - WIDTH * 4; i < pixels.length; i += 4) pixels[i + 2] = pixels[i + 3];
    for (let i = 0; i < gain.length; i++) pixels[4 * i + 3] = gain[i];

    // Layer-2 4-band dirty rectangle diff against the GPU shadow buffer.
    const cur32 = this.#cur32;
    const prev32 = this.#prev32;
    const boxes = this.#dirtyDiff(cur32, prev32);
    this.dirtyCount = boxes;
    return pixels;
  }

  #dirtyDiff(cur32, prev32) {
    const boxes = this.dirtyBoxes;
    let count = 0;
    const bandH = HEIGHT >> 2;
    for (let b = 0; b < 4; b++) {
      const yStart = b * bandH;
      const yEnd = b === 3 ? HEIGHT : yStart + bandH;
      let x0 = WIDTH, y0 = HEIGHT, x1 = -1, y1 = -1;
      for (let y = yStart; y < yEnd; y++) {
        const rowBase = y * WIDTH;
        for (let x = 0; x < WIDTH; x++) {
          const idx = rowBase + x;
          const v = cur32[idx];
          if (v !== prev32[idx]) {
            prev32[idx] = v;
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
          }
        }
      }
      if (x1 >= x0) {
        const o = count * 4;
        boxes[o] = x0;
        boxes[o + 1] = y0;
        boxes[o + 2] = x1 - x0 + 1;
        boxes[o + 3] = y1 - y0 + 1;
        count++;
      }
    }
    return count;
  }

  #step = null;
  #epoch = null;

  matches(step, epoch) {
    return this.#step !== null && this.#step === step && this.#epoch === epoch;
  }

  resetSurface() {
    this.#step = null;
  }

  // The optical field is a function of this committed state alone.
  // The pair only identifies a repeated read on the same camera turn.
  admit(step,epoch) {
    this.#step=step;
    this.#epoch=epoch;
  }

  update(positions, count, tank, light, obstacles) {
    const field = this.#energy;
    field.fill(0);
    const keyX = light[0] / light[1];
    const keyZ = light[2] / light[1];
    const invW = 1 / tank[0], invH = 1 / tank[1], invD = 1 / tank[2];
    // One equal contribution per physical parcel, including the tail.
    for (let index=0; index<count*3; index+=3) {
      const x = positions[index], y = positions[index + 1], z = positions[index + 2];
      if (!Number.isFinite(x) || !Number.isFinite(y) || !Number.isFinite(z)) {
        continue;
      }
      splat(field, x * invW, y * invH, 0, 1);
      const energy = 1 / (1 + 8 * y * y);
      splat(field, (x - keyX * y) * invW, (z - keyZ * y) * invD, 1, energy);
    }
    const pixels = this.#pixels;
    this.maxLevel = 0;
    // A separable tent kernel over the airborne drops gives a soft stream
    // envelope. Keep the unfiltered counts for the pool continuity test.
    for (let row = 0; row < WIDTH * HEIGHT; row += WIDTH) {
      for (let x = 0; x < WIDTH; x++) {
        const i = row + x;
        let sum = field[i * CHANNELS] * 3;
        for (let j = 1; j <= 2; j++) {
          if (x >= j) sum += field[(i - j) * CHANNELS] * (3 - j);
          if (x + j < WIDTH) sum += field[(i + j) * CHANNELS] * (3 - j);
        }
        this.#rows[i] = sum / 9;
      }
    }
    const dx = tank[0] / (WIDTH - 1);
    const dy = tank[1] / (HEIGHT - 1);
    poolHeights(field, this.#heights, this.#support, this.#rowMass, obstacles, dx, dy);
    for (let x = 0; x < WIDTH; x++) {
      let height = 0;
      let weight = 0;
      for (let j = Math.max(0, x - 4); j <= Math.min(WIDTH - 1, x + 4); j++) {
        const w = 5 - Math.abs(j - x);
        height += this.#heights[j] * w;
        weight += w;
      }
      const level = Math.round(255 * height / (weight * (HEIGHT - 1)));
      this.maxLevel = Math.max(this.maxLevel, level / 255);
      const coverage = Math.min(255, level * 70);
      for (let i = x * CHANNELS; i < pixels.length; i += WIDTH * CHANNELS) {
        const cell = i / CHANNELS;
        let density = this.#rows[cell] * 4;
        for (let j = 1; j <= 3; j++) {
          const offset = j * WIDTH;
          if (cell >= offset) density += this.#rows[cell - offset] * (4 - j);
          if (cell + offset < this.#rows.length) density += this.#rows[cell + offset] * (4 - j);
        }
        density /= 16;
        pixels[i] = Math.round(255 * density / (density + 0.65));
        pixels[i + 1] = Math.round(255 * field[i + 1] / (field[i + 1] + 0.65));
        pixels[i + 2] = level;
        pixels[i + 3] = coverage;
      }
    }
    locateImpact(this.impact, this.#bands, this.#feeders, this.#rows, pixels, positions, count, tank);
    return pixels;
  }
}

// Eight depth slices stored as a single 2D strip. Linear filtering within a
// slice and interpolation between slices reconstruct a continuous density.
// Both submerged and airborne samples contribute. A filtered empty gap stays dry.
const SLICE = WIDTH * HEIGHT;
const CELLS = SLICE * DEPTH;

// The atlas as rows: DEPTH slices of HEIGHT rows, WIDTH cells each.
const ROWS = HEIGHT * DEPTH;
// The face in bands of rows. Each band declares the extent of its own
// visible texels to the scene, so a ray through air reads none of them.
const BAND_ROWS = 12;
const BANDS = HEIGHT / BAND_ROWS;

// One extent per row: every cell that may differ from zero lies in lo..hi.
// An empty row holds lo > hi. Outside its extents an area holds +0, the
// value each filter below gives a cell whose neighbours are all zero.
function vacate(table) {
  for (let r = 0; r < ROWS; r++) {
    table[2 * r] = WIDTH;
    table[2 * r + 1] = -1;
  }
  return table;
}

function extents() {
  return vacate(new Int16Array(2 * ROWS));
}

function emptyBands(bands) {
  for (let k = 0; k < bands.length; k += 4) {
    bands[k] = bands[k + 1] = 1;
    bands[k + 2] = bands[k + 3] = 0;
  }
  return bands;
}

// The deposits of one commit, read from both ends of each row.
function measure(field, table) {
  for (let r = 0, base = 0; r < ROWS; r++, base += WIDTH) {
    let lo = 0, hi = WIDTH - 1;
    while (lo < WIDTH && field[base + lo] === 0) lo++;
    if (lo === WIDTH) hi = -1;
    else while (field[base + hi] === 0) hi--;
    table[2 * r] = lo;
    table[2 * r + 1] = hi;
  }
}

// Before a row takes a new extent, clear what its last occupant left outside it.
function retire(output, base, table, r, lo, hi) {
  const a = table[2 * r], b = table[2 * r + 1];
  for (let x = a; x <= b && x < lo; x++) output[base + x] = 0;
  for (let x = Math.max(a, hi + 1); x <= b; x++) output[base + x] = 0;
  table[2 * r] = lo;
  table[2 * r + 1] = hi;
}

// Separable 1-2-1 kernel. Clamp at the edge of each axis, never across slices.
// Each pass returns the number of cells it wrote.
function blurAcross(input, from, output, to) {
  let cells = 0;
  for (let r = 0, base = 0; r < ROWS; r++, base += WIDTH) {
    let lo = from[2 * r], hi = from[2 * r + 1];
    if (lo <= hi) {
      if (lo > 0) lo--;
      if (hi < WIDTH - 1) hi++;
      cells += hi - lo + 1;
    }
    retire(output, base, to, r, lo, hi);
    for (let x = lo; x <= hi; x++) {
      const i = base + x;
      output[i] = (input[x ? i - 1 : i] + 2 * input[i] + input[x < WIDTH - 1 ? i + 1 : i]) * 0.25;
    }
  }
  return cells;
}

// The same kernel between neighbouring rows: step 1 inside a slice, step
// HEIGHT between slices. The edge of an axis repeats its own row.
function blurRows(input, from, output, to, step) {
  let cells = 0;
  for (let r = 0, base = 0; r < ROWS; r++, base += WIDTH) {
    const at = step === 1 ? r % HEIGHT : r;
    const span = step === 1 ? HEIGHT : ROWS;
    const back = at < step ? 0 : step;
    const ahead = at + step < span ? step : 0;
    let lo = from[2 * r], hi = from[2 * r + 1];
    if (back) {
      lo = Math.min(lo, from[2 * (r - back)]);
      hi = Math.max(hi, from[2 * (r - back) + 1]);
    }
    if (ahead) {
      lo = Math.min(lo, from[2 * (r + ahead)]);
      hi = Math.max(hi, from[2 * (r + ahead) + 1]);
    }
    retire(output, base, to, r, lo, hi);
    if (lo > hi) continue;
    cells += hi - lo + 1;
    const before = back * WIDTH, after = ahead * WIDTH;
    for (let i = base + lo, end = base + hi; i <= end; i++) {
      output[i] = (input[i - before] + 2 * input[i] + input[i + after]) * 0.25;
    }
  }
  return cells;
}

// The nozzle produces a pulse every few rows. Integrate along the fall
// before thresholding, so individual pulses don't acquire spherical shells.
const HALF_WINDOW = 4;
// Read a single column down to the last wet cell the beam reaches.
// Retain the first pass as floats. The second pass can deposit straight
// back in the column once the last input to the first pass has been read.
function smoothFall(field, fall, mix, column, low, top) {
  const reach = Math.min(HEIGHT - 1, top + HALF_WINDOW);
  let sum = 0;
  for (let y = -HALF_WINDOW; y <= reach; y++) {
    const first = y - HALF_WINDOW - 1;
    const last = y + HALF_WINDOW;
    if (last < HEIGHT) sum += field[column + last * WIDTH];
    if (first >= 0) sum -= field[column + first * WIDTH];
    if (y >= 0) fall[y] = sum / (2 * HALF_WINDOW + 1);
  }
  sum = 0;
  for (let y = -HALF_WINDOW; y <= top; y++) {
    const first = y - HALF_WINDOW - 1;
    const last = y + HALF_WINDOW;
    if (last < HEIGHT) sum += fall[last];
    if (first >= 0) sum -= fall[first];
    if (y < low) continue;
    const i = column + y * WIDTH;
    if (field[i] > 0) {
      const jet = Math.fround(sum / (2 * HALF_WINDOW + 1));
      field[i] += mix[y] * (1.65 * jet - field[i]);
    }
  }
}

// The depth pitch is about twice the XY pitch. Sum the local 5 x 5 x 3
// neighbourhood with zero padding, so a wall cannot multiply a lone drop.
// Reuse the column released by the jet. Each column becomes its own sum.
function sparseVolume(field, rows, column, capacity) {
  const radius = 2;
  for (let row = 0; row < CELLS; row += WIDTH) {
    let sum = 0;
    for (let x = -radius; x < WIDTH; x++) {
      if (x + radius < WIDTH) sum += field[row + x + radius];
      if (x > radius) sum -= field[row + x - radius - 1];
      if (x >= 0) rows[row + x] = sum;
    }
  }
  for (let z = 0; z < CELLS; z += SLICE) {
    for (let x = z; x < z + WIDTH; x++) {
      let sum = 0;
      for (let y = -radius; y < HEIGHT; y++) {
        const next = y + radius;
        if (next < HEIGHT) {
          column[next] = rows[x + next * WIDTH];
          sum += column[next];
        }
        if (y > radius) sum -= column[y - radius - 1];
        if (y >= 0) rows[x + y * WIDTH] = sum;
      }
    }
  }

  // Compensate for the lower physical capacity, independent of how many
  // particles have left the nozzle. Limit the estimate by the original
  // density so it fades at measured edges and cannot fill an air gap.
  // The optical gain of 1.5 keeps the thin falling stream readable after
  // averaging. This changes only the opacity of the sparse reconstruction.
  const scale = 1.5 * DERIVED_PARTICLES / capacity;
  const cells = (2 * radius + 1) ** 2 * 3;
  // Read the other side of each depth face before giving the current
  // cell to the result. Only the previous sum survives into the next cell.
  for (let j = 0; j < SLICE; j++) {
    let previous = 0;
    for (let i = j; i < CELLS; i += SLICE) {
      const here = rows[i];
      const sum = here + previous + (i + SLICE < CELLS ? rows[i + SLICE] : 0);
      previous = here;
      rows[i] = field[i];
      if (field[i] === 0 || sum <= 1) continue;
      const support = Math.min(1, sum - 1);
      const estimate = scale * Math.min(field[i], sum / cells);
      rows[i] += support * Math.max(0, estimate - field[i]);
    }
  }
}

export class SprayVolume {
  // The fragment shader uses the same visibility thresholds on the filtered atlas.
  static bodyThreshold = 0.195;
  static depth = DEPTH;
  static width = WIDTH;
  static height = HEIGHT * DEPTH;
  static bandRows = BAND_ROWS;
  static bandCount = BANDS;
  #density = new Float32Array(CELLS);
  #scratch = new Float32Array(CELLS);
  // Where the two work areas and the bytes may differ from zero.
  #held = extents();
  #spare = extents();
  #shown = extents();
  // For the long filter: the first row of each column the mix can read, the
  // last such row of each column in each slice and over the slices, and one
  // column of the first pass.
  #from = new Uint8Array(WIDTH);
  #tops = new Int8Array(DEPTH * WIDTH);
  #reach = new Int8Array(WIDTH);
  #fall = new Float32Array(HEIGHT);
  #mix = new Float64Array(HEIGHT);
  #edges = new Int16Array(4 * BANDS);
  hasAirborne = false;
  pixels = new Uint8Array(CELLS);
  #admitted = new Uint8Array(CELLS);
  #cur32 = new Uint32Array(this.pixels.buffer);
  #prev32 = new Uint32Array(this.#admitted.buffer);
  #oldShown = extents();
  dirtyBoxes = new Int16Array(DEPTH * 4);
  dirtyCount = 0;
  // Normalized XY bounds of the filtered region, empty when min exceeds max.
  bounds = new Float32Array(4);
  // The same bounds for each band of rows, the floor band first.
  bands = emptyBands(new Float32Array(4 * BANDS));
  // Cell steps of the last update: the six blurs, the fall filter, the bytes.
  work = { filtered: 0, fallen: 0, written: 0 };

  invalidateTexture() {
    this.#admitted.fill(0);
  }

  #diffSlices(oldShown, curShown) {
    const cur32 = this.#cur32;
    const prev32 = this.#prev32;
    const boxes = this.dirtyBoxes;
    const wordsPerRow = WIDTH >> 2;
    let count = 0;
    for (let z = 0; z < DEPTH; z++) {
      const rStart = z * HEIGHT;
      const rEnd = rStart + HEIGHT;
      let wx0 = wordsPerRow, ry0 = ROWS, wx1 = -1, ry1 = -1;
      for (let r = rStart; r < rEnd; r++) {
        const oLo = oldShown[2 * r], oHi = oldShown[2 * r + 1];
        const nLo = curShown[2 * r], nHi = curShown[2 * r + 1];
        const hasOld = oLo <= oHi;
        const hasNew = nLo <= nHi;
        if (!hasOld && !hasNew) continue;
        const loByte = hasOld && hasNew ? Math.min(oLo, nLo) : (hasOld ? oLo : nLo);
        const hiByte = hasOld && hasNew ? Math.max(oHi, nHi) : (hasOld ? oHi : nHi);
        const wLo = Math.max(0, loByte >> 2);
        const wHi = Math.min(wordsPerRow - 1, hiByte >> 2);
        const rowWordBase = r * wordsPerRow;
        for (let w = wLo; w <= wHi; w++) {
          const idx = rowWordBase + w;
          const v = cur32[idx];
          if (v !== prev32[idx]) {
            prev32[idx] = v;
            if (w < wx0) wx0 = w;
            if (w > wx1) wx1 = w;
            if (r < ry0) ry0 = r;
            if (r > ry1) ry1 = r;
          }
        }
      }
      if (wx1 >= wx0) {
        const o = count * 4;
        boxes[o] = wx0 * 4;
        boxes[o + 1] = ry0;
        boxes[o + 2] = (wx1 - wx0 + 1) * 4;
        boxes[o + 3] = ry1 - ry0 + 1;
        count++;
      }
    }
    this.dirtyCount = count;
  }

  update(positions, count, tank, pool, impactStrength = 0, impactX = 0, capacity = DERIVED_PARTICLES) {
    const field = this.#density;
    const tmp = this.#scratch;
    const held = this.#held;
    const spare = this.#spare;
    const work = this.work;
    work.filtered = work.fallen = work.written = 0;
    field.fill(0);
    this.hasAirborne = false;
    for (let j = 0; j < count * 3; j += 3) {
      const x = positions[j] / tank[0] * (WIDTH - 1);
      const y = positions[j + 1] / tank[1] * (HEIGHT - 1);
      const z = positions[j + 2] / tank[2] * (DEPTH - 1);
      if (!(x >= 0 && x <= WIDTH - 1 && y >= 0 && y <= HEIGHT - 1 && z >= 0 && z <= DEPTH - 1)) continue;
      const a = Math.min(Math.floor(x), WIDTH - 2);
      const b = Math.min(Math.floor(y), HEIGHT - 2);
      const c = Math.min(Math.floor(z), DEPTH - 2);
      const fx = x - a, fy = y - b, fz = z - c;
      for (let k = 0; k < 2; k++) {
        const i = (c + k) * SLICE + b * WIDTH + a;
        const w = k ? fz : 1 - fz;
        field[i] += (1 - fx) * (1 - fy) * w;
        field[i + 1] += fx * (1 - fy) * w;
        field[i + WIDTH] += (1 - fx) * fy * w;
        field[i + WIDTH + 1] += fx * fy * w;
      }
    }
    const bounds = this.bounds;
    bounds[0] = bounds[1] = 1;
    bounds[2] = bounds[3] = 0;
    const bands = emptyBands(this.bands);
    this.#oldShown.set(this.#shown);
    if (!count) {
      this.pixels.fill(0);
      vacate(this.#shown);
      this.#diffSlices(this.#oldShown, this.#shown);
      return;
    }
    // Every pass below writes inside the extents of its input, grown by the
    // reach of its kernel. A cell outside them is the zero it would compute.
    measure(field, held);
    work.filtered += blurAcross(field, held, tmp, spare);
    work.filtered += blurRows(tmp, spare, field, held, 1);
    work.filtered += blurRows(field, held, tmp, spare, 1);

    // Keep the long filter on the incoming jet. Applying it to the whole
    // volume would stretch lifted droplets down into the pool.
    if (impactStrength > 0) {
      // The mix below reads the long filter only in rows where its weight is
      // above zero and only in cells that hold water. `from` is the first such
      // row of a column, found with the expressions of the mix itself.
      const from = this.#from;
      let lowest = HEIGHT;
      for (let x = 0; x < WIDTH; x++) {
        const offset = Math.abs(x * tank[0] / (WIDTH - 1) - impactX);
        const surface = pool[x * CHANNELS + 2] * (HEIGHT - 1) / 255;
        let y = Math.floor(surface) + 5;
        for (; y < HEIGHT; y++) {
          const height = (y - surface) * tank[1] / (HEIGHT - 1);
          const weight = Math.min(1, (0.13 + 0.45 * height - offset) / 0.06);
          if (!(weight <= 0)) break;
        }
        from[x] = Math.min(y, HEIGHT);
        if (y < lowest) lowest = y;
      }
      // The extents of the scratch area say where water can stand. For each
      // slice and column `tops` keeps the last row the mix can read there, and
      // `reach` the last over the slices. A column with none is not filtered.
      const tops = this.#tops.fill(-1);
      const reach = this.#reach.fill(-1);
      for (let z = 0; z < DEPTH; z++) {
        for (let y = lowest; y < HEIGHT; y++) {
          const r = z * HEIGHT + y;
          for (let x = spare[2 * r], hi = spare[2 * r + 1]; x <= hi; x++) {
            if (y < from[x]) continue;
            tops[z * WIDTH + x] = y;
            if (y > reach[x]) reach[x] = y;
          }
        }
      }
      const strength = Math.min(1, impactStrength * 2);
      const mix = this.#mix;
      for (let x = 0; x < WIDTH; x++) {
        if (reach[x] < 0) continue;
        const offset = Math.abs(x * tank[0] / (WIDTH - 1) - impactX);
        const surface = pool[x * CHANNELS + 2] * (HEIGHT - 1) / 255;
        for (let y = from[x]; y <= reach[x]; y++) {
          const height = (y - surface) * tank[1] / (HEIGHT - 1);
          const weight = Math.min(1, (0.13 + 0.45 * height - offset) / 0.06);
          mix[y] = strength * weight * Math.min(1, (y - surface - 4) / 8);
        }
        for (let z = 0; z < DEPTH; z++) {
          const top = tops[z * WIDTH + x];
          if (top < 0) continue;
          smoothFall(tmp, this.#fall, mix, z * SLICE + x, from[x], top);
          work.fallen += Math.min(HEIGHT - 1, top + HALF_WINDOW) + top + 2 * HALF_WINDOW + 2;
        }
      }
    }
    work.filtered += blurAcross(tmp, spare, field, held);
    work.filtered += blurAcross(field, held, tmp, spare);
    work.filtered += blurRows(tmp, spare, field, held, HEIGHT);

    const sparse = capacity > 0 && capacity < DERIVED_PARTICLES;
    if (sparse) {
      sparseVolume(field, tmp, this.#fall, capacity);
      // It rewrites the whole scratch area and adds only where the density stands.
      spare.set(held);
    }
    const visible = sparse ? tmp : field;

    // One isolated point can be far from the stream. Bound only the texels
    // bright enough to contribute after filtering, while keeping the full
    // atlas for density, normal and thickness samples along a visible ray.
    const threshold = 255 * SprayVolume.bodyThreshold;
    const densityScale = 120;
    const pixels = this.pixels;
    const shown = this.#shown;
    const edges = this.#edges;
    for (let k = 0; k < edges.length; k += 4) {
      edges[k] = WIDTH;
      edges[k + 1] = HEIGHT;
      edges[k + 2] = edges[k + 3] = -1;
    }
    let left = WIDTH, bottom = HEIGHT, right = -1, top = -1;
    for (let r = 0, base = 0; r < ROWS; r++, base += WIDTH) {
      const lo = held[2 * r], hi = held[2 * r + 1];
      retire(pixels, base, shown, r, lo, hi);
      if (lo > hi) continue;
      work.written += hi - lo + 1;
      const y = r % HEIGHT;
      const band = 4 * Math.floor(y / BAND_ROWS);
      for (let x = lo; x <= hi; x++) {
        const i = base + x;
        const value = Math.min(255, Math.round(visible[i] * densityScale));
        pixels[i] = value;
        if (value <= threshold) continue;
        // Extra optical weight must not prolong the measured inlet.
        if (y > pool[CHANNELS * x + 2] * (HEIGHT - 1) / 255 + 6 &&
            (!sparse || Math.round(field[i] * densityScale) > threshold)) this.hasAirborne = true;
        left = Math.min(left, x);
        right = Math.max(right, x);
        bottom = Math.min(bottom, y);
        top = Math.max(top, y);
        if (x < edges[band]) edges[band] = x;
        if (y < edges[band + 1]) edges[band + 1] = y;
        if (x > edges[band + 2]) edges[band + 2] = x;
        if (y > edges[band + 3]) edges[band + 3] = y;
      }
    }
    this.#diffSlices(this.#oldShown, shown);
    if (right < 0) return;
    // A linear lookup can see a texel up to one grid interval away.
    bounds[0] = (left - 1) / (WIDTH - 1);
    bounds[1] = (bottom - 1) / (HEIGHT - 1);
    bounds[2] = (right + 1) / (WIDTH - 1);
    bounds[3] = (top + 1) / (HEIGHT - 1);
    for (let k = 0; k < edges.length; k += 4) {
      if (edges[k + 2] < 0) continue;
      bands[k] = (edges[k] - 1) / (WIDTH - 1);
      bands[k + 1] = (edges[k + 1] - 1) / (HEIGHT - 1);
      bands[k + 2] = (edges[k + 2] + 1) / (WIDTH - 1);
      bands[k + 3] = (edges[k + 3] + 1) / (HEIGHT - 1);
    }
  }
}
