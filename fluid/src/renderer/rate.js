/**
 * Events per second over the last second, from a fixed ring of timestamps (no allocation per
 * event). Pure, no DOM and no WebGL.
 */

const WINDOW_MS = 1000;

export class RateMeter {
  /** @param {number} capacity the largest number of events per second that is counted exactly */
  constructor(capacity = 512) {
    this.times = new Float64Array(capacity);
    this.next = 0;
    this.filled = 0;
  }

  /** Records one event at `now` (milliseconds, monotonic). */
  mark(now) {
    this.times[this.next] = now;
    this.next = (this.next + 1) % this.times.length;
    if (this.filled < this.times.length) {
      this.filled++;
    }
  }

  /** Number of events in the second that ends at `now`. */
  rate(now) {
    let count = 0;
    for (let i = 0; i < this.filled; i++) {
      const age = now - this.times[i];
      if (age >= 0 && age < WINDOW_MS) {
        count++;
      }
    }
    return count;
  }

  reset() {
    this.next = 0;
    this.filled = 0;
  }
}
