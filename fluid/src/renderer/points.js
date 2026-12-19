// Positions derived from the driver's protocol v11 records, in original physical ID order.
const RECORD_BYTES = 8;
const QUANTIZED_MAX = 65535;
const LAYER_WORD_SIZE = 2 ** 32;

export const DETAIL_POINTS = 100_000_000;
export const DETAIL_BATCH = 524_288;

export function copyPointSource(points) {
  const { count, base, capacity, physical, tankW, tankH, tankD, records } = points;
  const bytes = records.buffer.slice(records.byteOffset, records.byteOffset + records.byteLength);
  return { count, base, capacity, physical, tankW, tankH, tankD, records: new DataView(bytes) };
}

/** The first rank in an anchor's interval. All products fit in a safe integer. */
export function firstRank(anchor, capacity, physical) {
  return Math.ceil(anchor * capacity / physical);
}

/** The cumulative number of detailed ranks apportioned to the anchors up to end. */
export function pointPrefixCount(end, base, target) {
  const product = end * target;
  if (Number.isSafeInteger(product)) {
    return (product - product % base) / base;
  }
  return Number(BigInt(end) * BigInt(target) / BigInt(base));
}

/** The driver's 32-bit seed for an address. Each component of the address is a safe integer. */
export function pointSeed(rank, layer = 0) {
  const low = layer % LAYER_WORD_SIZE;
  const high = Math.floor(layer / LAYER_WORD_SIZE);
  let seed = rank ^ Math.imul(low, 0x9e3779b9) ^ Math.imul(high, 0x85ebca6b) ^ 0xa511e9b3;
  seed = Math.imul(seed ^ (seed >>> 16), 0x7feb352d);
  seed = Math.imul(seed ^ (seed >>> 15), 0x846ca68b);
  return (seed ^ (seed >>> 16)) >>> 0;
}

/** Applies the shared local offset and rounds to float32 at the output only. */
export function writePoint(buffer, offset, seed, centerX, centerY, centerZ, radius, shear) {
  const y = (2 * ((seed >>> 11) & 2047) - 2047) / 2047;
  const z = (2 * (seed >>> 22) - 1023) / 1023;
  const x = (2 * (seed & 2047) - 2047) / 2047 + y * shear;
  const distance = radius / Math.sqrt(1 + x * x + y * y + z * z);
  buffer[offset] = centerX + x * distance;
  buffer[offset + 1] = centerY + y * distance;
  buffer[offset + 2] = centerZ + z * distance;
}

/**
 * A live draw reads the first rank of each record. A detailed draw assigns each active
 * record a proportional share of the requested count and reads that many ranks from its
 * interval. The intervals are disjoint, and the cursor does not walk any unchosen ranks.
 */
export class PointReader {
  #source;
  #target;
  #anchor = 0;
  #quota = 0;
  #rank = 0;
  #remaining = 0;
  #x = 0;
  #y = 0;
  #z = 0;
  #radius = 0;
  #shear = 0;

  constructor(source, target = null) {
    this.#source = source;
    this.#target = target;
  }

  #advance() {
    const { records, base, capacity, physical, count, tankW, tankH, tankD } = this.#source;
    while (this.#anchor < count) {
      const anchor = this.#anchor++;
      this.#rank = firstRank(anchor, capacity, physical);
      if (this.#target === null) {
        this.#remaining = 1;
      } else {
        const end = firstRank(anchor + 1, capacity, physical);
        const quota = pointPrefixCount(end, base, this.#target);
        this.#remaining = quota - this.#quota;
        this.#quota = quota;
        if (this.#remaining === 0) {
          continue;
        }
      }

      const offset = anchor * RECORD_BYTES;
      this.#x = records.getUint16(offset, true) / QUANTIZED_MAX * tankW;
      this.#y = records.getUint16(offset + 2, true) / QUANTIZED_MAX * tankH;
      this.#z = records.getUint16(offset + 4, true) / QUANTIZED_MAX * tankD;
      this.#radius = records.getUint8(offset + 6) / QUANTIZED_MAX;
      this.#shear = records.getInt8(offset + 7) / 254;
      return true;
    }
    return false;
  }

  /** Fills at most buffer.length / 3 positions and returns how many were written. */
  read(buffer) {
    let offset = 0;
    while (offset + 2 < buffer.length && (this.#remaining > 0 || this.#advance())) {
      const count = Math.min(this.#remaining, Math.floor((buffer.length - offset) / 3));
      const end = offset + count * 3;
      let rank = this.#rank;
      for (; offset < end; offset += 3) {
        writePoint(buffer, offset, pointSeed(rank++), this.#x, this.#y, this.#z, this.#radius, this.#shear);
      }
      this.#rank = rank;
      this.#remaining -= count;
    }
    return offset / 3;
  }
}
