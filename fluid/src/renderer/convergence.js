// the key light after the free surface of the committed parcels.
//
// the water light map of optics.js gives the floor each parcel's straight shadow
// along the key. this map adds the refraction. the parcels of one commit define a
// free surface, the key enters through it by snell's law, and its beams are followed
// down through the pool. where neighbouring beams converge the gain rises above 1,
// where they spread it falls below, and under a level surface it is 1 everywhere.
//
// the map is a function of the positions, the box, the key direction and the poses
// alone. it keeps scratch that every update clears, so a state reached forward and
// the same state reached by undo give the same bytes. its arithmetic is + - * / and
// sqrt on doubles, the ieee operations of every engine.
//
// One column integrates the tank depth. Pressure and collision stay
// with the world. A camera turn samples the same committed light field.
const WIDTH = 160;
const HEIGHT = 96;
const LAST = WIDTH - 1;
const TOP = HEIGHT - 1;
// beams traced per column interval.
const BEAMS = 4;
// the byte of gain 1. the range ends at 255 / 64, just under 4.
const UNIT = 64;
const WATER = 1.333;
// reflectance of the water surface at normal incidence.
const NORMAL = (WATER - 1) * (WATER - 1) / ((WATER + 1) * (WATER + 1));
// tan of the critical angle: the travel across per unit of depth under a level surface at grazing light.
const GRAZING = (1 / WATER) / Math.sqrt(1 - 1 / (WATER * WATER));
// native/fluid.c 93: at rest the full population fills 0.06048 m3 of the 0.2016 m3 tank.
const REST_FILL = 0.3;
// native/fluid.c 95: pressure begins at 0.88 of the rest density. liquid holds half of that or more.
const LIQUID = 0.44;
// native/fluid.c 198: a solid pushes parcels out to its radius plus this many metres.
const CONTACT = 0.016;
// protocol.js 176.
const PARCELS = 65536;
// passes of 1-2-1 over the heights: sigma 1.41 columns, 14 mm. the law deposits and
// gathers through two tents of its 25 mm mesh, sigma 14.4 mm, and holds no shape below that.
const PASSES = 4;
// two beam edges closer than this, in columns, have met in a focus.
const FOCUS = 1e-9;

function reflectance(cosine) {
  const k = 1 - cosine, k2 = k * k;
  return NORMAL + (1 - NORMAL) * k2 * k2 * k;
}

// a tank wall mirrors the columns beyond it.
function mirror(node) {
  return node < 0 ? -node : node > LAST ? 2 * LAST - node : node;
}

export class KeyConvergence {
  static width = WIDTH;
  static height = HEIGHT;
  static unit = UNIT;

  #density; #across; #gain; #eta; #slope; #blocked;
  #edgeX; #edgeY; #edgeRun; #edgeFlux;

  // WaterLightMap has finished consuming both work areas. The first
  // pass reads every unsmoothed red deposit while writing to rows.
  // Only then may the normal field and beam gains occupy that space.
  constructor(field, rows) {
    const n = WIDTH * HEIGHT;
    if (field.length !== 4 * n || rows.length !== n) throw new RangeError('light field extent');
    this.#across = rows;
    this.#density = field.subarray(0, n);
    const buffer = field.buffer;
    let cursor = field.byteOffset;
    const take = length => {
      const view = new Float64Array(buffer, cursor, length);
      cursor += view.byteLength;
      return view;
    };
    this.#gain = take(n);
    this.surface = take(WIDTH);
    this.#eta = take(WIDTH);
    this.#slope = take(WIDTH);
    this.#edgeX = take(BEAMS + 1);
    this.#edgeY = take(BEAMS + 1);
    this.#edgeRun = take(BEAMS + 1);
    this.#edgeFlux = take(BEAMS + 1);
    this.ledger = {alive: take(HEIGHT), inside: take(HEIGHT), outside: take(HEIGHT), deposits: 0, clipped: 0};
    this.#blocked = new Uint8Array(buffer, cursor, WIDTH);
    this.pixels = new Uint8Array(buffer, cursor + WIDTH, n);
    if (cursor + WIDTH + n > field.byteOffset + field.byteLength) throw new RangeError('light work area');
  }

  update(field, tank, light, obstacles, capacity) {
    this.#measure(field, tank, obstacles, capacity > 0 ? capacity : PARCELS);
    return this.trace(tank, light);
  }

  #measure(counts, tank, obstacles, capacity) {
    const across = this.#across, density = this.#density;
    const eta = this.#eta, blocked = this.#blocked;

    // five columns, weights 1 2 3 2 1. a wall node owns half a cell, so it counts
    // twice, and the columns beyond the wall are its mirror images.
    for (let row = 0; row < WIDTH * HEIGHT; row += WIDTH) {
      for (let x = 0; x < WIDTH; x++) {
        let sum = 0;
        for (let j = -2; j <= 2; j++) {
          const k = mirror(x + j);
          const value = counts[4 * (row + k)];
          sum += (3 - Math.abs(j)) * (k === 0 || k === LAST ? 2 * value : value);
        }
        across[row + x] = sum / 9;
      }
    }
    // three rows, weights 1 2 1, with the same rule at the floor and at the top.
    for (let y = 0; y < HEIGHT; y++) {
      const lo = y === 0 ? 1 : y - 1, hi = y === TOP ? TOP - 1 : y + 1;
      const wl = lo === 0 || lo === TOP ? 2 : 1, wm = y === 0 || y === TOP ? 4 : 2, wh = hi === 0 || hi === TOP ? 2 : 1;
      for (let x = 0; x < WIDTH; x++) {
        density[y * WIDTH + x] = 0.25 * (wl * across[lo * WIDTH + x] + wm * across[y * WIDTH + x] + wh * across[hi * WIDTH + x]);
      }
    }

    const dx = tank[0] / LAST, dy = tank[1] / TOP;
    const liquid = LIQUID * capacity / (LAST * TOP * REST_FILL);
    // a solid keeps a shell clear of parcels. the splat and the two filters carry
    // that gap three columns and two rows further. nodes inside this reach are hidden.
    const solids = obstacles?.count ? obstacles : null;
    const reach = CONTACT + Math.sqrt(9 * dx * dx + 4 * dy * dy);
    const hidden = (x, row) => solids !== null && solids.hit(x * dx, row * dy, reach) >= 0;

    for (let x = 0; x < WIDTH; x++) {
      eta[x] = NaN;
      blocked[x] = 0;
      // the liquid that stands on the floor. two dry rows end it. hidden rows are passed over.
      let level = -1, dry = 0;
      for (let y = 0; y < HEIGHT; y++) {
        if (hidden(x, y)) {
          blocked[x] = 1;
          continue;
        }
        if (density[y * WIDTH + x] >= liquid) {
          level = y;
          dry = 0;
        } else if (++dry === 2) {
          break;
        }
      }
      // with no liquid in sight the column is dry, or a solid that stands on the floor hides it.
      if (level < 0) continue;
      blocked[x] = 0;
      if (level === TOP) {
        eta[x] = TOP;
        continue;
      }
      if (hidden(x, level + 1)) {
        blocked[x] = 1;
        continue;
      }
      // the surface lies where the density is halfway between the body below and
      // the air or the spray above. a jet that falls into the pool leaves it in place.
      let body = density[level * WIDTH + x];
      for (let y = Math.max(level - 3, 0); y < level; y++) {
        if (!hidden(x, y)) body = Math.max(body, density[y * WIDTH + x]);
      }
      const above = Math.min(level + 3, TOP);
      const air = hidden(x, above) ? 0 : density[above * WIDTH + x];
      let half = air < body ? 0.5 * (body + air) : liquid;
      let row = level;
      if (row > 0 && density[row * WIDTH + x] < half) row--;
      else if (row + 1 < TOP && density[(row + 1) * WIDTH + x] >= half) row++;
      let a = density[row * WIDTH + x], b = density[(row + 1) * WIDTH + x];
      if (!(a >= half && b < half) || hidden(x, row) || hidden(x, row + 1)) {
        // the contour of liquid itself: level holds it and the row above is below it.
        half = liquid;
        row = level;
        a = density[row * WIDTH + x];
        b = density[(row + 1) * WIDTH + x];
      }
      const height = row + (a - half) / (a - b);
      if (hidden(x, height)) blocked[x] = 1;
      else eta[x] = height;
    }

    // a solid that stands in the waterline hides the surface, and under it there
    // is none. carry the level across from both sides, or from the one side that
    // has it. the solid's own shadow stays with floorShadow in studio.js.
    this.bridged = 0;
    for (let start = 0; start < WIDTH; start++) {
      if (eta[start] === eta[start]) continue;
      let end = start + 1, solid = blocked[start];
      while (end < WIDTH && eta[end] !== eta[end]) solid &= blocked[end++];
      const left = start > 0 ? eta[start - 1] : NaN, right = end < WIDTH ? eta[end] : NaN;
      if (solid && (left === left || right === right)) {
        const from = left === left ? left : right, to = right === right ? right : left;
        const span = end - start + 1;
        for (let x = start; x < end; x++) eta[x] = from + (to - from) * (x - start + 1) / span;
        this.bridged += end - start;
      }
      start = end;
    }

    for (let pass = 0; pass < PASSES; pass++) {
      let before = NaN;
      for (let x = 0; x < WIDTH; x++) {
        const here = eta[x];
        if (here !== here) {
          before = NaN;
          continue;
        }
        const after = x < LAST ? eta[x + 1] : NaN;
        // a tank wall mirrors the surface. an end inside the tank repeats.
        const l = before === before ? before : x === 0 && after === after ? after : here;
        const r = after === after ? after : x === LAST && before === before ? before : here;
        before = here;
        eta[x] = here + 0.25 * ((l - here) + (r - here));
      }
    }
    for (let x = 0; x < WIDTH; x++) this.surface[x] = eta[x] * dy;
  }

  // Trace the key from this surface to the floor.
  trace(tank, light) {
    const pixels = this.pixels, ledger = this.ledger, gain = this.#gain;
    const surface = this.surface, eta = this.#eta, slope = this.#slope;
    pixels.fill(UNIT);
    ledger.alive.fill(0);
    ledger.inside.fill(0);
    ledger.outside.fill(0);
    ledger.deposits = 0;
    ledger.clipped = 0;

    const span = Math.sqrt(light[0] * light[0] + light[1] * light[1] + light[2] * light[2]);
    // a key at or under the horizon enters through the panes alone.
    if (!(light[1] > 0) || !Number.isFinite(span)) return pixels;
    // the light travels along (dirX, dirY, dirZ). dirY is negative.
    const dirX = -light[0] / span, dirY = -light[1] / span;
    const level = -dirY;
    const through = 1 - reflectance(level);
    const index = 1 / WATER;
    const dx = tank[0] / LAST, dy = tank[1] / TOP, pitch = dy / dx;

    let highest = -1;
    for (let x = 0; x < WIDTH; x++) {
      const h = surface[x] / dy;
      eta[x] = h;
      if (h > highest) highest = h;
    }
    if (highest < 0) return pixels;

    // slope at a node: the mean of its two intervals. a wall holds the surface
    // level against it, and an end inside the tank takes its one interval.
    for (let x = 0; x < WIDTH; x++) {
      const h = surface[x];
      let a = x > 0 ? (h - surface[x - 1]) / dx : NaN;
      let b = x < LAST ? (surface[x + 1] - h) / dx : NaN;
      if (x === 0) a = -b;
      if (x === LAST) b = -a;
      if (a !== a) a = b;
      if (b !== b) b = a;
      slope[x] = a === a ? 0.5 * (a + b) : 0;
    }

    gain.fill(0);
    // beams also start from the mirrored surface beyond each wall, as far as a
    // ray can travel. light that leaves the tank across a wall is counted outside.
    const reach = Math.min(LAST, Math.ceil((Math.min(highest, TOP) + 1) * 2 * GRAZING * pitch));
    const edgeX = this.#edgeX, edgeY = this.#edgeY, edgeRun = this.#edgeRun, edgeFlux = this.#edgeFlux;
    for (let cell = -reach; cell < LAST + reach; cell++) {
      const a = mirror(cell), b = mirror(cell + 1);
      const ha = eta[a], hb = eta[b];
      if (ha !== ha || hb !== hb) {
        // a dry interval: the key reaches its floor directly.
        if (cell >= 0 && cell < LAST) {
          for (let e = 0; e < BEAMS; e++) this.#spread(0, cell + e / BEAMS, cell + (e + 1) / BEAMS, 1 / BEAMS);
        }
        continue;
      }
      const sa = cell < 0 || cell > LAST ? -slope[a] : slope[a];
      const sb = cell + 1 < 0 || cell + 1 > LAST ? -slope[b] : slope[b];
      for (let e = 0; e <= BEAMS; e++) {
        const f = e / BEAMS;
        const s = sa + f * (sb - sa);
        const q = Math.sqrt(1 + s * s);
        // cosine between the light and the surface normal (-s, 1, 0) / q.
        const c = (dirX * s - dirY) / q;
        edgeX[e] = cell + f;
        edgeY[e] = ha + f * (hb - ha);
        if (c > 0) {
          // snell: t = index d + g n. columns travelled per row of depth, and the
          // flux through this piece of surface against a level one.
          const g = index * c - Math.sqrt(1 - index * index * (1 - c * c));
          edgeRun[e] = pitch * (index * dirX - g * s / q) / -(index * dirY + g / q);
          edgeFlux[e] = c * q / level * (1 - reflectance(c)) / through;
        } else {
          // a face turned away from the key takes no light.
          edgeRun[e] = 0;
          edgeFlux[e] = 0;
        }
      }
      for (let e = 0; e < BEAMS; e++) {
        const energy = 0.5 * (edgeFlux[e] + edgeFlux[e + 1]) / BEAMS;
        if (!(energy > 0)) continue;
        for (let row = Math.min(TOP, Math.floor(Math.max(edgeY[e], edgeY[e + 1]))); row >= 0; row--) {
          const ua = edgeX[e] + Math.max(edgeY[e] - row, 0) * edgeRun[e];
          const ub = edgeX[e + 1] + Math.max(edgeY[e + 1] - row, 0) * edgeRun[e + 1];
          this.#spread(row, Math.min(ua, ub), Math.max(ua, ub), energy);
        }
      }
    }

    let clipped = 0;
    for (let x = 0; x < WIDTH; x++) {
      const h = eta[x];
      // a wet column is lit from the floor to its surface, a dry one on its floor.
      const joined = (x > 0 && eta[x - 1] === eta[x - 1]) || (x < LAST && eta[x + 1] === eta[x + 1]);
      const rows = h === h && joined ? Math.min(TOP, Math.floor(h)) : 0;
      const cell = x === 0 || x === LAST ? 0.5 : 1;
      for (let y = 0; y <= rows; y++) {
        const value = Math.round(UNIT * gain[y * WIDTH + x] / cell);
        pixels[y * WIDTH + x] = value > 255 ? 255 : value;
        if (value > 255) clipped++;
      }
    }
    ledger.clipped = clipped;
    return pixels;
  }

  // one beam at one row: its energy spread evenly between its two edges, each
  // node taking the part inside its own cell.
  #spread(row, lo, hi, energy) {
    const ledger = this.ledger, gain = this.#gain, base = row * WIDTH;
    ledger.alive[row] += energy;
    ledger.deposits++;
    const width = hi - lo;
    if (!(width > FOCUS)) {
      if (lo >= 0 && lo <= LAST) {
        gain[base + Math.round(lo)] += energy;
        ledger.inside[row] += energy;
      } else {
        ledger.outside[row] += energy;
      }
      return;
    }
    const a = Math.max(lo, 0), b = Math.min(hi, LAST);
    if (!(b > a)) {
      ledger.outside[row] += energy;
      return;
    }
    const flux = energy / width;
    let landed = 0;
    for (let i = Math.floor(a + 0.5), end = Math.floor(b + 0.5); i <= end; i++) {
      const part = Math.min(b, i + 0.5) - Math.max(a, i - 0.5);
      if (part > 0) {
        gain[base + i] += flux * part;
        landed += flux * part;
      }
    }
    ledger.inside[row] += landed;
    ledger.outside[row] += flux * ((a - lo) + (hi - b));
  }
}

// read by the scene after `uniform samplerCube uEnvironment;` in studio.js.
export const CONVERGENCE_GLSL = `
// B on the two boundary rows holds level and coverage respectively.
// Both measurements vary only in x. A holds gain at every node.
vec2 poolColumn(float x) {
  return vec2(textureLod(uWaterLight, vec2(x, 0.0), 0.0).b,
              textureLod(uWaterLight, vec2(x, 1.0), 0.0).b);
}
// Gain of the key after refraction at the free surface of this commit: 1 under a
// level surface, above 1 where its beams converge. uv is a place in the tank's
// x-y plane, 0 to 1. The lookup is by node, at one level, with no derivative.
float convergence(vec2 uv) {
  vec2 node = clamp(uv, 0.0, 1.0) * vec2(${LAST}.0, ${TOP}.0) + 0.5;
  return textureLod(uWaterLight, node / vec2(${WIDTH}.0, ${HEIGHT}.0), 0.0).a * (255.0 / ${UNIT}.0);
}`;
