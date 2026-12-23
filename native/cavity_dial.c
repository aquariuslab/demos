/* cavity_dial.c: the instrument of the paper over any counts.
 *
 * theorem 4 of hyper-organization via bijective abilitesophi: the least number of calls that returns the shannon entropy
 * of N labels within eps bits is of the order of sqrt(N/eps) + (ln N)/eps. the dial is the paper's: one hand on a circle
 * of length 4 ln N in M bins, M the least multiple of four at or above 160 ln N / (eps ln 2). a look lets the hand fall by
 * the bin law of the ideal target, and which bin it falls in is a function of the date.
 *
 * plain double arithmetic, + - * / and sqrt only: the same bits on every build. */
#include "cavity.h"

#define LN2 0.69314718055994530942
#define PI_ 3.14159265358979323846

double dial_log2(uint32_t n) {
    if (n < 2u) return 0.;
    int e = 31 - __builtin_clz(n);
    double m = (double)n / (double)(UINT32_C(1) << e);
    if (m > 1.4142135623730951) { m *= 0.5; e++; }
    const double s = (m - 1.) / (m + 1.), q = s * s;
    double t = 1. / 21.;
    for (int k = 19; k > 0; k -= 2) t = t * q + 1. / (double)k;
    return (double)e + 2. * s * t / LN2;
}
static double sin_pi(double x) {                        /* sin(pi x), |x| <= 1/2 */
    const double a = PI_ * x, q = a * a;
    return a * (1. - q / 6. * (1. - q / 20. * (1. - q / 42. * (1. - q / 72. * (1. - q / 110. * (1. - q / 156. * (1. - q / 210.)))))));
}
static uint32_t above(double x) { const uint32_t n = (uint32_t)x; return (double)n < x ? n + 1u : n; }

uint32_t dial_bins(uint32_t labels_log2, uint32_t eps_log2) {
    const double ln_n = (double)labels_log2 * LN2, m = 160. * ln_n * (double)(UINT32_C(1) << eps_log2) / LN2;
    return (above(m * (1. - 1e-14)) + 3u) & ~3u;
}
uint32_t dial_price(uint32_t labels_log2, uint32_t eps_log2) {
    const double n = (double)(UINT32_C(1) << labels_log2), e = (double)(UINT32_C(1) << eps_log2);
    return above((__builtin_sqrt(n * e) + (double)labels_log2 * LN2 * e) * (1. - 1e-14));
}

void dial_look(const uint32_t *counts, uint32_t labels_log2, uint32_t total, uint32_t eps_log2, uint64_t key, CavityReading *out) {
    const uint32_t labels = UINT32_C(1) << labels_log2;
    double s = 0.;
    for (uint32_t i = 0; i < labels; i++) if (counts[i] > 1u) s += (double)counts[i] * dial_log2(counts[i]);
    s = total > 1u ? dial_log2(total) - s / (double)total : 0.;
    if (s < 0.) s = 0.;
    const uint32_t M = dial_bins(labels_log2, eps_log2);
    const double full = 4. * (double)labels_log2, x = (double)M * s / full;            /* bits and nats divide out */
    const int64_t at = (int64_t)x;
    const double d = x - (double)at, top = sin_pi(d > 0.5 ? 1. - d : d);
    key += UINT64_C(0x9E3779B97F4A7C15);
    key = (key ^ (key >> 30)) * UINT64_C(0xBF58476D1CE4E5B9); key = (key ^ (key >> 27)) * UINT64_C(0x94D049BB133111EB); key ^= key >> 31;
    double u = (double)(key >> 11) / 9007199254740992.;
    int64_t bin = d > 0.5 ? at + 1 : at;
    for (int32_t j = 0; j < 4096 && top > 0.; j++) {                                   /* the bins in order of their distance */
        const int64_t y = d <= 0.5 ? (j & 1 ? at + (j + 1) / 2 : at - j / 2) : (j & 1 ? at - (j - 1) / 2 : at + 1 + j / 2);
        const double q = top / ((double)M * sin_pi((x - (double)y) / (double)M)), p = q * q;
        bin = y;
        if ((u -= p) < 0.) break;
    }
    if (bin < 0) bin = 0;                                                              /* the nearest point of the allowed arc */
    if (bin > (int64_t)(M / 4u)) bin = M / 4u;
    out->exact = s; out->read = (double)bin * full / (double)M; out->bin = (uint32_t)bin; out->bins = M; out->price = dial_price(labels_log2, eps_log2);
}
