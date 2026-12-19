/* In the mounted visit the reader owns both visible records. The
 * solver's unused record has exactly the 32 bytes per column required
 * to change the ordinary double buffers into three orientations. At
 * 120 Hz this contains both halves of a 60 Hz gesture. No image or
 * depth snapshot is taken. The path outside this interval still uses
 * the immutable arrival, the interventions and their prior evaluations.
 *
 * At date t we have w(t) = w(t-1) + D(t) + impulse(t) in Z/2^32.
 * D is the actual four limited fluxes plus the open-sea exchange.
 * Only D supplies dh/dt. The three D planes use the unoccupied tail
 * between the reader's first three hot banks and its visible record.
 * Three dates have only two crossed edges. Their realized impulses
 * use the disjoint last eight pages of the reader and solver cutaway
 * rasters, after their two hot banks. Neither raster is a published
 * record. The standalone path never uses this rotation.
 *
 * Beyond the immediate 2-tick rotation, a static 1.75 MiB (1,835,008 B)
 * dual-bank N2 arena + circular slot ring retains compressed 64-cell
 * sub-block anchors and per-tick boundary metadata across single-step
 * barriers, extending direct ss_coast_shift rewind and redo to 16-24 ticks.
 */
static_assert(sizeof br_lat.time == sizeof br_lat.rec);
static void shore_project(BrLattice *h, const BrWorldState *ws, bool force);
static void shore_restore();

struct SurfDate {
    int32_t *x,*z;
    float *head,*wet,*spin;
    uint16_t *limit;
    uint32_t *exchange,*force;
    bool forced;
    uint32_t seen,count;
    BrFootprint print[BR_MAX_FOOTPRINTS];
    float keep[BR_MAX_FOOTPRINTS];
    BrRipple injections[32];
};
static __attribute__((section(".bss.n2"))) struct {
    SurfDate phase[3];
    int32_t first,last,bias;
    bool active,turn;
} cycle;

/* ---- Extended 1.75 MiB N2 Direct Rewind / Redo Ring (16-24 ticks) ---- */
static constexpr size_t N2_ARENA_BYTES = 28 * 65536; // 1,835,008 B (1.75 MiB)
static constexpr size_t N2_FORCE_CAP   = 8192;       // 64 KiB sparse splash cells
static constexpr size_t N2_FORCE_BYTES = N2_FORCE_CAP * 8;
static constexpr size_t N2_BANK_BYTES  = (N2_ARENA_BYTES - N2_FORCE_BYTES) / 2; // 884,736 B per bank
static_assert(2 * N2_BANK_BYTES + N2_FORCE_BYTES == N2_ARENA_BYTES);

static constexpr int N2_MAX_DEPTH  = 24;
static constexpr int N2_STRIDE     = 16;
static constexpr int N2_SLOTS      = 36;
static constexpr unsigned N2_PRINT_POOL = 36;
static constexpr unsigned N2_INJ_POOL   = 20;

struct N2ForceCell {
    uint32_t idx;
    uint32_t delta;
};

struct N2Slot {
    int32_t  clock;
    bool     valid;
    bool     has_step;
    uint8_t  post_prints;
    uint8_t  post_injs;
    uint8_t  step_prints;
    uint32_t post_seen;
    uint32_t post_count;
    uint32_t step_n_fp;
    float    post_keep[BR_MAX_FOOTPRINTS];
    float    step_wind;
    float    step_tide;
    uint32_t force_start;
    uint32_t force_len;
    uint64_t force_gen;
};

struct N2Anchor {
    int32_t  clock;
    uint32_t size;
    bool     valid;
    bool     from_arrival;
    bool     has_d;
};

static uint8_t     n2_arena[N2_ARENA_BYTES];
static BrFootprint n2_print_pool[N2_PRINT_POOL][BR_MAX_FOOTPRINTS];
static uint32_t    n2_print_len[N2_PRINT_POOL];
static BrRipple    n2_inj_pool[N2_INJ_POOL][32];
static uint32_t    n2_inj_len[N2_INJ_POOL];

static __attribute__((section(".bss.n2"))) struct {
    N2Slot   slots[N2_SLOTS];
    N2Anchor anchors[2];
    int32_t  first, head, redo_limit;
    uint32_t print_hand, inj_hand;
    uint64_t force_cursor;
    bool     active;
} n2;

static inline N2ForceCell *n2_force_ring() {
    return (N2ForceCell *)(n2_arena + 2 * N2_BANK_BYTES);
}
static inline uint8_t *n2_bank_ptr(int bank) {
    return n2_arena + (size_t)bank * N2_BANK_BYTES;
}
static inline int n2_slot_idx(int32_t t) {
    int m = t % N2_SLOTS;
    return m < 0 ? m + N2_SLOTS : m;
}
static inline N2Slot &n2_slot(int32_t t) {
    return n2.slots[n2_slot_idx(t)];
}

static uint8_t n2_intern_prints(const BrFootprint *src, uint32_t n) {
    if (n > BR_MAX_FOOTPRINTS) n = BR_MAX_FOOTPRINTS;
    for (unsigned k = 0; k < N2_PRINT_POOL; k++) {
        const unsigned idx = (n2.print_hand + N2_PRINT_POOL - 1u - k) % N2_PRINT_POOL;
        if (n2_print_len[idx] == n &&
            (n == 0 || !__builtin_memcmp(n2_print_pool[idx], src, n * sizeof(BrFootprint)))) {
            return (uint8_t)idx;
        }
    }
    const unsigned dst = n2.print_hand % N2_PRINT_POOL;
    n2.print_hand = (dst + 1u) % N2_PRINT_POOL;
    n2_print_len[dst] = n;
    if (n) __builtin_memcpy(n2_print_pool[dst], src, n * sizeof(BrFootprint));
    return (uint8_t)dst;
}

static uint8_t n2_intern_injs(const BrRipple *src, uint32_t count) {
    const uint32_t n = count < 32u ? count : 32u;
    for (unsigned k = 0; k < N2_INJ_POOL; k++) {
        const unsigned idx = (n2.inj_hand + N2_INJ_POOL - 1u - k) % N2_INJ_POOL;
        if (n2_inj_len[idx] == count &&
            (n == 0 || !__builtin_memcmp(n2_inj_pool[idx], src, 32u * sizeof(BrRipple)))) {
            return (uint8_t)idx;
        }
    }
    const unsigned dst = n2.inj_hand % N2_INJ_POOL;
    n2.inj_hand = (dst + 1u) % N2_INJ_POOL;
    n2_inj_len[dst] = count;
    __builtin_memcpy(n2_inj_pool[dst], src, 32u * sizeof(BrRipple));
    return (uint8_t)dst;
}

/* 64-cell block / 16-cell even-bitwidth 2D planar predictor codec (1 B per constant 64-cell block) */
static constexpr uint8_t N2_WIDTH_TAB[15] = {
    0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 28, 32
};

static inline uint8_t n2_pick_code(uint32_t mask) {
    if (!mask) return 0u;
    const unsigned bits = 32u - (unsigned)__builtin_clz(mask);
    for (uint8_t c = 1u; c < 15u; c++) {
        if (N2_WIDTH_TAB[c] >= bits) return c;
    }
    return 14u;
}

static __attribute__((noinline)) bool n2_put_plane2d(const void *field, unsigned bpw, uint8_t *&p, const uint8_t *end) {
    const uint16_t *arr16 = (const uint16_t *)field;
    const uint32_t *arr32 = (const uint32_t *)field;
    const uint32_t cval = bpw == 2u ? 32768u : 0x3f800000u;
    const auto at = [&](int idx) -> uint32_t { return bpw == 2u ? (uint32_t)arr16[idx] : arr32[idx]; };
    for (int k = 0; k < BR_LAT_CELLS; k += 64) {
        const uint32_t v0 = at(k);
        if (v0 == 0u || v0 == cval) {
            bool same = true;
            for (int j = 1; j < 64; j++) {
                if (at(k + j) != v0) { same = false; break; }
            }
            if (same) {
                if (p >= end) return false;
                *p++ = (v0 == 0u) ? 0xFFu : 0xFEu;
                continue;
            }
        }
        if ((size_t)(end - p) < 2u + 64u * bpw) return false;
        uint8_t codes[4];
        uint32_t zbuf[4][16];
        for (int s = 0; s < 4; s++) {
            const int base = k + s * 16;
            uint32_t mask = 0u;
            for (int j = 0; j < 16; j++) {
                const int i = base + j;
                const uint32_t left = (i & (BR_LAT_NX - 1)) ? at(i - 1) : 0u;
                const uint32_t up   = (i >= BR_LAT_NX) ? at(i - BR_LAT_NX) : 0u;
                const uint32_t ul   = ((i & (BR_LAT_NX - 1)) && (i >= BR_LAT_NX)) ? at(i - BR_LAT_NX - 1) : 0u;
                const uint32_t pred = left + up - ul;
                const uint32_t diff = at(i) - pred;
                const int32_t sd = bpw == 2u ? (int32_t)(int16_t)diff : (int32_t)diff;
                const uint32_t zz = ((uint32_t)sd << 1) ^ (uint32_t)(sd >> 31);
                zbuf[s][j] = zz;
                mask |= zz;
            }
            codes[s] = n2_pick_code(mask);
        }
        *p++ = (uint8_t)(codes[0] | (codes[1] << 4));
        *p++ = (uint8_t)(codes[2] | (codes[3] << 4));
        for (int s = 0; s < 4; s++) {
            const unsigned w = N2_WIDTH_TAB[codes[s]];
            if (w == 0u) continue;
            if (w == 32u) {
                __builtin_memcpy(p, zbuf[s], 64u);
                p += 64;
            } else {
                uint64_t acc = 0ULL;
                unsigned bits = 0u;
                for (int j = 0; j < 16; j++) {
                    acc |= (uint64_t)zbuf[s][j] << bits;
                    bits += w;
                    if (bits >= 32u) {
                        const uint32_t out32 = (uint32_t)acc;
                        __builtin_memcpy(p, &out32, 4u);
                        p += 4;
                        acc >>= 32;
                        bits -= 32u;
                    }
                }
            }
        }
    }
    return true;
}

static __attribute__((noinline)) void n2_get_plane2d(void *field, unsigned bpw, const uint8_t *&p) {
    uint16_t *arr16 = (uint16_t *)field;
    uint32_t *arr32 = (uint32_t *)field;
    const uint32_t cval = bpw == 2u ? 32768u : 0x3f800000u;
    const auto at = [&](int idx) -> uint32_t { return bpw == 2u ? (uint32_t)arr16[idx] : arr32[idx]; };
    const auto set = [&](int idx, uint32_t val) {
        if (bpw == 2u) arr16[idx] = (uint16_t)val;
        else arr32[idx] = val;
    };
    for (int k = 0; k < BR_LAT_CELLS; k += 64) {
        const uint8_t b0 = *p++;
        if (b0 == 0xFFu) {
            __builtin_memset((uint8_t *)field + (size_t)k * bpw, 0, 64u * bpw);
            continue;
        }
        if (b0 == 0xFEu) {
            for (int j = 0; j < 64; j++) set(k + j, cval);
            continue;
        }
        const uint8_t b1 = *p++;
        const uint8_t codes[4] = {
            (uint8_t)(b0 & 15u), (uint8_t)(b0 >> 4),
            (uint8_t)(b1 & 15u), (uint8_t)(b1 >> 4)
        };
        for (int s = 0; s < 4; s++) {
            const unsigned w = N2_WIDTH_TAB[codes[s]];
            uint32_t z[16];
            if (w == 0u) {
                __builtin_memset(z, 0, sizeof z);
            } else if (w == 32u) {
                __builtin_memcpy(z, p, 64u);
                p += 64;
            } else {
                const uint32_t m = (1u << w) - 1u;
                uint64_t acc = 0ULL;
                unsigned bits = 0u;
                for (int j = 0; j < 16; j++) {
                    if (bits < w) {
                        uint32_t in32;
                        __builtin_memcpy(&in32, p, 4u);
                        p += 4;
                        acc |= (uint64_t)in32 << bits;
                        bits += 32u;
                    }
                    z[j] = (uint32_t)acc & m;
                    acc >>= w;
                    bits -= w;
                }
            }
            const int base = k + s * 16;
            for (int j = 0; j < 16; j++) {
                const int i = base + j;
                const uint32_t left = (i & (BR_LAT_NX - 1)) ? at(i - 1) : 0u;
                const uint32_t up   = (i >= BR_LAT_NX) ? at(i - BR_LAT_NX) : 0u;
                const uint32_t ul   = ((i & (BR_LAT_NX - 1)) && (i >= BR_LAT_NX)) ? at(i - BR_LAT_NX - 1) : 0u;
                const uint32_t pred = left + up - ul;
                const uint32_t zz = z[j];
                const int32_t sd = (int32_t)((zz >> 1) ^ (0u - (zz & 1u)));
                set(i, pred + (uint32_t)sd);
            }
        }
    }
}

/* Direct 64-cell block width 0..4 byte coding for sparse involutory XOR residuals (1 B per zero block) */
static __attribute__((noinline)) bool n2_put_xor64(const uint32_t *arr, uint8_t *&p, const uint8_t *end) {
    for (int k = 0; k < BR_LAT_CELLS; k += 64) {
        uint32_t mask = 0u;
        for (int j = 0; j < 64; j++) mask |= arr[k + j];
        const unsigned width = mask ? (4u - (unsigned)__builtin_clz(mask) / 8u) : 0u;
        if ((size_t)(end - p) < 1u + 64u * width) return false;
        *p++ = (uint8_t)width;
        for (unsigned b = 0; b < width; b++) {
            for (int j = 0; j < 64; j++) p[j] = (uint8_t)(arr[k + j] >> (8u * b));
            p += 64;
        }
    }
    return true;
}

static __attribute__((noinline)) void n2_get_xor64(uint32_t *arr, const uint8_t *&p) {
    for (int k = 0; k < BR_LAT_CELLS; k += 64) {
        const unsigned width = *p++;
        if (!width) {
            __builtin_memset(arr + k, 0, 64u * sizeof(uint32_t));
            continue;
        }
        for (int j = 0; j < 64; j++) arr[k + j] = p[j];
        p += 64;
        for (unsigned b = 1; b < width; b++) {
            for (int j = 0; j < 64; j++) arr[k + j] |= (uint32_t)p[j] << (8u * b);
            p += 64;
        }
    }
}

static void n2_recompute_vor(const int32_t *w_prev, const int32_t *b_cur,
                             const int32_t *fx_cur, const int32_t *fz_cur, float *vor_out) {
    BrLatP tmp = br_lat.p;
    tmp.w = (int32_t *)w_prev;
    tmp.b = (int32_t *)b_cur;
    tmp.fx = (int32_t *)fx_cur;
    tmp.fz = (int32_t *)fz_cur;
    for (int z = 0; z < BR_LAT_NZ; z++) {
        const int row = z * BR_LAT_NX;
        for (int x = 0; x < BR_LAT_NX; x++) {
            const int i = row + x;
            float vo = 0.0f;
            if (x + 1 < BR_LAT_NX && z + 1 < BR_LAT_NZ &&
                w_prev[i] > 83886 && w_prev[i + 1] > 83886 &&
                w_prev[i + BR_LAT_NX] > 83886 && w_prev[i + BR_LAT_NX + 1] > 83886) {
                vo = (br_lat_vel(&tmp, i + 1, i + 1 + BR_LAT_NX, fz_cur[i + 1]) -
                      br_lat_vel(&tmp, i, i + BR_LAT_NX, fz_cur[i]))
                   - (br_lat_vel(&tmp, i + BR_LAT_NX, i + BR_LAT_NX + 1, fx_cur[i + BR_LAT_NX]) -
                      br_lat_vel(&tmp, i, i + 1, fx_cur[i]));
            }
            vor_out[i] = vo;
        }
    }
}

static inline void release_turn(bool retain);
static inline void end_return(){
    release_turn(br_lat.clock==SS_ARRIVAL_STEP+3);
    cycle.active=false;
    n2.active=false;
}
static inline SurfDate &at_date(int t){
    return cycle.phase[((unsigned)t+cycle.bias)%3];
}
static inline const uint32_t *flow_at(int t){
    return cycle.active && t>=cycle.first && t!=SS_ARRIVAL_STEP ? at_date(t).exchange : nullptr;
}

static void n2_save_post(int32_t t, bool capture_force) {
    if (!n2.active) return;
    N2Slot &s = n2_slot(t);
    const bool existing = s.valid && s.clock == t;
    s.clock = t;
    s.valid = true;
    if (!existing) {
        s.has_step = false;
        s.force_start = 0u;
        s.force_len = 0u;
        s.force_gen = n2.force_cursor;
    }
    s.post_seen = br_fp_n_seen;
    s.post_count = br_lat.n_inj;
    s.post_prints = n2_intern_prints(br_fp_seen, br_fp_n_seen);
    s.post_injs = n2_intern_injs(br_lat.inj, br_lat.n_inj);
    __builtin_memcpy(s.post_keep, br_h_fpk.keep, sizeof s.post_keep);

    if (capture_force && cycle.active && t >= cycle.first && t <= cycle.last) {
        const auto &cd = at_date(t);
        if (cd.forced && cd.force && s.force_len == 0u) {
            N2ForceCell *ring = n2_force_ring();
            const uint64_t start_gen = n2.force_cursor;
            uint32_t count = 0u;
            for (uint32_t i = 0u; i < (uint32_t)BR_LAT_CELLS; i++) {
                const uint32_t d = cd.force[i];
                if (!d) continue;
                if (count < N2_FORCE_CAP / 2u) {
                    ring[(start_gen + count) % N2_FORCE_CAP] = { i, d };
                    count++;
                }
            }
            s.force_start = (uint32_t)(start_gen % N2_FORCE_CAP);
            s.force_len = count;
            s.force_gen = start_gen;
            n2.force_cursor += count;
        }
    }
}

static void n2_save_step_inputs(int32_t t) {
    if (!n2.active) return;
    N2Slot &s = n2_slot(t);
    if (!s.valid || s.clock != t) n2_save_post(t, true);
    const uint32_t nfp = g_ws.n_footprints <= BR_MAX_FOOTPRINTS ? g_ws.n_footprints : BR_MAX_FOOTPRINTS;
    s.step_n_fp = nfp;
    s.step_prints = n2_intern_prints(g_ws.footprints, nfp);
    s.step_wind = g_ws.wind_mps;
    s.step_tide = g_ws.tide_m;
    s.has_step = true;
}

static void n2_recompute_first() {
    if (!n2.active) return;
    int32_t best = n2.head;
    for (int b = 0; b < 2; b++) {
        const auto &a = n2.anchors[b];
        if (!a.valid || a.clock > n2.head) continue;
        if (n2.head - a.clock >= N2_SLOTS) continue;
        bool ok = true;
        for (int32_t k = a.clock; k <= n2.head; k++) {
            const auto &s = n2_slot(k);
            if (!s.valid || s.clock != k || (k < n2.head && !s.has_step)) { ok = false; break; }
            if (s.force_len > 0u && (n2.force_cursor - s.force_gen) > N2_FORCE_CAP) { ok = false; break; }
        }
        if (ok && a.clock < best) best = a.clock;
    }
    if (n2.head - best > N2_MAX_DEPTH) best = n2.head - N2_MAX_DEPTH;
    n2.first = best;
}

static void n2_save_anchor(int bank, int32_t t) {
    N2Anchor &a = n2.anchors[bank];
    a.valid = false;
    a.clock = t;
    a.from_arrival = false;
    a.has_d = false;
    a.size = 0u;

    if (t == SS_ARRIVAL_STEP && arrival && arrival->abi == 1u &&
        arrival->clock == t && coast_matches(arrival)) {
        a.from_arrival = true;
        a.valid = true;
        return;
    }

    const BrLatP &L = br_lat.p;
    const uint32_t *d_ptr = flow_at(t);
    int32_t *w_prev = br_lat.tx;
    uint32_t *vor_res = (uint32_t *)br_lat.tz;
    if (d_ptr) {
        for (int i = 0; i < BR_LAT_CELLS; i++) {
            w_prev[i] = (int32_t)((uint32_t)L.w[i] - d_ptr[i]);
        }
        const N2Slot &s = n2_slot(t);
        if (s.valid && s.clock == t && s.force_len > 0u) {
            const N2ForceCell *ring = n2_force_ring();
            for (uint32_t k = 0u; k < s.force_len; k++) {
                const auto fc = ring[(s.force_start + k) % N2_FORCE_CAP];
                w_prev[fc.idx] = (int32_t)((uint32_t)w_prev[fc.idx] - fc.delta);
            }
        }
    } else {
        __builtin_memcpy(w_prev, L.w, sizeof(br_lat.w));
    }

    float *pred_vor = (float *)br_lat.bq;
    n2_recompute_vor(w_prev, L.b, L.fx, L.fz, pred_vor);
    const uint32_t *vor_u = (const uint32_t *)L.vor;
    const uint32_t *pvor_u = (const uint32_t *)pred_vor;
    for (int i = 0; i < BR_LAT_CELLS; i++) vor_res[i] = vor_u[i] ^ pvor_u[i];

    uint8_t *base = n2_bank_ptr(bank);
    uint8_t *p = base;
    const uint8_t *end = base + N2_BANK_BYTES;
    if (!n2_put_plane2d(L.w, 4u, p, end) ||
        (d_ptr && !n2_put_plane2d(d_ptr, 4u, p, end)) ||
        !n2_put_plane2d(L.fx, 4u, p, end) ||
        !n2_put_plane2d(L.fz, 4u, p, end) ||
        !n2_put_plane2d(L.s, 2u, p, end) ||
        !n2_put_plane2d(L.foam, 4u, p, end) ||
        !n2_put_plane2d(L.wet, 4u, p, end) ||
        !n2_put_xor64(vor_res, p, end)) {
        return;
    }
    a.has_d = (d_ptr != nullptr);
    a.size = (uint32_t)(p - base);
    a.valid = true;
}

static void start_return(){
    if(cycle.active || !br_lat.init || br_lat.clock<0)return;
    BrLattice &h=br_lat;
    auto &a=h.time;
    auto *d=(uint32_t *)(banks[0]+3*room);
    for(unsigned j=0;j<3;j++){
        auto &r=cycle.phase[j];
        r.x=j==0?h.fa:j==1?h.fc:a.fx;
        r.z=j==0?h.fb:j==1?h.fd:a.fz;
        r.head=j==0?h.foam:j==1?h.foam2:a.foam;
        r.wet=j?a.wet[j-1]:h.wet;
        r.spin=j?a.vor[j-1]:h.vor;
        r.limit=j?a.s[j-1]:h.s;
        r.exchange=d+j*BR_LAT_CELLS;
        r.force=nullptr;
        r.forced=false;
    }
    // The on-disk arrival derives its incoming rate from the signed
    // drift. A hot key lacks this word. Only enter the latter's inverse
    // interval after the first complete exchange has been evaluated.
    unsigned j=h.p.fx==h.fa?0:h.p.fx==h.fc?1:2;
    const auto &r=cycle.phase[j];
    if(h.p.fz!=r.z || h.p.foam!=r.head || h.p.s!=r.limit ||
       h.p.wet!=r.wet || h.p.vor!=r.spin)return;
    cycle.bias=j+3-(unsigned)h.clock%3;
    cycle.first=h.clock+(h.clock!=SS_ARRIVAL_STEP);
    cycle.last=h.clock;
    cycle.active=true;

    for (int i = 0; i < N2_SLOTS; i++) n2.slots[i].valid = false;
    n2.anchors[0].valid = false;
    n2.anchors[1].valid = false;
    n2.first = h.clock + (h.clock != SS_ARRIVAL_STEP);
    n2.head = h.clock;
    n2.redo_limit = h.clock;
    n2.force_cursor = 0ULL;
    n2.active = true;
    if (h.clock == SS_ARRIVAL_STEP) {
        n2_save_post(h.clock, false);
    }
}

// For an unmodified admission the hot key is a direct reference.
// When the first two edges have no splash, use that key's free bank
// and the unused impulse operands as destinations of the third kick.
// The original active fields stay in place. There is no copy on a turn.
static inline void keep_inputs(int t){
    if(cycle.turn && t==SS_ARRIVAL_STEP)return;
    auto &p=at_date(t);
    p.seen=br_fp_n_seen;
    p.count=br_lat.n_inj;
    __builtin_memcpy(p.print,br_fp_seen,sizeof p.print);
    __builtin_memcpy(p.keep,br_h_fpk.keep,sizeof p.keep);
    __builtin_memcpy(p.injections,br_lat.inj,sizeof p.injections);
}
static inline void original(SurfDate &r){
    r.x=br_lat.fa;r.z=br_lat.fb;
    r.wet=br_lat.wet;r.head=br_lat.foam;r.spin=br_lat.vor;r.limit=br_lat.s;
}
static inline void point(BrLatP &p,const SurfDate &r){
    p.fx=r.x;p.fz=r.z;p.foam=r.head;
    p.s=r.limit;p.wet=r.wet;p.vor=r.spin;
}
static inline void origin_inputs(){
    br_lat.n_inj=arrival->count;
    __builtin_memcpy(br_lat.inj,arrival->injections,sizeof br_lat.inj);
    br_fp_n_seen=arrival->seen;
    __builtin_memcpy(br_fp_seen,arrival->prints,sizeof arrival->prints);
    for(unsigned j=0;j<BR_MAX_FOOTPRINTS;j++)
        br_fp_seen_keep[j]=br_h_fpk.keep[j]=j<arrival->seen?arrival->keep[j]:1.f;
}
static inline bool same_entry(const SurfDate &a){
    const int k=ss_key_slot_for_clock(SS_ARRIVAL_STEP);
    if(!arrival || arrival->abi!=1 || arrival->clock!=SS_ARRIVAL_STEP ||
       !br_lat_keys[k].valid || br_lat_keys[k].clock!=SS_ARRIVAL_STEP ||
       used[k] || physical[k]!=6 || a.x!=br_lat.fa || a.count!=arrival->count ||
       a.seen!=arrival->seen ||
       __builtin_memcmp(a.print,arrival->prints,a.seen*sizeof(BrFootprint)) ||
       __builtin_memcmp(a.injections,arrival->injections,sizeof a.injections))return false;
    for(unsigned j=0;j<BR_MAX_FOOTPRINTS;j++)
        if(a.keep[j]!=(j<a.seen?arrival->keep[j]:1.f))return false;
    return true;
}
static inline void release_turn(bool retain){
    if(!cycle.turn)return;
    auto &r=at_date(SS_ARRIVAL_STEP+3);
    // An ordinary splash or manual key write before the loan ends
    // reclaims these addresses. Move only the already active fields.
    const bool live=br_lat.p.fx==r.x;
    const bool pending=br_lat.p.nfx==r.x;
    if(retain && (live || (br_lat.clock>SS_ARRIVAL_STEP+3 && cycle.last>=SS_ARRIVAL_STEP+3))){
        __builtin_memcpy(br_lat.fa,r.x,sizeof br_lat.fa);
        __builtin_memcpy(br_lat.fb,r.z,sizeof br_lat.fb);
        __builtin_memcpy(br_lat.s,r.limit,sizeof br_lat.s);
        __builtin_memcpy(br_lat.foam,r.head,sizeof br_lat.foam);
        __builtin_memcpy(br_lat.wet,r.wet,sizeof br_lat.wet);
        __builtin_memcpy(br_lat.vor,r.spin,sizeof br_lat.vor);
        if(cycle.first<SS_ARRIVAL_STEP+1)cycle.first=SS_ARRIVAL_STEP+1;
    }else if(br_lat.clock<SS_ARRIVAL_STEP+3){
        // A visitor can branch from an earlier member. The temporary
        // successor will no longer be observed. Rebind its input slot.
        if(cycle.last>SS_ARRIVAL_STEP+2)cycle.last=SS_ARRIVAL_STEP+2;
        r.count=arrival->count;
        r.seen=arrival->seen;
        __builtin_memcpy(r.injections,arrival->injections,sizeof r.injections);
        __builtin_memcpy(r.print,arrival->prints,sizeof arrival->prints);
        for(unsigned j=0;j<BR_MAX_FOOTPRINTS;j++)
            r.keep[j]=j<r.seen?arrival->keep[j]:1.f;
    }
    original(r);
    if(live)point(br_lat.p,r);
    if(pending){
        bool main=br_lat.p.fx==br_lat.fa;
        br_lat.p.nfx=main?br_lat.fc:br_lat.fa;
        br_lat.p.nfz=main?br_lat.fd:br_lat.fb;
        br_lat.p.nfoam=main?br_lat.foam2:br_lat.foam;
    }
    cycle.turn=false;
}
static inline void before_wash(int t){
    if(cycle.turn && (t==SS_ARRIVAL_STEP+5 || t<=SS_ARRIVAL_STEP+2))
        release_turn(false);
    keep_inputs(t);
    if (n2.active && t == br_lat.clock) {
        for (int b = 0; b < 2; b++) {
            if (n2.anchors[b].valid && n2.anchors[b].clock > t) n2.anchors[b].valid = false;
        }
        n2.head = t;
        n2.redo_limit = t;
        n2_save_post(t, true);
        n2_save_step_inputs(t);
        const bool can_anchor = (t == SS_ARRIVAL_STEP) || (flow_at(t) != nullptr);
        if (can_anchor) {
            int32_t newest = -2147483647;
            for (int b = 0; b < 2; b++) {
                if (n2.anchors[b].valid && n2.anchors[b].clock <= t && n2.anchors[b].clock > newest)
                    newest = n2.anchors[b].clock;
            }
            if (newest == -2147483647 || (t - newest) >= N2_STRIDE) {
                int bank = !n2.anchors[0].valid ? 0 : !n2.anchors[1].valid ? 1
                         : (n2.anchors[0].clock <= n2.anchors[1].clock ? 0 : 1);
                if (n2.anchors[0].valid && n2.anchors[0].clock == t) bank = 0;
                else if (n2.anchors[1].valid && n2.anchors[1].clock == t) bank = 1;
                n2_save_anchor(bank, t);
            }
        }
    }
    if(t==SS_ARRIVAL_STEP+2 && cycle.first==SS_ARRIVAL_STEP &&
       !at_date(t-1).forced && !at_date(t).forced && same_entry(at_date(t+1))){
        constexpr auto n=BR_LAT_CELLS;
        static_assert(n*(sizeof(float)*3+sizeof(uint16_t))==room);
        auto &r=at_date(t+1);
        r.x=(int32_t *)(banks[3]+2*room);
        r.z=(int32_t *)(banks[5]+2*room);
        r.head=(float *)banks[6];
        r.wet=r.head+n;r.spin=r.wet+n;
        r.limit=(uint16_t *)(r.spin+n);
        cycle.turn=true;
    }
    // D and rate remain per orientation. A shift never consumes the
    // impulse entering its oldest date. Therefore the entering edges
    // that can be crossed always have opposite parity. All bands
    // finish before a newly arrived impulse can write this address.
    static_assert(2*room+sizeof br_lat.w==4*1024*1024);
    auto &next=at_date(t+1);
    next.force=(uint32_t *)(banks[(t&1)?3:5]+2*room);
    next.forced=false;
}
static inline void ss_force(int i,uint32_t delta){
    if(!cycle.active || br_lat.clock<=cycle.first || !delta)return;
    release_turn(true);
    if(br_lat.clock<=cycle.first)return;
    auto &p=at_date(br_lat.clock);
    if(!p.forced){
        __builtin_memset(p.force,0,sizeof br_lat.w);
        p.forced=true;
    }
    p.force[i]+=delta;
}
// The displacements compose by unsigned addition. The two-tick
// address needs one pass over w in either direction. An unobserved
// intermediate height is never materialized.
static inline uint32_t displacement(const SurfDate &v,int i){
    return v.exchange[i]+(v.forced?v.force[i]:0u);
}
static inline void ss_displace(int32_t *w,const SurfDate &end,const SurfDate *middle,int dt){
    using U=SsStrip::U;
    for(int i=0;i<BR_LAT_CELLS;i+=4){
        const auto read=[&](const void *p){
            U v;__builtin_memcpy(&v,p,sizeof v);return v;
        };
        U d=read(end.exchange+i);
        if(end.forced)d+=read(end.force+i);
        if(middle){
            d+=read(middle->exchange+i);
            if(middle->forced)d+=read(middle->force+i);
        }
        U q=read(w+i);
        q=dt>0?q+d:q-d;
        __builtin_memcpy(w+i,&q,sizeof q);
    }
}
static void shift_drift(int t){
    auto &h=br_lat;
    keep_inputs(h.clock);
    if (n2.active && h.clock >= n2.first && h.clock <= n2.head) {
        n2_save_post(h.clock, true);
    }
    const int dt=t-h.clock;
    const auto &cur=at_date(h.clock);
    const auto &p=at_date(t);
    const auto &end=dt>0?p:cur;
    const auto *mid=dt==1||dt==-1?nullptr:&at_date(h.clock+(dt>0?1:-1));
    const auto *third=dt==3||dt==-3 ? &at_date(SS_ARRIVAL_STEP+2):nullptr;
    const auto *extra=third ? &at_date(SS_ARRIVAL_STEP+1):nullptr;
    if(!third)ss_displace(h.w,end,mid,dt);
    else for(int i=0;i<BR_LAT_CELLS;i++){
        uint32_t d=displacement(end,i);
        if(third)d+=displacement(*third,i)+displacement(*extra,i);
        else if(mid)d+=displacement(*mid,i);
        h.w[i]=(int32_t)((uint32_t)h.w[i]+(dt>0?d:0u-d));
    }
    h.clock=t;
    if(cycle.turn && h.p.fx==br_lat.fa){
        h.p.nfx=br_lat.fa;h.p.nfz=br_lat.fb;h.p.nfoam=br_lat.foam;
    }else{
        h.p.nfx=cur.x;h.p.nfz=cur.z;h.p.nfoam=cur.head;
    }
    if(cycle.turn && t==SS_ARRIVAL_STEP){
        h.p.fx=br_lat.fa;h.p.fz=br_lat.fb;
        h.p.foam=br_lat.foam;h.p.wet=br_lat.wet;h.p.vor=br_lat.vor;h.p.s=br_lat.s;
        origin_inputs();
        return;
    }
    point(h.p,p);
    h.n_inj=p.count;
    br_fp_n_seen=p.seen;
    __builtin_memcpy(h.inj,p.injections,sizeof h.inj);
    __builtin_memcpy(br_fp_seen,p.print,sizeof p.print);
    __builtin_memcpy(br_fp_seen_keep,p.keep,sizeof p.keep);
    __builtin_memcpy(br_h_fpk.keep,p.keep,sizeof p.keep);
}

static inline bool ss_cycle_fast_ok(int target) {
    if (!cycle.active || target < cycle.first || br_lat.clock < cycle.first ||
        (target > br_lat.clock && target > cycle.last)) return false;
    const int n = target - br_lat.clock;
    if (n < -3 || n > 3 || ((n < -2 || n > 2) && !cycle.turn)) return false;
    return true;
}

static int n2_best_anchor_for(int32_t target) {
    if (!n2.active || target < n2.first || target > n2.head) return -1;
    if (target > br_lat.clock && target > n2.redo_limit) return -1;
    if (n2.head - target > N2_MAX_DEPTH) return -1;
    const auto &ts = n2_slot(target);
    if (!ts.valid || ts.clock != target) return -1;
    int best_bank = -1;
    int32_t best_clk = -2147483647;
    for (int b = 0; b < 2; b++) {
        const auto &a = n2.anchors[b];
        if (!a.valid || a.clock > target) continue;
        if (a.from_arrival && (!arrival || arrival->abi != 1u || arrival->clock != a.clock)) continue;
        bool ok = true;
        for (int32_t k = a.clock; k <= target; k++) {
            const auto &s = n2_slot(k);
            if (!s.valid || s.clock != k || (k < target && !s.has_step)) { ok = false; break; }
            if (s.force_len > 0u && (n2.force_cursor - s.force_gen) > N2_FORCE_CAP) { ok = false; break; }
        }
        if (ok && a.clock > best_clk) {
            best_clk = a.clock;
            best_bank = b;
        }
    }
    return best_bank;
}

static bool n2_forward_from_cur_ok(int32_t target) {
    if (!n2.active || target <= br_lat.clock || target > n2.redo_limit || target > n2.head) return false;
    if (n2.head - br_lat.clock > N2_MAX_DEPTH) return false;
    for (int32_t k = br_lat.clock; k <= target; k++) {
        const auto &s = n2_slot(k);
        if (!s.valid || s.clock != k || (k < target && !s.has_step)) return false;
        if (s.force_len > 0u && (n2.force_cursor - s.force_gen) > N2_FORCE_CAP) return false;
    }
    return true;
}

static void n2_apply_post_meta(const N2Slot &s) {
    br_lat.n_inj = s.post_count;
    __builtin_memcpy(br_lat.inj, n2_inj_pool[s.post_injs], sizeof(br_lat.inj));
    br_fp_n_seen = s.post_seen;
    if (s.post_seen) {
        __builtin_memcpy(br_fp_seen, n2_print_pool[s.post_prints], s.post_seen * sizeof(BrFootprint));
    }
    for (uint32_t i = 0u; i < BR_MAX_FOOTPRINTS; i++) {
        br_h_fpk.keep[i] = s.post_keep[i];
        br_fp_seen_keep[i] = (i < s.post_seen) ? s.post_keep[i] : 1.0f;
    }
}

static void n2_populate_surf_date(int32_t t, const N2Slot &s) {
    auto &d = at_date(t);
    d.seen = s.post_seen;
    d.count = s.post_count;
    if (s.post_seen) {
        __builtin_memcpy(d.print, n2_print_pool[s.post_prints], s.post_seen * sizeof(BrFootprint));
    }
    __builtin_memcpy(d.keep, s.post_keep, sizeof d.keep);
    __builtin_memcpy(d.injections, n2_inj_pool[s.post_injs], sizeof d.injections);
    d.force = (uint32_t *)(banks[(t & 1) ? 5 : 3] + 2 * room);
    if (s.force_len > 0u) {
        __builtin_memset(d.force, 0, sizeof(br_lat.w));
        const N2ForceCell *ring = n2_force_ring();
        for (uint32_t k = 0u; k < s.force_len; k++) {
            const auto fc = ring[(s.force_start + k) % N2_FORCE_CAP];
            d.force[fc.idx] += fc.delta;
        }
        d.forced = true;
    } else {
        d.forced = false;
    }
}

static void n2_load_anchor(int bank) {
    const N2Anchor &a = n2.anchors[bank];
    const N2Slot &s = n2_slot(a.clock);
    BrLattice &h = br_lat;
    cycle.bias = 3u - (unsigned)a.clock % 3u;
    SurfDate &r0 = at_date(a.clock);
    SurfDate &prev = at_date(a.clock - 1);
    point(h.p, r0);
    h.p.nfx = prev.x;
    h.p.nfz = prev.z;
    h.p.nfoam = prev.head;
    h.clock = a.clock;

    if (a.from_arrival) {
        br_lat_key_host(&h, arrival->key, 1);
        __builtin_memset(r0.exchange, 0, sizeof(h.w));
        n2_apply_post_meta(s);
        shore_restore();
        n2_populate_surf_date(a.clock, s);
        return;
    }

    const uint8_t *p = n2_bank_ptr(bank);
    n2_get_plane2d(h.w, 4u, p);
    if (a.has_d) n2_get_plane2d(r0.exchange, 4u, p);
    else __builtin_memset(r0.exchange, 0, sizeof(h.w));
    n2_get_plane2d(r0.x, 4u, p);
    n2_get_plane2d(r0.z, 4u, p);
    n2_get_plane2d(r0.limit, 2u, p);
    n2_get_plane2d(r0.head, 4u, p);
    n2_get_plane2d(r0.wet, 4u, p);
    uint32_t *vor_res = (uint32_t *)h.tz;
    n2_get_xor64(vor_res, p);

    n2_apply_post_meta(s);
    shore_restore();

    int32_t *w_prev = h.tx;
    if (a.has_d) {
        for (int i = 0; i < BR_LAT_CELLS; i++) {
            w_prev[i] = (int32_t)((uint32_t)h.w[i] - r0.exchange[i]);
        }
        if (s.force_len > 0u) {
            const N2ForceCell *ring = n2_force_ring();
            for (uint32_t k = 0u; k < s.force_len; k++) {
                const auto fc = ring[(s.force_start + k) % N2_FORCE_CAP];
                w_prev[fc.idx] = (int32_t)((uint32_t)w_prev[fc.idx] - fc.delta);
            }
        }
    } else {
        __builtin_memcpy(w_prev, h.w, sizeof(h.w));
    }

    n2_recompute_vor(w_prev, h.b, r0.x, r0.z, r0.spin);
    uint32_t *vor_u = (uint32_t *)r0.spin;
    for (int i = 0; i < BR_LAT_CELLS; i++) vor_u[i] ^= vor_res[i];
    n2_populate_surf_date(a.clock, s);
}
