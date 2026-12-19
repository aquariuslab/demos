#pragma once
// A moving wave changes the depth available to a splash. Split its
// support into two colors. Read only the four adjacent columns of
// the other color and move equal volume within this color. Reverse
// the colors and the visitor order on the way back.
/* The dent of one cell before the zero-sum correction. Returns 0 for a
 * cell outside the splash or under 5 cm of surrounding water. */
static inline int ss_rev_splash_cell(const BrLatP *L, const BrRipple *r,
                                     int x, int z, int32_t *dent) {
    const float rad = 0.32f;
    const float amp = 1.1f * r->amp;
    const float px = L->x0 + ((float)x + 0.5f) * BR_LAT_DX - r->x;
    const float pz = L->z0 + ((float)z + 0.5f) * BR_LAT_DX - r->z;
    const float q = (px * px + pz * pz) / (rad * rad);
    if (q > 9.0f) return 0;
    const int32_t *w = L->w + z * BR_LAT_NX + x;
    const int64_t opposite = (int64_t)w[-1] + w[1] + w[-BR_LAT_NX] + w[BR_LAT_NX];
    const int32_t depth = (int32_t)(opposite / 4);
    if (depth < 209715) return 0;
    const float lim = (float)depth * (0.4f / BR_LAT_Q);
    const float a = (amp < lim) ? amp : lim;
    *dent = (int32_t)(-a * (1.0f - q) * expf(-q) * BR_LAT_Q);
    return 1;
}

/* Add (sign > 0) or remove (sign < 0) one splash. Returns the number of
 * cells it covers. Zero cells means nothing was written. Both scans visit
 * the cells in the same order, so the remainder of the zero-sum correction
 * lands on the same cells in either direction. */
static uint32_t ss_rev_color(BrLattice *H, const BrRipple *r, int sign, int parity) {
    const BrLatP *L = &H->p;
    const float rad = 0.32f;
    int x0 = (int)((r->x - 3.0f * rad - L->x0) * BR_LAT_INV_DX);
    int x1 = (int)((r->x + 3.0f * rad - L->x0) * BR_LAT_INV_DX) + 1;
    int z0 = (int)((r->z - 3.0f * rad - L->z0) * BR_LAT_INV_DX);
    int z1 = (int)((r->z + 3.0f * rad - L->z0) * BR_LAT_INV_DX) + 1;
    if (x0 < 1) x0 = 1;
    if (z0 < 1) z0 = 1;
    if (x1 > BR_LAT_NX - 2) x1 = BR_LAT_NX - 2;
    if (z1 > BR_LAT_NZ - 2) z1 = BR_LAT_NZ - 2;

    int64_t sum = 0, n = 0;
    for (int z = z0; z <= z1; z++) {
        for (int x = x0 + ((x0 ^ z ^ parity) & 1); x <= x1; x += 2) {
            int32_t v;
            if (!ss_rev_splash_cell(L, r, x, z, &v)) continue;
            sum += v;
            n++;
        }
    }
    if (n <= 0) return 0u;
    const int64_t corr = sum / n;
    int64_t rem = sum - corr * n;
    for (int z = z0; z <= z1; z++) {
        for (int x = x0 + ((x0 ^ z ^ parity) & 1); x <= x1; x += 2) {
            int32_t v;
            if (!ss_rev_splash_cell(L, r, x, z, &v)) continue;
            int64_t c = corr;
            if (rem > 0) { c += 1; rem -= 1; } else if (rem < 0) { c -= 1; rem += 1; }
            const uint32_t d = (uint32_t)(int32_t)((int64_t)v - c);
            const int idx = z * BR_LAT_NX + x;
            H->w[idx] = (int32_t)((uint32_t)H->w[idx] + ((sign > 0) ? d : 0u - d));
        }
    }
    return (uint32_t)n;
}

static uint32_t ss_rev_splash(BrLattice *H, const BrRipple *r, int sign) {
    const int first = sign < 0;
    const uint32_t n = ss_rev_color(H, r, sign, first);
    return n + ss_rev_color(H, r, sign, first ^ 1);
}

static void ss_rev_apply_impulse_at(BrLattice *H, int32_t step, int sign) {
    for (uint32_t k = 0; k < g_rev_imp_n; k++) {
        const SsRevImpulse *imp = &g_rev_imp[sign > 0 ? k : g_rev_imp_n - 1 - k];
        if (imp->step == step) ss_rev_splash(H, &imp->ripple, sign);
    }
}

/* Admission, unchanged in what it accepts: the same born window, the same
 * weight test, the same two duplicate checks, the same 32 slots. */
static void ss_rev_inject_due(BrLattice *H, const BrWorldState *ws, int exact_only) {
    if (g_rev_imp_n >= (uint32_t)SS_REV_IMP_MAX_SLOTS) return;
    const BrLatView lv = { H->rec, H->p.x0, H->p.z0 };
    for (uint32_t i = 0u; i < ws->n_ripples && i < BR_MAX_RIPPLES; i++) {
        if (g_rev_imp_n >= (uint32_t)SS_REV_IMP_MAX_SLOTS) break;
        const BrRipple *r = &ws->ripples[i];
        const int32_t born = (int32_t)floorf(r->t0 * BR_LAT_RATE + 0.5f);
        if (born >= g_rev_anchor.anchor_clock) continue;
        if (born > H->clock || H->clock - born > 60) continue;
        if (exact_only && born != H->clock) continue;
        if (br_lat_weight(&lv, r->x, r->z) <= 0.0f) continue;
        if (br_lat_injected(H, r) || ss_rev_ripple_recorded(r)) continue;
        if (!ss_rev_splash(H, r, +1)) continue;

        SsRevImpulse *slot = &g_rev_imp[g_rev_imp_n];
        slot->step = H->clock;
        slot->ripple = *r;
        g_rev_imp_n++;
        H->inj[H->n_inj & 31u] = *r;
        H->n_inj++;
    }
}
