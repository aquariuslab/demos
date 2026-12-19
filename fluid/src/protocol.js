/**
 * Browser side of the binary protocol v11 (docs/protocol.md is the only source of truth).
 *
 * No DOM: every message of the stream is decoded by `decodeMessage`, and the controls are encoded
 * by the `encode…` functions. Dimensions, limits and the N tiers are never hard-coded here; they
 * come from the `hello` message (architecture P7). Only the protocol's own constants (header size,
 * version, message types, error codes) are defined in this module.
 *
 * Public API (the binding contract for W4 and W5):
 *
 *   decodeMessage(buffer: ArrayBuffer, hello?: object, options?: object) -> Promise of one of
 *     {type: 'hello', protocolVersion, videoFps, tankW, tankH, tankD, obstacleRMax, gx, gy, gz,
 *      maxObstacles, sprayMax, nTiers: [{n, name, simulator}], scenes: [{id, name}],
 *      obstacleTypes: [Obstacle], population: {base, limit, units: [{layers, name}]}, branchCounts: number[], requestedWaters, maxPointRecords}
 *     {type: 'state', state, scene, n, population: {layers, n} | null}
 *       simulator is a SIMULATOR value; state is a SIM_STATE value
 *     {type: 'frame', step, n, active, mass, stepMs, compactionMs, couplingMs, encodeMs, scale, gx, gy, gz, fieldCoding,
 *      tankW, tankH, tankD, obstacles: [Obstacle], field: Uint8Array, spray: Float32Array,
 *      memory: {driverRssBytes, n2DeltaBytes, n2FullBytes, n2CapacityBytes, n2Particles,
 *               sharedVaultBytes, packedVaultBytes, waterBytes, copyBytes}, messageBytes,
 *      waters, points: {count, base, capacity, physical, tankW, tankH, tankD, records: DataView} | null,
 *      population: {layers, n, active, mass, id, x, y, z} | null,
 *      particle?: {id, x, y, z, active?: BigInt} | null (ordinary tiers),
 *      epoch, selected: boolean, samples: [{id: BigInt, x, y, z}], branches: null}
 *       n, active, mass and id inside population are BigInt. The ordinary derived particle's active
 *       count and all particle IDs are BigInt. The other integers are safe Numbers.
 *       For derived points, count is the active physical count, base is the active ID count per
 *       layer, capacity is the ID capacity per layer, and physical is the physical capacity.
 *       copyBytes is the verified saving from sharing the FluidSim scratch buffers.
 *       x, y and z are metres from the same frame as the water and memory.
 *       driverRssBytes is 0 when the driver's RSS measurement is unavailable.
 *       messageBytes is the length of the whole received message (header and compressed body), for
 *       the network meter; fieldCoding is a FIELD_CODING value; `field` is gx*gy*gz bytes (x
 *       fastest); `spray` holds x, y, z in metres of each particle (3 * S values)
 *     {type: 'fatalError', code, numbers: number[], reason}
 *     {type: 'error', code, numbers: number[], reason}
 *     {type: 'driverExited', exitCode, signal, reason, stderrTail}   reason is an EXIT_REASON value
 *   where Obstacle is {kind, cx, cy, r, x1, y1} (kind is an OBSTACLE_KIND value). The decoder keeps
 *   no state. It is asynchronous for every type because a frame's body is inflated with the
 *   platform's DecompressionStream; a bad message rejects with a ProtocolError. `field` and `spray`
 *   are fresh arrays that do not refer to `buffer`. u64 fields are returned as `Number`; a value
 *   above `Number.MAX_SAFE_INTEGER` is a ProtocolError (kind U64_TOO_LARGE).
 *
 *   `hello` is the last hello message and a frame cannot be decoded without it (kind NO_HELLO): a
 *   frame whose dimensions or tank size differ from hello's, or whose obstacle or spray count
 *   exceeds hello's maximum, is rejected (kind FRAME_MISMATCH) before its body is inflated, which
 *   bounds the memory a frame can use. A hello is itself bounded: its field and spray sizes must
 *   fit one message (kind BAD_VALUE).
 *   decodeHeader(bytes: Uint8Array) -> {type, length}: validates the 12-byte header of a message
 *   (magic, version, length <= MESSAGE_MAX) without needing the payload.
 *
 *   encodeSetObstacles(obstacles), encodePlay(), encodePause(), encodeReset(), encodeN(n),
 *   encodePopulation(hello, layers), encodeProbe(hello, layers, id, expectedN, epoch, step),
 *   encodeRestart()
 *   -> Uint8Array (one complete control message with its header).
 *   controlType(bytes) -> number: validates a complete control message and returns its type.
 *   populationChoices(population) -> number[]: the distinct selectable layer counts, in order.
 *
 *   Constants: HEADER_SIZE, PROTOCOL_VERSION, MESSAGE_TYPE, MESSAGE_MAX, CONTROL_MAX, ERROR_CODE,
 *   SIM_STATE, SIMULATOR, OBSTACLE_KIND, EXIT_REASON, FIELD_CODING, MAX_PARTICLE_SAMPLES, DECODE_ERROR_KIND.
 *
 *   ProtocolError extends Error: `kind` (one of DECODE_ERROR_KIND) and `reason` (= message).
 *
 * All text from the driver (error reasons, stderr tail) is returned as plain strings; show it with
 * `textContent`, never as HTML.
 */

export const HEADER_SIZE = 12;
export const PROTOCOL_VERSION = 11;

/** Header magic: ASCII "SSUI". */
const MAGIC = Object.freeze([0x53, 0x53, 0x55, 0x49]);

export const MESSAGE_TYPE = Object.freeze({
  HELLO: 0x0001,
  STATE: 0x0002,
  FRAME: 0x0003,
  FATAL_ERROR: 0x0004,
  ERROR: 0x0005,
  SET_OBSTACLES: 0x0101,
  PLAY: 0x0102,
  PAUSE: 0x0103,
  RESET: 0x0104,
  SCENE: 0x0105,
  N: 0x0106,
  POPULATION: 0x0107,
  PROBE: 0x0108,
  BRANCH: 0x0109,
  RESTART: 0x0201,
  DRIVER_EXITED: 0x0202,
});

/** Protocol constants (docs/protocol.md, Size limits). */
export const MESSAGE_MAX = 16 * 1024 * 1024; // payload bytes
export const CONTROL_MAX = 256; // bytes including the header

export const ERROR_CODE = Object.freeze({
  MEMORY_GUARD: 1,
  MODEL: 2,
  INVALID_CONTROL: 3,
  N_MISMATCH: 4,
  POPULATION: 5,
  INVALID_HEADER: 100,
  UNKNOWN_VERSION: 101,
  BODY_TOO_LARGE: 102,
  FORBIDDEN_ORIGIN: 103,
  FORBIDDEN_HOST: 104,
  DRIVER_GONE: 105,
  DRIVER_RUNNING: 106,
  WRONG_METHOD: 107,
  WRONG_CONTENT_TYPE: 108,
  DRAG_CONFLICT: 109,
});

export const SIM_STATE = Object.freeze({
  INITIALISING: 0,
  RUNNING: 1,
  PAUSED: 2,
  NO_SIMULATION: 3,
});

/**
 * Upstream simulator of an N tier (hello, N tier record). The driver derives it from its only
 * simulator selection, so the browser never compares N with a limit itself (architecture P5).
 */
export const SIMULATOR = Object.freeze({
  /** FluidSim: one physics particle per ID. */
  FLUID: 0,
  /** Derived: FluidSim anchors drive a larger set of addressable points. */
  DERIVED: 2,
});

export const OBSTACLE_KIND = Object.freeze({
  PILLAR: 0,
  CAPSULE: 1,
});

/** How a frame's field section is coded (docs/protocol.md, Frame body). */
export const FIELD_CODING = Object.freeze({
  DELTA: 0,
  SPARSE: 1,
});

export const EXIT_REASON = Object.freeze({
  /** The process ended by itself; exitCode or signal tells why. */
  ENDED: 0,
  /** The server killed the driver (framing error or blocked stdin write). */
  KILLED: 1,
});

export const DECODE_ERROR_KIND = Object.freeze({
  NOT_ARRAY_BUFFER: 'NOT_ARRAY_BUFFER',
  BAD_MAGIC: 'BAD_MAGIC',
  UNKNOWN_VERSION: 'UNKNOWN_VERSION',
  UNKNOWN_TYPE: 'UNKNOWN_TYPE',
  BAD_LENGTH: 'BAD_LENGTH',
  MESSAGE_TOO_LARGE: 'MESSAGE_TOO_LARGE',
  BAD_PADDING: 'BAD_PADDING',
  BAD_VALUE: 'BAD_VALUE',
  BAD_TEXT: 'BAD_TEXT',
  U64_TOO_LARGE: 'U64_TOO_LARGE',
  FRAME_MISMATCH: 'FRAME_MISMATCH',
  BAD_CONTROL: 'BAD_CONTROL',
  BAD_FIELD_CODING: 'BAD_FIELD_CODING',
  BODY_LENGTH_MISMATCH: 'BODY_LENGTH_MISMATCH',
  BAD_COMPRESSED_STREAM: 'BAD_COMPRESSED_STREAM',
  BAD_VARINT: 'BAD_VARINT',
  BAD_SPARSE_FIELD: 'BAD_SPARSE_FIELD',
  BAD_SPRAY_KEY: 'BAD_SPRAY_KEY',
  NO_HELLO: 'NO_HELLO',
});

const OBSTACLE_SIZE = 24;
const FRAME_FIXED_SIZE = 240;
const POINT_RECORD_SIZE = 8;
export const DERIVED_PARTICLES = 65_536;
const MAX_TIER_PARTICLES = 0xffffffff;
export const MAX_PARTICLE_SAMPLES = 512;
const SAMPLE_SIZE = 24;
const PROBE_SIZE = 36;
const EPOCH_LIMIT = 2 ** 52;
const POPULATION_MULTIPLIERS = [1, 10, 100, 1000];
const HELLO_FIXED_SIZE = 32;
const ERROR_REASON_MAX = 1024;
const PROBE_COORDINATE_TOLERANCE = 0.000001;
const POPULATION_UNIT_NAMES = ['trillion', 'quadrillion', 'quintillion'];

export class ProtocolError extends Error {
  /**
   * @param {string} kind one of DECODE_ERROR_KIND
   * @param {string} reason human-readable reason
   */
  constructor(kind, reason, options) {
    super(reason, options);
    this.name = 'ProtocolError';
    this.kind = kind;
    this.reason = reason;
  }
}

const textDecoder = new TextDecoder('utf-8', { fatal: true });

function fail(kind, reason) {
  throw new ProtocolError(kind, reason);
}

/** Bounds-checked little-endian reader over one payload. */
class Reader {
  constructor(view, start, end, label) {
    this.view = view;
    this.pos = start;
    this.end = end;
    this.label = label;
  }

  need(n) {
    if (this.pos + n > this.end) {
      fail(DECODE_ERROR_KIND.BAD_LENGTH, `${this.label} payload is too short`);
    }
  }

  u8() {
    this.need(1);
    return this.view.getUint8(this.pos++);
  }

  u16() {
    this.need(2);
    const v = this.view.getUint16(this.pos, true);
    this.pos += 2;
    return v;
  }

  u32() {
    this.need(4);
    const v = this.view.getUint32(this.pos, true);
    this.pos += 4;
    return v;
  }

  i32() {
    this.need(4);
    const v = this.view.getInt32(this.pos, true);
    this.pos += 4;
    return v;
  }

  u64() {
    this.need(8);
    const v = this.view.getBigUint64(this.pos, true);
    this.pos += 8;
    return u64ToNumber(v, this.label);
  }

  f32() {
    this.need(4);
    const v = this.view.getFloat32(this.pos, true);
    this.pos += 4;
    return v;
  }

  f64() {
    this.need(8);
    const v = this.view.getFloat64(this.pos, true);
    this.pos += 8;
    return v;
  }

  padding(n) {
    this.need(n);
    for (let i = 0; i < n; i++) {
      if (this.view.getUint8(this.pos + i) !== 0) {
        fail(DECODE_ERROR_KIND.BAD_PADDING, `${this.label} has non-zero padding`);
      }
    }
    this.pos += n;
  }

  text(n) {
    this.need(n);
    const bytes = new Uint8Array(this.view.buffer, this.view.byteOffset + this.pos, n);
    this.pos += n;
    try {
      return textDecoder.decode(bytes);
    } catch (cause) {
      throw new ProtocolError(DECODE_ERROR_KIND.BAD_TEXT, `${this.label} contains invalid UTF-8`, { cause });
    }
  }

  done() {
    if (this.pos !== this.end) {
      fail(DECODE_ERROR_KIND.BAD_LENGTH, `${this.label} payload has ${this.end - this.pos} extra bytes`);
    }
  }
}

function u64ToNumber(value, label) {
  if (value > BigInt(Number.MAX_SAFE_INTEGER)) {
    fail(DECODE_ERROR_KIND.U64_TOO_LARGE, `${label} u64 value ${value} exceeds Number.MAX_SAFE_INTEGER`);
  }
  return Number(value);
}

/**
 * Validates a 12-byte message header.
 * @param {Uint8Array} bytes at least HEADER_SIZE bytes; only the first HEADER_SIZE are read
 * @returns {{type: number, length: number}}
 */
export function decodeHeader(bytes) {
  if (bytes.length < HEADER_SIZE) {
    fail(DECODE_ERROR_KIND.BAD_LENGTH, `message is ${bytes.length} bytes, shorter than the ${HEADER_SIZE}-byte header`);
  }
  for (let i = 0; i < MAGIC.length; i++) {
    if (bytes[i] !== MAGIC[i]) {
      fail(DECODE_ERROR_KIND.BAD_MAGIC, 'message does not start with the SSUI magic');
    }
  }
  const view = new DataView(bytes.buffer, bytes.byteOffset, HEADER_SIZE);
  const version = view.getUint16(4, true);
  if (version !== PROTOCOL_VERSION) {
    fail(DECODE_ERROR_KIND.UNKNOWN_VERSION, `protocol version ${version} is not supported (expected ${PROTOCOL_VERSION})`);
  }
  const length = view.getUint32(8, true);
  if (length > MESSAGE_MAX) {
    fail(DECODE_ERROR_KIND.MESSAGE_TOO_LARGE, `payload of ${length} bytes exceeds MESSAGE_MAX (${MESSAGE_MAX})`);
  }
  return { type: view.getUint16(6, true), length };
}

/**
 * Decodes one complete message (header and payload) into a plain object.
 * @param {ArrayBuffer} buffer exactly one message starting at byte 0
 * @param {object} [hello] the last hello message. A frame needs it: it is checked against hello
 *   before inflating, which is what bounds the memory a frame can make the browser allocate. A frame
 *   without hello is rejected as NO_HELLO, as is a state with an addressable population.
 * @param {object} [options] Set omitEmptyField for presentation to keep a zero-length sparse field empty.
 * @returns {Promise<object>}
 */
export async function decodeMessage(buffer, hello = null, { omitEmptyField = false } = {}) {
  if (!(buffer instanceof ArrayBuffer)) {
    fail(DECODE_ERROR_KIND.NOT_ARRAY_BUFFER, 'decodeMessage needs an ArrayBuffer');
  }
  const { type, length } = decodeHeader(new Uint8Array(buffer, 0, Math.min(buffer.byteLength, HEADER_SIZE)));
  if (length !== buffer.byteLength - HEADER_SIZE) {
    fail(DECODE_ERROR_KIND.BAD_LENGTH, `header length ${length} does not match the payload of ${buffer.byteLength - HEADER_SIZE} bytes`);
  }
  const view = new DataView(buffer);
  switch (type) {
    case MESSAGE_TYPE.HELLO:
      return decodeHello(view);
    case MESSAGE_TYPE.STATE:
      return decodeState(view, hello);
    case MESSAGE_TYPE.FRAME:
      if (hello === null || hello === undefined) {
        return fail(DECODE_ERROR_KIND.NO_HELLO, 'a frame cannot be decoded without the hello that bounds its size');
      }
      return decodeFrame(buffer, view, hello, omitEmptyField);
    case MESSAGE_TYPE.FATAL_ERROR:
      return decodeError(view, 'fatalError');
    case MESSAGE_TYPE.ERROR:
      return decodeError(view, 'error');
    case MESSAGE_TYPE.DRIVER_EXITED:
      return decodeDriverExited(view);
    default:
      return fail(DECODE_ERROR_KIND.UNKNOWN_TYPE, `message type 0x${type.toString(16).padStart(4, '0')} is not a message from the server`);
  }
}

function readObstacle(r) {
  const kind = r.u8();
  if (kind !== OBSTACLE_KIND.PILLAR && kind !== OBSTACLE_KIND.CAPSULE) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, `obstacle kind ${kind} is unknown`);
  }
  r.padding(3);
  return { kind, cx: r.f32(), cy: r.f32(), r: r.f32(), x1: r.f32(), y1: r.f32() };
}

function decodeHello(view) {
  const r = new Reader(view, HEADER_SIZE, view.byteLength, 'hello');
  const protocolVersion = r.u16();
  if (protocolVersion !== PROTOCOL_VERSION) {
    fail(DECODE_ERROR_KIND.UNKNOWN_VERSION, `hello protocol_version ${protocolVersion} differs from the header version`);
  }
  const hello = {
    type: 'hello',
    protocolVersion,
    videoFps: r.u16(),
    tankW: r.f32(),
    tankH: r.f32(),
    tankD: r.f32(),
    obstacleRMax: r.f32(),
    gx: r.u16(),
    gy: r.u16(),
    gz: r.u16(),
    maxObstacles: r.u8(),
  };
  r.padding(1);
  hello.sprayMax = r.u32();
  if (r.pos !== HEADER_SIZE + HELLO_FIXED_SIZE) {
    throw new Error('hello fixed part reader is out of step with the protocol');
  }
  const largestBody = hello.gx * hello.gy * hello.gz + MAX_VARINT_BYTES * hello.sprayMax;
  if (largestBody > MESSAGE_MAX) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, `hello field ${hello.gx}x${hello.gy}x${hello.gz} and spray maximum ${hello.sprayMax} need ${largestBody} body bytes, more than MESSAGE_MAX (${MESSAGE_MAX})`);
  }
  hello.nTiers = [];
  for (let p = r.u8(); p > 0; p--) {
    const n = r.u64();
    const simulator = r.u8();
    if (simulator !== SIMULATOR.FLUID && simulator !== SIMULATOR.DERIVED) {
      fail(DECODE_ERROR_KIND.BAD_VALUE, `N tier ${n} has unknown simulator ${simulator}`);
    }
    if (n === 0 || n > MAX_TIER_PARTICLES) {
      fail(DECODE_ERROR_KIND.BAD_VALUE, `N tier ${n} is outside the particle address range`);
    }
    hello.nTiers.push({ n, simulator, name: r.text(r.u8()) });
  }
  if (r.u8() !== 1) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, 'hello must advertise exactly one scene');
  }
  hello.scenes = [{ id: r.u8(), name: r.text(r.u8()) }];
  hello.obstacleTypes = [];
  for (let t = r.u8(); t > 0; t--) {
    hello.obstacleTypes.push(readObstacle(r));
  }
  hello.population = readHelloPopulation(r, hello.nTiers);
  if (r.u8() !== 0) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, 'hello must have zero branch counts');
  }
  hello.branchCounts = [];
  hello.requestedWaters = r.u32();
  hello.maxPointRecords = r.u32();
  if (hello.requestedWaters !== 1 || !hello.maxPointRecords || hello.maxPointRecords > DERIVED_PARTICLES) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, 'hello has invalid water limits');
  }
  r.done();
  return hello;
}

function readHelloPopulation(r, nTiers) {
  const base = r.u32();
  const limit = r.u16();
  const count = r.u8();
  r.padding(1);
  if (base === 0 || !nTiers.some((tier) => tier.n === base && tier.simulator === SIMULATOR.DERIVED)) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, `hello population base ${base} is not a derived tier`);
  }
  if (limit === 0 || count !== POPULATION_UNIT_NAMES.length) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, 'hello population has an invalid multiplier limit or unit count');
  }
  const units = [];
  let previousLayers = 0;
  let previousMax = 0;
  for (const expectedName of POPULATION_UNIT_NAMES) {
    const layers = r.u64();
    const nameLength = r.u8();
    const name = r.text(nameLength);
    const max = layers * limit;
    if (nameLength !== expectedName.length || name !== expectedName ||
        layers <= previousLayers || layers < previousMax || !Number.isSafeInteger(max)) {
      fail(DECODE_ERROR_KIND.BAD_VALUE, `hello population has an invalid ${expectedName} unit`);
    }
    units.push({ layers, name });
    previousLayers = layers;
    previousMax = max;
  }
  return { base, limit, units };
}

/** Lists selectable layer counts derived from the units and multiplier limit in hello. */
export function populationChoices(population) {
  if (!population) return [];
  const choices = new Set();
  for (const { layers } of population.units) {
    for (const multiplier of POPULATION_MULTIPLIERS) {
      if (multiplier <= population.limit) choices.add(layers * multiplier);
    }
  }
  return [...choices].sort((a, b) => a - b);
}

function isPopulationLayers(population, layers) {
  return Boolean(population) && Number.isSafeInteger(layers) && layers > 0 &&
    population.units.some((unit) => {
      const multiplier = layers / unit.layers;
      return multiplier <= population.limit && POPULATION_MULTIPLIERS.includes(multiplier);
    });
}

/** State and frame share the same first population field. */
function readPopulation(r, n, hello) {
  const layers = r.u64();
  if (layers === 0) {
    return null;
  }
  if (!hello?.population) {
    fail(DECODE_ERROR_KIND.NO_HELLO, `${r.label} population needs a hello with population limits`);
  }
  if (n !== hello.population.base || !isPopulationLayers(hello.population, layers)) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, `${r.label} has invalid population layers ${layers} for N ${n}`);
  }
  return { layers, n: BigInt(n) * BigInt(layers) };
}

function decodeState(view, hello) {
  const r = new Reader(view, HEADER_SIZE, view.byteLength, 'state');
  const state = r.u8();
  if (state > SIM_STATE.NO_SIMULATION) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, `state ${state} is unknown`);
  }
  const scene = r.u8();
  r.padding(6);
  const n = r.u64();
  const population = readPopulation(r, n, hello);
  r.done();
  return { type: 'state', state, scene, n, population };
}

/** Reads and validates the memory counters before any frame body is inflated. */
function readFrameMemory(r, frame, derived) {
  const memory = {
    driverRssBytes: r.u64(),
    n2DeltaBytes: r.u64(),
    n2FullBytes: r.u64(),
    n2CapacityBytes: r.u64(),
    n2Particles: r.u64(),
    sharedVaultBytes: r.u64(),
    packedVaultBytes: r.u64(),
  };
  if (memory.n2DeltaBytes > memory.n2CapacityBytes || memory.n2FullBytes > memory.n2CapacityBytes) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, 'frame memory N2 capacity is smaller than the delta or full copy');
  }
  const physical = derived ? DERIVED_PARTICLES : frame.n;
  // Each padded tile holds eight 128-byte state blocks. A delta entry adds a four-byte index.
  const blocks = 8 * Math.ceil(physical / 32);
  if (memory.n2Particles !== physical || physical > frame.n ||
      memory.n2FullBytes !== blocks * 128 || memory.n2CapacityBytes !== blocks * 132 ||
      memory.n2DeltaBytes % 132 !== 0) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, 'frame N2 sizes do not match the physical particle count');
  }
  if (memory.sharedVaultBytes !== 0 || memory.packedVaultBytes !== (derived ? 4 * frame.n : 0)) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, 'frame memory table sizes do not match the simulator in hello');
  }
  if (frame.active !== frame.mass || frame.active > physical) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, 'frame has an invalid physical active count or mass');
  }
  return memory;
}

function probeCoordinateFits(value, dimension) {
  return Number.isFinite(value) && value >= -PROBE_COORDINATE_TOLERANCE &&
    value <= dimension + PROBE_COORDINATE_TOLERANCE;
}

function readParticlePosition(r, frame) {
  const x = r.f32();
  const y = r.f32();
  const z = r.f32();
  if (!probeCoordinateFits(x, frame.tankW) || !probeCoordinateFits(y, frame.tankH) ||
      !probeCoordinateFits(z, frame.tankD)) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, `frame particle position (${x}, ${y}, ${z}) is outside the allowed range`);
  }
  return { x, y, z };
}

function readFramePopulation(r, frame, hello, derived, activeRanks) {
  const population = readPopulation(r, frame.n, hello);
  const layer = r.u64();
  if (population === null) {
    if (layer === 0) {
      r.padding(16);
      frame.particle = null;
      return null;
    }
    const rank = r.u32();
    if (layer !== 1 || rank >= activeRanks) {
      fail(DECODE_ERROR_KIND.BAD_VALUE, 'invalid ordinary particle status or inactive ID');
    }
    frame.particle = { id: BigInt(rank), ...readParticlePosition(r, frame) };
    if (derived) frame.particle.active = BigInt(activeRanks);
    return null;
  }

  const rank = r.u32();
  if (!derived || layer >= population.layers || rank >= frame.n) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, `frame particle address (${layer}, ${rank}) is outside the population`);
  }
  // An unselected layered frame can carry the last ID as metadata while it
  // is inactive. A confirmed selection still has to match an active sample.
  let position;
  if (rank >= activeRanks) {
    r.padding(12);
    position = { x: 0, y: 0, z: 0 };
  } else {
    position = readParticlePosition(r, frame);
  }
  const active = BigInt(activeRanks) * BigInt(population.layers);
  return {
    ...population,
    active,
    mass: active,
    id: BigInt(layer) * BigInt(frame.n) + BigInt(rank),
    ...position,
  };
}

function validEpoch(epoch) {
  return Number.isSafeInteger(epoch) && epoch > 0 && epoch < EPOCH_LIMIT;
}

function readFrameSamples(r, frame, activeRanks) {
  const epoch = r.u64();
  const count = r.u16();
  const selected = r.u16();
  if (!validEpoch(epoch) || count > MAX_PARTICLE_SAMPLES || selected > 1) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, 'frame has an invalid sample epoch, count or selection flag');
  }
  if (!frame.population && Boolean(selected) !== Boolean(frame.particle)) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, 'frame selection flag does not match the ordinary particle');
  }
  if (frame.population && !selected && frame.population.id !== frame.population.n - 1n) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, 'unselected population frame must carry the last particle address');
  }
  r.need(count * SAMPLE_SIZE);
  frame.epoch = epoch;
  frame.selected = Boolean(selected);
  frame.samples = [];
  const layers = frame.population?.layers ?? 1;
  const base = BigInt(frame.n);
  const ids = new Set();
  for (let i = 0; i < count; i++) {
    const layer = r.u64();
    const rank = r.u32();
    if (layer >= layers || rank >= activeRanks) {
      fail(DECODE_ERROR_KIND.BAD_VALUE, `frame sample address (${layer}, ${rank}) is outside the active population`);
    }
    const id = BigInt(layer) * base + BigInt(rank);
    if (ids.has(id)) {
      fail(DECODE_ERROR_KIND.BAD_VALUE, `duplicate frame sample ID ${id}`);
    }
    ids.add(id);
    frame.samples.push({ id, ...readParticlePosition(r, frame) });
  }
  if (frame.selected) {
    const { id, x, y, z } = frame.population ?? frame.particle;
    if (!frame.samples.some((sample) => sample.id === id && sample.x === x && sample.y === y && sample.z === z)) {
      fail(DECODE_ERROR_KIND.BAD_VALUE, 'frame selected particle does not match an active sample');
    }
  }
}

function readWaters(r, frame, hello, derived, activeRanks, sprayCount) {
  const waters = r.u32();
  const count = r.u32();
  const waterBytes = r.u64();
  const copyBytes = r.u64();
  const base = r.u32();
  r.padding(12);
  if (r.pos !== HEADER_SIZE + FRAME_FIXED_SIZE) {
    throw new Error('frame fixed part reader is out of step with the protocol');
  }
  const memory = frame.memory;
  if (waters !== 1 || waterBytes !== 0 || (copyBytes !== 0 && copyBytes / 2 !== memory.n2FullBytes)) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, 'frame has inconsistent water counts or scratch memory');
  }
  frame.waters = waters;
  memory.waterBytes = waterBytes;
  memory.copyBytes = copyBytes;
  if (!derived) {
    if (count !== 0 || base !== 0) {
      fail(DECODE_ERROR_KIND.BAD_VALUE, 'direct water has unexpected derived point records');
    }
    return null;
  }
  if (count !== frame.active || count > hello.maxPointRecords || base !== activeRanks || sprayCount !== 0) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, 'frame has inconsistent derived point counts or spray');
  }
  const bytes = count * POINT_RECORD_SIZE;
  r.need(bytes);
  const records = new DataView(r.view.buffer, r.view.byteOffset + r.pos, bytes);
  for (let at = 0; at < bytes; at += POINT_RECORD_SIZE) {
    if (records.getInt8(at + 7) === -128) {
      fail(DECODE_ERROR_KIND.BAD_VALUE, 'frame point record has an invalid shear value');
    }
  }
  r.pos += bytes;
  const { n: capacity, tankW, tankH, tankD } = frame;
  return { count, base, capacity, physical: memory.n2Particles, tankW, tankH, tankD, records };
}

async function decodeFrame(buffer, view, hello, omitEmptyField) {
  const r = new Reader(view, HEADER_SIZE, view.byteLength, 'frame');
  const frame = {
    type: 'frame',
    messageBytes: view.byteLength,
    step: r.u64(),
    n: r.u64(),
    active: r.u64(),
    mass: r.u64(),
    stepMs: r.f32(),
    compactionMs: r.f32(),
    scale: r.f32(),
    gx: r.u16(),
    gy: r.u16(),
    gz: r.u16(),
  };
  const obstacleCount = r.u8();
  frame.fieldCoding = r.u8();
  const sprayCount = r.u32();
  frame.tankW = r.f32();
  frame.tankH = r.f32();
  frame.tankD = r.f32();
  const bodyLength = r.u32();
  frame.couplingMs = r.f32();
  frame.encodeMs = r.f32();
  const tier = hello.nTiers?.find(({ n }) => n === frame.n);
  if (!tier || frame.n === 0 || frame.n > MAX_TIER_PARTICLES) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, `frame N ${frame.n} is not an addressable tier advertised in hello`);
  }
  const derived = tier.simulator === SIMULATOR.DERIVED;
  frame.memory = readFrameMemory(r, frame, derived);
  // A u32 rank capacity times at most 65,536 active anchors fits exactly in
  // Number. The denominator is a power of two. Layered totals use BigInt.
  const activeRanks = derived ? Math.ceil(frame.active * frame.n / frame.memory.n2Particles) : frame.active;
  if (frame.fieldCoding !== FIELD_CODING.DELTA && frame.fieldCoding !== FIELD_CODING.SPARSE) {
    fail(DECODE_ERROR_KIND.BAD_FIELD_CODING, `frame field_coding ${frame.fieldCoding} is unknown`);
  }
  if (!(frame.scale > 0) || !Number.isFinite(frame.scale)) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, `frame scale ${frame.scale} is not finite and positive`);
  }
  if (frame.gx === 0 || frame.gy === 0 || frame.gz === 0) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, `frame dimensions ${frame.gx}x${frame.gy}x${frame.gz} contain zero`);
  }
  for (const tank of [frame.tankW, frame.tankH, frame.tankD]) {
    if (!(tank > 0) || !Number.isFinite(tank)) {
      fail(DECODE_ERROR_KIND.BAD_VALUE, `frame tank size ${tank} is not finite and positive`);
    }
  }
  frame.population = readFramePopulation(r, frame, hello, derived, activeRanks);
  r.padding(32); // Reserved branch fields in the fixed frame layout.
  frame.branches = null;
  frame.points = readWaters(r, frame, hello, derived, activeRanks, sprayCount);
  readFrameSamples(r, frame, activeRanks);
  frame.obstacles = [];
  for (let i = 0; i < obstacleCount; i++) {
    frame.obstacles.push(readObstacle(r));
  }
  checkFrameAgainstHello(frame, sprayCount, hello);
  if (sprayCount > frame.active) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, `${sprayCount} spray particles exceed the active count of ${frame.active}`);
  }
  const cells = frame.gx * frame.gy * frame.gz;
  const largestBody = largestBodyLength(cells, sprayCount);
  if (bodyLength > largestBody) {
    fail(DECODE_ERROR_KIND.BODY_LENGTH_MISMATCH, `frame body_length ${bodyLength} exceeds the ${largestBody} bytes that ${cells} cells and ${sprayCount} spray particles can take`);
  }
  const compressed = new Uint8Array(buffer, r.pos, view.byteLength - r.pos);
  const body = new BodyCursor(await inflateBody(compressed, bodyLength));
  frame.field = body.field(frame.fieldCoding, frame.gx, frame.gy, frame.gz, omitEmptyField);
  frame.spray = body.spray(sprayCount, frame.tankW, frame.tankH, frame.tankD);
  body.done();
  return frame;
}

// ---------------------------------------------------------------------------------------------
// Frame body (docs/protocol.md, Frame body)

/** A varint is at most seven bytes: 49 bits, so a Number holds it exactly (keys are below 2^48). */
const MAX_VARINT_BYTES = 7;
const KEY_LIMIT = 2 ** 48;

/** The number of bytes of the shortest varint of `value`. */
function varintLength(value) {
  let bytes = 1;
  for (let v = Math.floor(value / 128); v > 0; v = Math.floor(v / 128)) {
    bytes++;
  }
  return bytes;
}

/**
 * The most bytes a body of `cells` cells and `sprayCount` spray particles can take: the larger of
 * the two field codings plus the longest keys. Bounds the inflated size before inflating.
 */
function largestBodyLength(cells, sprayCount) {
  const index = varintLength(cells);
  return cells * (index + 1) + index + MAX_VARINT_BYTES * sprayCount;
}

/**
 * Inflates the zlib stream of a frame body with the platform's DecompressionStream and checks that
 * it holds exactly `bodyLength` bytes. Reading stops as soon as the output is longer than
 * `bodyLength`, so a stream that claims a short body cannot make the browser inflate more.
 * @param {Uint8Array} compressed
 * @param {number} bodyLength
 * @returns {Promise<Uint8Array>}
 */
async function inflateBody(compressed, bodyLength) {
  const reader = new Response(compressed).body.pipeThrough(new DecompressionStream('deflate')).getReader();
  // bodyLength is bounded by the caller before inflating, so the output is allocated once.
  const body = new Uint8Array(bodyLength);
  let total = 0;
  for (;;) {
    let result;
    try {
      result = await reader.read();
    } catch (cause) {
      // Truncated stream, bad checksum, trailing bytes after the stream's end or invalid data.
      const detail = cause?.message ? `: ${cause.message}` : '';
      throw new ProtocolError(DECODE_ERROR_KIND.BAD_COMPRESSED_STREAM, `frame body is not a valid zlib stream${detail}`, { cause });
    }
    if (result.done) {
      break;
    }
    if (total + result.value.length > bodyLength) {
      await reader.cancel();
      fail(DECODE_ERROR_KIND.BODY_LENGTH_MISMATCH, `frame body inflates to more than its body_length of ${bodyLength} bytes`);
    }
    body.set(result.value, total);
    total += result.value.length;
  }
  if (total !== bodyLength) {
    fail(DECODE_ERROR_KIND.BODY_LENGTH_MISMATCH, `frame body inflates to ${total} bytes, its body_length is ${bodyLength}`);
  }
  return body;
}

const LITTLE_ENDIAN = new Uint8Array(Uint32Array.of(1).buffer)[0] === 1;
const LANE_LOW = 0x7f7f7f7f;
const LANE_HIGH = 0x80808080 | 0;

/**
 * Undoes the delta coding in place (docs/protocol.md, Frame body): the field is the running sum of
 * the residuals along z, y and x, each mod 256 (a Uint8Array store wraps). When the rows are whole
 * 32-bit words, four cells are added per step; the result is the same.
 * @param {Uint8Array} field the residuals, replaced by the field
 */
function undoDelta(field, gx, gy, gz) {
  if (LITTLE_ENDIAN && gx % 4 === 0 && field.byteOffset % 4 === 0) {
    undoDeltaWords(new Int32Array(field.buffer, field.byteOffset, field.length / 4), gx / 4, gy, gz);
    return;
  }
  const plane = gx * gy;
  for (let c = plane; c < field.length; c++) {
    field[c] += field[c - plane];
  }
  for (let k = 0; k < gz; k++) {
    const end = (k + 1) * plane;
    for (let c = k * plane + gx; c < end; c++) {
      field[c] += field[c - gx];
    }
  }
  for (let row = 0; row < field.length; row += gx) {
    const end = row + gx;
    for (let c = row + 1; c < end; c++) {
      field[c] += field[c - 1];
    }
  }
}

/**
 * undoDelta on words of four cells (little-endian: the first cell is the low byte). Each byte lane
 * is added without carry into the next lane; along x a word's own prefix sum takes two shifted adds
 * and the previous word's last cell is carried into every lane.
 */
function undoDeltaWords(words, rowWords, gy, gz) {
  const planeWords = rowWords * gy;
  for (let c = planeWords; c < words.length; c++) {
    const a = words[c];
    const b = words[c - planeWords];
    words[c] = ((a & LANE_LOW) + (b & LANE_LOW)) ^ ((a ^ b) & LANE_HIGH);
  }
  for (let k = 0; k < gz; k++) {
    const end = (k + 1) * planeWords;
    for (let c = k * planeWords + rowWords; c < end; c++) {
      const a = words[c];
      const b = words[c - rowWords];
      words[c] = ((a & LANE_LOW) + (b & LANE_LOW)) ^ ((a ^ b) & LANE_HIGH);
    }
  }
  for (let row = 0; row < words.length; row += rowWords) {
    const end = row + rowWords;
    let carry = 0;
    for (let c = row; c < end; c++) {
      let s = words[c];
      let t = s << 8;
      s = ((s & LANE_LOW) + (t & LANE_LOW)) ^ ((s ^ t) & LANE_HIGH);
      t = s << 16;
      s = ((s & LANE_LOW) + (t & LANE_LOW)) ^ ((s ^ t) & LANE_HIGH);
      s = ((s & LANE_LOW) + (carry & LANE_LOW)) ^ ((s ^ carry) & LANE_HIGH);
      words[c] = s;
      carry = Math.imul(s >>> 24, 0x01010101);
    }
  }
}

/** Reads the field and spray sections of an inflated frame body in order. */
class BodyCursor {
  constructor(bytes) {
    this.bytes = bytes;
    this.pos = 0;
  }

  /**
   * Unsigned LEB128 in its shortest form and at most MAX_VARINT_BYTES bytes (docs/protocol.md, Frame
   * body). Added with multiplication: values reach 2^48, past what 32-bit shifts hold.
   */
  varint(what) {
    let value = 0;
    let scale = 1;
    for (let i = 0; i < MAX_VARINT_BYTES; i++) {
      if (this.pos >= this.bytes.length) {
        fail(DECODE_ERROR_KIND.BAD_VARINT, `${what} varint runs past the end of the frame body`);
      }
      const byte = this.bytes[this.pos++];
      value += (byte & 0x7f) * scale;
      if ((byte & 0x80) === 0) {
        // A last byte of 0 after a continuation byte adds nothing: the shortest form is one byte less.
        if (i > 0 && byte === 0) {
          fail(DECODE_ERROR_KIND.BAD_VARINT, `${what} varint is not in its shortest form`);
        }
        return value;
      }
      scale *= 128;
    }
    return fail(DECODE_ERROR_KIND.BAD_VARINT, `${what} varint is longer than ${MAX_VARINT_BYTES} bytes`);
  }

  take(count, what) {
    if (this.pos + count > this.bytes.length) {
      fail(DECODE_ERROR_KIND.BODY_LENGTH_MISMATCH, `frame body ends inside the ${what}`);
    }
    const bytes = this.bytes.subarray(this.pos, this.pos + count);
    this.pos += count;
    return bytes;
  }

  /** The field section: gx*gy*gz bytes, x fastest, 0 for an empty cell. */
  field(coding, gx, gy, gz, omitEmptyField) {
    const cells = gx * gy * gz;
    if (coding === FIELD_CODING.DELTA) {
      const field = this.take(cells, 'delta field');
      undoDelta(field, gx, gy, gz);
      return field;
    }
    const count = this.varint('sparse count');
    if (omitEmptyField && count === 0) {
      return new Uint8Array(0);
    }
    if (count > cells) {
      fail(DECODE_ERROR_KIND.BAD_VARINT, `sparse count ${count} exceeds the ${cells} cells of the field`);
    }
    if (count > this.bytes.length - this.pos) {
      fail(DECODE_ERROR_KIND.BAD_VARINT, `sparse gaps (${count}) run past the end of the frame body`);
    }
    const indices = new Float64Array(count);
    let index = -1;
    for (let k = 0; k < count; k++) {
      index += 1 + this.varint('sparse gap');
      if (index >= cells) {
        fail(DECODE_ERROR_KIND.BAD_SPARSE_FIELD, `sparse index ${index} is outside the ${cells} cells of the field`);
      }
      indices[k] = index;
    }
    const values = this.take(count, 'sparse values');
    const field = new Uint8Array(cells);
    for (let k = 0; k < count; k++) {
      if (values[k] === 0) {
        fail(DECODE_ERROR_KIND.BAD_SPARSE_FIELD, `sparse value ${k} is 0`);
      }
      field[indices[k]] = values[k];
    }
    return field;
  }

  /** The spray section: Hilbert keys as differences, returned as x, y, z in metres. */
  spray(count, tankW, tankH, tankD) {
    if (count > this.bytes.length - this.pos) {
      fail(DECODE_ERROR_KIND.BAD_VARINT, `${count} spray keys run past the end of the frame body`);
    }
    const spray = new Float32Array(3 * count);
    const axes = new Uint16Array(3);
    let key = 0;
    for (let i = 0; i < count; i++) {
      key += this.varint('spray key');
      if (key >= KEY_LIMIT) {
        fail(DECODE_ERROR_KIND.BAD_SPRAY_KEY, `spray key ${key} is not below 2^48`);
      }
      hilbertKeyToAxes(key, axes);
      // In f64, then rounded to f32 by the Float32Array.
      spray[3 * i] = (axes[0] * tankW) / 65535;
      spray[3 * i + 1] = (axes[1] * tankH) / 65535;
      spray[3 * i + 2] = (axes[2] * tankD) / 65535;
    }
    return spray;
  }

  done() {
    if (this.pos !== this.bytes.length) {
      fail(DECODE_ERROR_KIND.BODY_LENGTH_MISMATCH, `frame body has ${this.bytes.length - this.pos} bytes after the spray section`);
    }
  }
}

/** Packs bits 0, 3, …, 21 of a 24-bit word into the low eight bits. */
function compactEveryThirdBit(word) {
  let bits = word & 0x249249;
  bits = (bits | (bits >>> 2)) & 0x0c30c3;
  bits = (bits | (bits >>> 4)) & 0x00f00f;
  return (bits | (bits >>> 8)) & 0xff;
}

/**
 * The inverse Hilbert transform (docs/protocol.md, TransposeToAxes, after Skilling 2004): the
 * three 16-bit axis values of a 48-bit key. Each 24-bit half contains eight complete levels.
 * @param {number} key an integer in [0, 2^48)
 * @param {Uint16Array} [axes] receives qx, qy, qz
 */
export function hilbertKeyToAxes(key, axes = new Uint16Array(3)) {
  const high = Math.floor(key / 2 ** 24);
  const low = key & 0xffffff;
  // X[i] takes the key's bits at positions 3·l + 2 − i, for l = 15 … 0.
  let x0 = (compactEveryThirdBit(high >>> 2) << 8) | compactEveryThirdBit(low >>> 2);
  let x1 = (compactEveryThirdBit(high >>> 1) << 8) | compactEveryThirdBit(low >>> 1);
  let x2 = (compactEveryThirdBit(high) << 8) | compactEveryThirdBit(low);
  // Gray decode.
  let t = x2 >>> 1;
  x2 ^= x1;
  x1 ^= x0;
  x0 ^= t;
  // Undo excess work. Each bit selects between inverting the low bits of X[0] and
  // exchanging them with the corresponding axis. The mask is all ones for inversion.
  for (let q = 2; q !== 1 << 16; q <<= 1) {
    const p = q - 1;
    const invertZ = -Number((x2 & q) !== 0);
    t = (x0 ^ x2) & p & ~invertZ;
    x0 ^= t ^ (p & invertZ);
    x2 ^= t;

    const invertY = -Number((x1 & q) !== 0);
    t = (x0 ^ x1) & p & ~invertY;
    x0 ^= t ^ (p & invertY);
    x1 ^= t;

    x0 ^= p & -Number((x0 & q) !== 0);
  }
  axes[0] = x0;
  axes[1] = x1;
  axes[2] = x2;
  return axes;
}

function decodeError(view, type) {
  const label = type === 'error' ? 'error' : 'fatal error';
  const r = new Reader(view, HEADER_SIZE, view.byteLength, label);
  const code = r.u16();
  const numberCount = r.u16();
  const reasonLength = r.u32();
  const isPopulationError = code === ERROR_CODE.POPULATION;
  if (isPopulationError && (type !== 'fatalError' || numberCount !== 0)) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, 'a population error must be fatal and have no number fields');
  }
  if (isPopulationError && (reasonLength === 0 || reasonLength > ERROR_REASON_MAX)) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, `population error reason length ${reasonLength} is outside 1–${ERROR_REASON_MAX} bytes`);
  }
  const numbers = [];
  for (let i = 0; i < numberCount; i++) {
    numbers.push(r.f64());
  }
  const reason = r.text(reasonLength);
  if (isPopulationError && reason.length === 0) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, 'a population error must contain a non-empty reason');
  }
  r.done();
  return { type, code, numbers, reason };
}

function decodeDriverExited(view) {
  const r = new Reader(view, HEADER_SIZE, view.byteLength, 'driver exited');
  const exitCode = r.i32();
  const signal = r.i32();
  const reason = r.u8();
  if (reason !== EXIT_REASON.ENDED && reason !== EXIT_REASON.KILLED) {
    fail(DECODE_ERROR_KIND.BAD_VALUE, `driver exited reason ${reason} is unknown`);
  }
  r.padding(3);
  const stderrTail = r.text(r.u32());
  r.done();
  return { type: 'driverExited', exitCode, signal, reason, stderrTail };
}

/**
 * Rejects a frame that does not fit the last hello: the browser does not draw a frame whose
 * dimensions or tank size differ from hello's (docs/protocol.md, frame). Runs on the fixed part,
 * before the body is inflated.
 * @throws {ProtocolError} kind FRAME_MISMATCH
 */
function checkFrameAgainstHello(frame, sprayCount, hello) {
  const problems = [];
  if (frame.gx !== hello.gx || frame.gy !== hello.gy || frame.gz !== hello.gz) {
    problems.push(`dimensions ${frame.gx}x${frame.gy}x${frame.gz} differ from hello's ${hello.gx}x${hello.gy}x${hello.gz}`);
  }
  if (frame.tankW !== hello.tankW || frame.tankH !== hello.tankH || frame.tankD !== hello.tankD) {
    problems.push(`tank ${frame.tankW}x${frame.tankH}x${frame.tankD} differs from hello's ${hello.tankW}x${hello.tankH}x${hello.tankD}`);
  }
  if (frame.obstacles.length > hello.maxObstacles) {
    problems.push(`${frame.obstacles.length} obstacles exceed hello's maximum ${hello.maxObstacles}`);
  }
  if (sprayCount > hello.sprayMax) {
    problems.push(`${sprayCount} spray particles exceed hello's maximum ${hello.sprayMax}`);
  }
  if (problems.length > 0) {
    fail(DECODE_ERROR_KIND.FRAME_MISMATCH, `frame does not fit hello: ${problems.join('; ')}`);
  }
}

// ---------------------------------------------------------------------------------------------
// Controls

function control(type, payloadLength) {
  const bytes = new Uint8Array(HEADER_SIZE + payloadLength);
  const view = new DataView(bytes.buffer);
  bytes.set(MAGIC, 0);
  view.setUint16(4, PROTOCOL_VERSION, true);
  view.setUint16(6, type, true);
  view.setUint32(8, payloadLength, true);
  return { bytes, view };
}

function badControl(reason) {
  return fail(DECODE_ERROR_KIND.BAD_CONTROL, reason);
}

/**
 * set obstacles (0x0101): replaces the simulation's whole obstacle set.
 * @param {Array<{kind: number, cx: number, cy: number, r: number, x1?: number, y1?: number}>} obstacles
 *   `kind` is an OBSTACLE_KIND value; `x1` and `y1` default to 0 (a pillar). Ranges are validated by
 *   the driver against hello; this function checks only the encoding (finite numbers, size).
 */
export function encodeSetObstacles(obstacles) {
  if (!Array.isArray(obstacles)) {
    badControl('obstacles must be an array');
  }
  const { bytes, view } = control(MESSAGE_TYPE.SET_OBSTACLES, 4 + OBSTACLE_SIZE * obstacles.length);
  if (bytes.length > CONTROL_MAX) {
    badControl(`${obstacles.length} obstacles do not fit CONTROL_MAX (${CONTROL_MAX} bytes)`);
  }
  view.setUint8(HEADER_SIZE, obstacles.length);
  obstacles.forEach((o, i) => {
    if (o.kind !== OBSTACLE_KIND.PILLAR && o.kind !== OBSTACLE_KIND.CAPSULE) {
      badControl(`obstacle ${i} has unknown kind ${o.kind}`);
    }
    const values = [o.cx, o.cy, o.r, o.x1 ?? 0, o.y1 ?? 0];
    if (!values.every(Number.isFinite)) {
      badControl(`obstacle ${i} has a value that is not a finite number`);
    }
    const at = HEADER_SIZE + 4 + OBSTACLE_SIZE * i;
    view.setUint8(at, o.kind);
    values.forEach((v, j) => view.setFloat32(at + 4 + 4 * j, v, true));
  });
  return bytes;
}

export function encodePlay() {
  return control(MESSAGE_TYPE.PLAY, 0).bytes;
}

export function encodePause() {
  return control(MESSAGE_TYPE.PAUSE, 0).bytes;
}

export function encodeReset() {
  return control(MESSAGE_TYPE.RESET, 0).bytes;
}

/** restart (0x0201): handled by the server; accepted only after the driver has exited. */
export function encodeRestart() {
  return control(MESSAGE_TYPE.RESTART, 0).bytes;
}

/** N (0x0106): `n` is one of hello's N tiers, as a safe-integer Number or a BigInt. */
export function encodeN(n) {
  let value;
  if (typeof n === 'bigint') {
    value = n;
  } else if (Number.isSafeInteger(n)) {
    value = BigInt(n);
  } else {
    badControl(`N ${n} is not a safe integer`);
  }
  if (value < 0n || value > 0xffffffffffffffffn) {
    badControl(`N ${n} is not a u64`);
  }
  const { bytes, view } = control(MESSAGE_TYPE.N, 8);
  view.setBigUint64(HEADER_SIZE, value, true);
  return bytes;
}

/** Sets an addressable population using a layer count advertised by hello. */
export function encodePopulation(hello, layers) {
  if (!isPopulationLayers(hello?.population, layers)) {
    badControl(`population layers ${layers} are outside the limits in hello`);
  }
  const { bytes, view } = control(MESSAGE_TYPE.POPULATION, 8);
  view.setBigUint64(HEADER_SIZE, BigInt(layers), true);
  return bytes;
}

/** Select a sample from a displayed frame of an ordinary tier or layered population. */
export function encodeProbe(hello, layers, id, expectedN, epoch, step) {
  if (!validEpoch(epoch) || !Number.isSafeInteger(step) || step < 0) {
    badControl('particle selection requires a valid frame epoch and step');
  }
  const ordinary = layers === 0;
  if (ordinary) {
    if (!Number.isSafeInteger(expectedN) || expectedN < 1 || expectedN > 2 ** 32 ||
        !hello?.nTiers?.some(({ n }) => n === expectedN)) {
      badControl('ordinary particle lookup requires a tier advertised in hello');
    }
  } else if (!isPopulationLayers(hello?.population, layers)) {
    badControl(`population layers ${layers} are outside the limits in hello`);
  }
  const base = BigInt(ordinary ? expectedN : hello.population.base);
  const layerCount = BigInt(layers);
  const limit = ordinary ? base : base * layerCount;
  if (typeof id !== 'bigint' || id < 0n || id >= limit) {
    badControl('particle ID must be a BigInt within the population');
  }
  const { bytes, view } = control(MESSAGE_TYPE.PROBE, PROBE_SIZE);
  view.setBigUint64(HEADER_SIZE, layerCount, true);
  view.setBigUint64(HEADER_SIZE + 8, ordinary ? base : id / base, true);
  view.setUint32(HEADER_SIZE + 16, Number(id % base), true);
  view.setBigUint64(HEADER_SIZE + 20, BigInt(epoch), true);
  view.setBigUint64(HEADER_SIZE + 28, BigInt(step), true);
  return bytes;
}

const CONTROL_TYPES = new Set([
  MESSAGE_TYPE.SET_OBSTACLES,
  MESSAGE_TYPE.PLAY,
  MESSAGE_TYPE.PAUSE,
  MESSAGE_TYPE.RESET,
  MESSAGE_TYPE.N,
  MESSAGE_TYPE.POPULATION,
  MESSAGE_TYPE.PROBE,
  MESSAGE_TYPE.RESTART,
]);

/**
 * Validates one complete control message (as the server does: magic, version, length, allowed type,
 * CONTROL_MAX), checks the probe layout and returns its type.
 * @param {Uint8Array} bytes
 * @throws {ProtocolError}
 */
export function controlType(bytes) {
  if (!(bytes instanceof Uint8Array)) {
    badControl('a control must be a Uint8Array');
  }
  if (bytes.length > CONTROL_MAX) {
    badControl(`control of ${bytes.length} bytes exceeds CONTROL_MAX (${CONTROL_MAX})`);
  }
  const { type, length } = decodeHeader(bytes);
  if (length !== bytes.length - HEADER_SIZE) {
    fail(DECODE_ERROR_KIND.BAD_LENGTH, `header length ${length} does not match the body of ${bytes.length - HEADER_SIZE} bytes`);
  }
  if (!CONTROL_TYPES.has(type)) {
    fail(DECODE_ERROR_KIND.UNKNOWN_TYPE, `message type 0x${type.toString(16).padStart(4, '0')} is not a control`);
  }
  if (type === MESSAGE_TYPE.PROBE) {
    if (length !== PROBE_SIZE) {
      fail(DECODE_ERROR_KIND.BAD_LENGTH, `probe control payload must be ${PROBE_SIZE} bytes`);
    }
    const view = new DataView(bytes.buffer, bytes.byteOffset + HEADER_SIZE, length);
    if (!validEpoch(Number(view.getBigUint64(20, true))) ||
        !Number.isSafeInteger(Number(view.getBigUint64(28, true)))) {
      badControl('particle selection requires a valid frame epoch and step');
    }
  }
  return type;
}
