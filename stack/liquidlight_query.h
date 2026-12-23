/*
 * liquidlight_query.h: the bounded K-step observer query, written once in the common subset of ISO C11
 * and Metal Shading Language. The C11 core includes this file directly; the Metal harness compiles the
 * identical text at run time (define LLQ_MSL before inclusion). Integer arithmetic only: every operation
 * is exact on arm64, wasm32 and the Apple GPU, so parity is a property of the text, checked by digest.
 *
 * One query reads at most LL_STEP_BUDGET = 12 Layer-2 records:
 *   8 fine cells (the pixel's own column, one per depth slab, front to back),
 *   1 coarse cell (scattering lobe tap at hierarchy level 4),
 *   1 plate texel (direct floor tap) or 3 plate texels (one per channel under refractive dispersion).
 */
#ifndef LIQUIDLIGHT_QUERY_H
#define LIQUIDLIGHT_QUERY_H

#ifdef LLQ_MSL
typedef uint ll_u32;
typedef int  ll_i32;
#define LLQ_BUF(T) const device T *
#define LLQ_TABLE(T, name, n) constant T name[n]
#define LLQ_FN static inline
#else
#include <stdint.h>
typedef uint32_t ll_u32;
typedef int32_t  ll_i32;
#define LLQ_BUF(T) const T *
#define LLQ_TABLE(T, name, n) static const T name[n]
#define LLQ_FN static inline
#endif

#include "liquidlight_tables.h"

/* Frame constants shared by every query of one display opportunity (all fields 32-bit). */
typedef struct {
    ll_u32 width, height;      /* observer lattice in device pixels                          */
    ll_u32 cell_shift;         /* log2 device pixels per fine lateral cell                   */
    ll_u32 fine_u, fine_v;     /* fine columns                                               */
    ll_u32 fine_off;           /* cell index of the first fine cell                          */
    ll_u32 lobe_u, lobe_v;     /* columns at hierarchy level 4                               */
    ll_u32 lobe_off;           /* cell index of the first level-4 cell                       */
    ll_u32 lobe_shift;         /* Lu - 4                                                     */
    ll_u32 plate_bits;         /* Lp                                                         */
    ll_u32 plate_su, plate_sv; /* pixel-to-texel scale, Q16: floor(2^(Lp+16) / W), .. / H    */
    ll_u32 e0[3];              /* base irradiance of the reference surface, Q4.8             */
    ll_i32 light[3];           /* direction toward the key light, Q7 (lateral u, v, viewer)  */
    ll_i32 halfv[3];           /* half vector between key light and viewer, Q7               */
    ll_u32 key[3];             /* key light radiance, 65535 = display full scale             */
    ll_u32 env_lo[3];          /* environment radiance toward the lower hemisphere           */
    ll_u32 env_hi[3];          /* environment radiance toward the upper hemisphere           */
    ll_u32 floor_a[3];         /* reference-surface albedo, checker phase A (0..255)         */
    ll_u32 floor_b[3];         /* checker phase B                                            */
    ll_u32 floor_line[3];      /* grid line                                                  */
    ll_u32 floor_period_shift; /* grid period is 1 << shift device pixels                    */
    ll_u32 disp[3];            /* dispersion gain per channel, Q8                            */
    ll_u32 defl_max;           /* bound of the accumulated deflection, Q4 device pixels      */
} LlQueryFrame;

/* Query result. Words 0 and 1 carry the 63 audited observer bits; word 2 carries ledger data. */
typedef struct {
    ll_u32 w0; /* R[9:0] | G[19:10] | B[29:20] | sharp << 30 | multi << 31                    */
    ll_u32 w1; /* dependency cell[11:0] | caustic sector mask[19:12] | floor sensitivity[31:20] */
    ll_u32 w2; /* dependency valid[0] | steps[4:1] | matter[5] | column transmittance R, G, B[31:8] */
} LlSample;

#define LLQ_SHARP 0x40000000u
#define LLQ_MULTI 0x80000000u

LLQ_FN ll_i32 llq_sext8(ll_u32 v) {
    return (ll_i32)((v & 255u) ^ 128u) - 128;
}

/* floor(v / 2^n) for either sign; n in 1..30 */
LLQ_FN ll_i32 llq_asr(ll_i32 v, ll_u32 n) {
    if (v >= 0) return (ll_i32)((ll_u32)v >> n);
    return -(ll_i32)((((ll_u32)(-v)) + ((1u << n) - 1u)) >> n);
}

LLQ_FN ll_i32 llq_clampi(ll_i32 v, ll_i32 lo, ll_i32 hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

LLQ_FN ll_u32 llq_minu(ll_u32 a, ll_u32 b) {
    return a < b ? a : b;
}

/* Coverage (0..255) of one cell at pixel offset (xq, yq), where xq = 2 i - (b - 1) for pixel i of a
 * b-pixel cell. m0, m4, m5, m6 are the mantissa fields of lanes 0, 4, 5, 6; regime is the 2-bit field. */
LLQ_FN ll_u32 llq_coverage(ll_u32 regime, ll_u32 m0, ll_u32 m4, ll_u32 m5, ll_u32 m6,
                           ll_i32 xq, ll_i32 yq, ll_u32 cell_shift) {
    if (regime == 3u) return 255u;
    if (regime == 1u) {
        ll_i32 d = llq_sext8(m5 >> 8);
        ll_i32 e = llq_sext8(m6);
        ll_i32 cov = (ll_i32)(m0 & 255u) + llq_asr(d * xq + e * yq, cell_shift - 1u);
        return (ll_u32)llq_clampi(cov, 0, 255);
    }
    if (regime == 2u) {
        ll_i32 bc = (ll_i32)(1u << cell_shift);
        ll_i32 a = llq_sext8(m4), b = llq_sext8(m4 >> 8);
        ll_i32 c = llq_sext8(m5), d = llq_sext8(m5 >> 8);
        ll_i32 e = llq_sext8(m6), f = llq_sext8(m6 >> 8);
        ll_i32 q = a * xq * xq + b * xq * yq + c * yq * yq + bc * (d * xq + e * yq) + bc * bc * f;
        ll_u32 amp = (m0 >> 16) & 127u;
        return q <= 0 ? (amp * 2u + (amp >> 6)) : 0u;
    }
    return 0u;
}

LLQ_FN ll_u32 llq_plate_index(LLQ_BUF(LlQueryFrame) fr, ll_u32 x, ll_u32 y) {
    ll_u32 i = (x * fr->plate_su) >> 16;
    ll_u32 j = (y * fr->plate_sv) >> 16;
    return (j << fr->plate_bits) | i;
}

LLQ_FN ll_u32 llq_plate_sector(LLQ_BUF(LlQueryFrame) fr, ll_u32 texel) {
    ll_u32 i = texel & ((1u << fr->plate_bits) - 1u);
    ll_u32 j = texel >> fr->plate_bits;
    return (i >> (fr->plate_bits - 2u)) + 4u * (j >> (fr->plate_bits - 1u));
}

/* The observer query. cells: 8 lanes per cell, all hierarchy levels. plate: 4 lanes per texel.
 * hil4: 2048 level-4 Hilbert keys indexed by (slab << 8) | (v4 << 4) | u4. */
LLQ_FN LlSample llq_observe(LLQ_BUF(LlQueryFrame) fr, LLQ_BUF(ll_u32) cells, LLQ_BUF(ll_u32) plate,
                            LLQ_BUF(ll_u32) hil4, ll_u32 x, ll_u32 y) {
    const ll_u32 cs = fr->cell_shift;
    const ll_u32 bcm = (1u << cs) - 1u;
    const ll_u32 cu = x >> cs, cv = y >> cs;
    const ll_i32 xq = 2 * (ll_i32)(x & bcm) - (ll_i32)bcm;
    const ll_i32 yq = 2 * (ll_i32)(y & bcm) - (ll_i32)bcm;
    ll_u32 tr = 65535u, tg = 65535u, tb = 65535u; /* transmittance toward the observer, Q16 */
    ll_u32 lr = 0u, lg = 0u, lb = 0u;             /* radiance, 65535 = display full scale   */
    ll_i32 du = 0, dv = 0;                         /* accumulated refractive deflection, Q4  */
    ll_u32 steps = 0u, flags = 0u, matter = 0u;
    ll_i32 amb_slab = -1;
    ll_u32 wr = 0u, wg = 0u, wb = 0u;              /* scattering lobe weights                */
    const ll_u32 base = (fr->fine_off + ((cv * fr->fine_u + cu) << 3)) * 8u;

    for (ll_u32 s = 0u; s < 8u; s++) {
        const ll_u32 o = base + (s << 3);
        const ll_u32 l7 = cells[o + 7u];
        const ll_u32 regime = (l7 >> 4) & 3u;
        steps++;
        if (regime == 0u) continue;
        const ll_u32 m0 = cells[o] & 0x7FFFFFu, m1 = cells[o + 1u] & 0x7FFFFFu;
        const ll_u32 m2 = cells[o + 2u] & 0x7FFFFFu, m3 = cells[o + 3u] & 0x7FFFFFu;
        const ll_u32 m4 = cells[o + 4u] & 0x7FFFFFu, m5 = cells[o + 5u] & 0x7FFFFFu;
        const ll_u32 m6 = cells[o + 6u] & 0x7FFFFFu;
        const ll_u32 cov = llq_coverage(regime, m0, m4, m5, m6, xq, yq, cs);
        if (cov == 0u) continue;
        matter = 1u;
        if (regime == 2u) flags |= LLQ_SHARP;

        const ll_u32 eta = m2 & 255u, sigma = (m2 >> 8) & 255u, lens = (m2 >> 16) & 15u;
        const ll_u32 vlev = ((m1 >> 16) & 127u) >> 4;
        ll_i32 nu = llq_sext8(m3), nv = llq_sext8(m3 >> 8);
        if (regime == 2u && lens != 0u) {
            /* resolved droplet: the local normal follows the conic gradient (lens) */
            const ll_i32 bc = (ll_i32)(bcm + 1u);
            const ll_i32 a = llq_sext8(m4), b = llq_sext8(m4 >> 8);
            const ll_i32 c = llq_sext8(m5), d = llq_sext8(m5 >> 8);
            const ll_i32 e = llq_sext8(m6);
            const ll_i32 gx = 2 * a * xq + b * yq + bc * d, gy = b * xq + 2 * c * yq + bc * e;
            nu = llq_clampi(nu + (lens > 1u ? llq_asr(gx, lens - 1u) : gx), -127, 127);
            nv = llq_clampi(nv + (lens > 1u ? llq_asr(gy, lens - 1u) : gy), -127, 127);
        }
        const ll_i32 nz = (ll_i32)LLQ_NZ[(ll_u32)(nu * nu + nv * nv) >> 7];
        const ll_u32 fres = eta != 0u ? (10u + ((245u * LLQ_POW5[nz]) >> 8)) : 0u;
        const ll_i32 ndh = llq_clampi(llq_asr(nu * fr->halfv[0] + nv * fr->halfv[1] + nz * fr->halfv[2], 7u), 0, 127);
        const ll_i32 ndl = llq_clampi(llq_asr(nu * fr->light[0] + nv * fr->light[1] + nz * fr->light[2], 7u), 0, 127);
        const ll_u32 lobe = (LLQ_SPEC[vlev * 128u + (ll_u32)ndh] * LLQ_GAIN[vlev]) >> 8;
        const ll_u32 et = (ll_u32)llq_clampi(127 - nv, 0, 254);

        /* per-channel surface response, then front-to-back composition */
        {
            ll_u32 env = (fr->env_lo[0] * (254u - et) + fr->env_hi[0] * et) / 254u;
            ll_u32 sh = (fres * (env + ((fr->key[0] * lobe) >> 8))) >> 8;
            sh += (sigma * (((fr->key[0] >> 2) * (ll_u32)ndl) >> 7)) >> 8;
            sh += ((m3 >> 16) & 31u) * 2048u;
            sh = llq_minu(sh, 65535u);
            lr += (tr * ((cov * sh) / 255u)) >> 16;
            if (sigma != 0u && amb_slab < 0) wr = (tr >> 8) * ((cov * sigma) >> 8);
            ll_u32 t = LLQ_EXP2[(m0 >> 8) & 255u];
            if (regime == 2u) t = (t * (255u - fres)) / 255u;   /* consolidated cells carry interface loss in tau */
            tr = (tr * (((255u - cov) * 65535u + cov * t) / 255u)) >> 16;
        }
        {
            ll_u32 env = (fr->env_lo[1] * (254u - et) + fr->env_hi[1] * et) / 254u;
            ll_u32 sh = (fres * (env + ((fr->key[1] * lobe) >> 8))) >> 8;
            sh += (sigma * (((fr->key[1] >> 2) * (ll_u32)ndl) >> 7)) >> 8;
            sh += ((m4 >> 16) & 31u) * 2048u;
            sh = llq_minu(sh, 65535u);
            lg += (tg * ((cov * sh) / 255u)) >> 16;
            if (sigma != 0u && amb_slab < 0) wg = (tg >> 8) * ((cov * sigma) >> 8);
            ll_u32 t = LLQ_EXP2[m1 & 255u];
            if (regime == 2u) t = (t * (255u - fres)) / 255u;   /* consolidated cells carry interface loss in tau */
            tg = (tg * (((255u - cov) * 65535u + cov * t) / 255u)) >> 16;
        }
        {
            ll_u32 env = (fr->env_lo[2] * (254u - et) + fr->env_hi[2] * et) / 254u;
            ll_u32 sh = (fres * (env + ((fr->key[2] * lobe) >> 8))) >> 8;
            sh += (sigma * (((fr->key[2] >> 2) * (ll_u32)ndl) >> 7)) >> 8;
            sh += ((m5 >> 16) & 31u) * 2048u;
            sh = llq_minu(sh, 65535u);
            lb += (tb * ((cov * sh) / 255u)) >> 16;
            if (sigma != 0u && amb_slab < 0) wb = (tb >> 8) * ((cov * sigma) >> 8);
            ll_u32 t = LLQ_EXP2[(m1 >> 8) & 255u];
            if (regime == 2u) t = (t * (255u - fres)) / 255u;   /* consolidated cells carry interface loss in tau */
            tb = (tb * (((255u - cov) * 65535u + cov * t) / 255u)) >> 16;
        }
        if (sigma != 0u && amb_slab < 0) amb_slab = (ll_i32)s;
        if (eta != 0u) {
            du += llq_asr((ll_i32)(cov * eta) * nu, 13u);
            dv += llq_asr((ll_i32)(cov * eta) * nv, 13u);
        }
        if ((tr | tg | tb) == 0u) break;
    }

    /* scattering lobe: one consolidated tap of the level-4 ancestor of the first scattering cell */
    ll_u32 dep = 0u, has_dep = 0u;
    if (amb_slab >= 0) {
        const ll_u32 u4 = cu >> fr->lobe_shift, v4 = cv >> fr->lobe_shift;
        const ll_u32 o = (fr->lobe_shift == 0u
            ? (fr->lobe_off + (((v4 * fr->lobe_u + u4) << 3) | (ll_u32)amb_slab))
            : (fr->lobe_off + ((ll_u32)amb_slab * fr->lobe_v + v4) * fr->lobe_u + u4)) * 8u;
        const ll_u32 c0 = cells[o] & 0x7FFFFFu, c2 = cells[o + 2u] & 0x7FFFFFu;
        const ll_u32 calpha = c0 & 255u, csigma = (c2 >> 8) & 255u;
        steps++;
        {
            ll_u32 amb = (calpha * (((csigma * (fr->key[0] >> 4)) >> 8) + ((cells[o + 3u] >> 16) & 31u) * 2048u)) >> 8;
            lr += (wr * llq_minu(amb, 65535u)) >> 16;
            amb = (calpha * (((csigma * (fr->key[1] >> 4)) >> 8) + ((cells[o + 4u] >> 16) & 31u) * 2048u)) >> 8;
            lg += (wg * llq_minu(amb, 65535u)) >> 16;
            amb = (calpha * (((csigma * (fr->key[2] >> 4)) >> 8) + ((cells[o + 5u] >> 16) & 31u) * 2048u)) >> 8;
            lb += (wb * llq_minu(amb, 65535u)) >> 16;
        }
        dep = hil4[((ll_u32)amb_slab << 8) | (v4 << 4) | u4] & 0xFFFu;
        has_dep = 1u;
    }

    /* reference surface: albedo pattern times caustic-plate irradiance, seen through the column */
    ll_u32 mask = 0u, khat = 0u;
    if ((tr | tg | tb) != 0u) {
        const ll_i32 dm = (ll_i32)fr->defl_max;
        ll_u32 er, eg, eb;
        ll_u32 fx = x, fy = y;
        du = llq_clampi(du, -dm, dm);
        dv = llq_clampi(dv, -dm, dm);
        if (du == 0 && dv == 0) {
            const ll_u32 t = llq_plate_index(fr, x, y) * 4u;
            er = (plate[t] & 0xFFFu) ^ fr->e0[0];
            eg = (plate[t + 1u] & 0xFFFu) ^ fr->e0[1];
            eb = (plate[t + 2u] & 0xFFFu) ^ fr->e0[2];
            steps += 1u;
        } else {
            const ll_i32 wmax = (ll_i32)fr->width - 1, hmax = (ll_i32)fr->height - 1;
            ll_u32 px, py, t;
            px = (ll_u32)llq_clampi((ll_i32)x + llq_asr(llq_asr(du * (ll_i32)fr->disp[0], 8u), 4u), 0, wmax);
            py = (ll_u32)llq_clampi((ll_i32)y + llq_asr(llq_asr(dv * (ll_i32)fr->disp[0], 8u), 4u), 0, hmax);
            t = llq_plate_index(fr, px, py);
            er = (plate[t * 4u] & 0xFFFu) ^ fr->e0[0];
            mask |= 1u << llq_plate_sector(fr, t);
            px = (ll_u32)llq_clampi((ll_i32)x + llq_asr(llq_asr(du * (ll_i32)fr->disp[1], 8u), 4u), 0, wmax);
            py = (ll_u32)llq_clampi((ll_i32)y + llq_asr(llq_asr(dv * (ll_i32)fr->disp[1], 8u), 4u), 0, hmax);
            fx = px; fy = py;
            t = llq_plate_index(fr, px, py);
            eg = (plate[t * 4u + 1u] & 0xFFFu) ^ fr->e0[1];
            mask |= 1u << llq_plate_sector(fr, t);
            px = (ll_u32)llq_clampi((ll_i32)x + llq_asr(llq_asr(du * (ll_i32)fr->disp[2], 8u), 4u), 0, wmax);
            py = (ll_u32)llq_clampi((ll_i32)y + llq_asr(llq_asr(dv * (ll_i32)fr->disp[2], 8u), 4u), 0, hmax);
            t = llq_plate_index(fr, px, py);
            eb = (plate[t * 4u + 2u] & 0xFFFu) ^ fr->e0[2];
            mask |= 1u << llq_plate_sector(fr, t);
            steps += 3u;
            flags |= LLQ_MULTI;
        }
        {
            const ll_u32 pm = (1u << fr->floor_period_shift) - 1u;
            const ll_u32 line = ((fx & pm) < 2u || (fy & pm) < 2u) ? 1u : 0u;
            const ll_u32 chk = ((fx >> fr->floor_period_shift) ^ (fy >> fr->floor_period_shift)) & 1u;
            const ll_u32 ar = line != 0u ? fr->floor_line[0] : (chk != 0u ? fr->floor_a[0] : fr->floor_b[0]);
            const ll_u32 ag = line != 0u ? fr->floor_line[1] : (chk != 0u ? fr->floor_a[1] : fr->floor_b[1]);
            const ll_u32 ab = line != 0u ? fr->floor_line[2] : (chk != 0u ? fr->floor_a[2] : fr->floor_b[2]);
            const ll_u32 kr = (tr * ar) / 255u, kg = (tg * ag) / 255u, kb = (tb * ab) / 255u;
            lr += (kr * er) >> 8;
            lg += (kg * eg) >> 8;
            lb += (kb * eb) >> 8;
            khat = ((kr * 15u + 65534u) / 65535u) | (((kg * 15u + 65534u) / 65535u) << 4)
                 | (((kb * 15u + 65534u) / 65535u) << 8);
        }
    }

    LlSample out;
    out.w0 = llq_minu(lr >> 6, 1023u) | (llq_minu(lg >> 6, 1023u) << 10) | (llq_minu(lb >> 6, 1023u) << 20) | flags;
    out.w1 = dep | (mask << 12) | (khat << 20);
    out.w2 = has_dep | (steps << 1) | (matter << 5) | ((tr >> 8) << 8) | ((tg >> 8) << 16) | ((tb >> 8) << 24);
    return out;
}

#endif /* LIQUIDLIGHT_QUERY_H */
