/* cavity_link.c: a whole visit as one qbit register, in the letters of a url.
 *
 * the words of the visit stand below the inputs of the same origin: bank origin * 10^14 + index, offset the word. the
 * inputs stand exactly as they do in the log. count, order and both folds are checked before anything is mounted, so a
 * fragment with one flipped bit is refused. 4,096 bytes are 5,462 characters. */
#include "cavity.h"
#include "qbit.h"

#define RADIX UINT64_C(1000000000000000)
#define ORIGIN UINT64_C(100000000000000)
#define HALF  UINT64_C(500000000000000)
enum { W_DATE = 1, W_WAY, W_SEED, W_DIAL = 8, W_VIEW = 16 };

static uint64_t reg[512] __attribute__((aligned(16)));
static const char LETTER[65] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

static int word_put(uint32_t origin, uint32_t index, uint64_t value) { return q_gate(Q_X, origin * ORIGIN + index, value); }

uint32_t link_write(const CavityVisit *v, uint32_t origin, char *out) {
    q_bind(reg);
    q_init(RADIX, 0, 0);
    int bad = word_put(origin, W_DATE, (uint64_t)(v->date + (int64_t)HALF)) | word_put(origin, W_WAY, v->dir < 0 ? 1u : 2u);
    for (uint32_t i = 0; i < 4; i++) bad |= word_put(origin, W_SEED + i, (uint32_t)(v->seed[i >> 1] >> (32u * (i & 1u))));
    for (uint32_t i = 0; i < 2; i++) bad |= word_put(origin, W_DIAL + i, v->dial[i]);
    for (uint32_t i = 0; i < CAVITY_VIEW; i++) if (v->view[i]) bad |= word_put(origin, W_VIEW + i, (uint64_t)((int64_t)v->view[i] + INT64_C(2147483648)));
    for (uint32_t r = 0; r < inputs_registers() && !bad; r++) {
        const uint64_t *s = inputs_log()[r] + 4;
        for (uint32_t i = 0; i < 254u && (s[2 * i] | s[2 * i + 1]) && !bad; i++) {
            if ((int64_t)(s[2 * i] % ORIGIN) - (int64_t)CAVITY_EPOCH >= v->date) break;
            bad |= q_gate(Q_X, s[2 * i], s[2 * i + 1]);
        }
    }
    const uint32_t bytes = 32u + 16u * (uint32_t)q_used();
    q_bind((void *)0);
    if (bad) return 0;
    const uint8_t *b = (const uint8_t *)reg;
    uint32_t n = 0;
    for (uint32_t i = 0; i < bytes; i += 3u) {
        const uint32_t w = ((uint32_t)b[i] << 16) | (i + 1u < bytes ? (uint32_t)b[i + 1u] << 8 : 0u) | (i + 2u < bytes ? b[i + 2u] : 0u);
        out[n++] = LETTER[w >> 18]; out[n++] = LETTER[(w >> 12) & 63u];
        if (i + 1u < bytes) out[n++] = LETTER[(w >> 6) & 63u];
        if (i + 2u < bytes) out[n++] = LETTER[w & 63u];
    }
    return n;
}

int32_t link_read(const char *in, uint32_t n, uint32_t origin, CavityVisit *v) {
    uint8_t *b = (uint8_t *)reg;
    uint32_t bytes = 0, hold = 0, bits = 0;
    __builtin_memset(reg, 0, sizeof reg);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t c = 0;
        while (c < 64u && LETTER[c] != in[i]) c++;
        if (c == 64u) return -1;
        hold = (hold << 6) | c; bits += 6u;
        if (bits >= 8u) { bits -= 8u; if (bytes == 4096u) return -1; b[bytes++] = (uint8_t)(hold >> bits); hold &= (1u << bits) - 1u; }
    }
    if (hold || bytes < 32u || (bytes & 15u)) return -1;
    /* the register is rebuilt from its sites by the kernel. anything the kernel would not have written is refused. */
    static uint64_t again[512] __attribute__((aligned(16)));
    q_bind(again);
    int bad = q_init(RADIX, 0, 0);
    for (uint32_t i = 0; i < (bytes - 32u) / 16u; i++) bad |= q_gate(Q_X, reg[4 + 2 * i], reg[5 + 2 * i]);
    q_bind((void *)0);
    for (uint32_t i = 0; i < 512u; i++) bad |= again[i] != reg[i];
    if (bad) return -2;
    CavityVisit t;
    __builtin_memset(&t, 0, sizeof t);
    uint32_t seen = 0;
    for (uint32_t i = 0; i < (bytes - 32u) / 16u; i++) {                          /* the words first, and only this origin's */
        const uint64_t bank = reg[4 + 2 * i], off = reg[5 + 2 * i], k = bank % ORIGIN;
        if (bank / ORIGIN != origin || k >= 64u) continue;
        if (k == W_DATE) { t.date = (int64_t)off - (int64_t)HALF; seen |= 1u; }
        else if (k == W_WAY) t.dir = off == 1u ? -1 : 1;
        else if (k >= W_SEED && k < W_SEED + 4) { if (off >> 32) return -3; t.seed[(k - W_SEED) >> 1] |= off << (32u * ((k - W_SEED) & 1u)); }
        else if (k >= W_DIAL && k < W_DIAL + 2) t.dial[k - W_DIAL] = (uint32_t)(off & 31u);
        else if (k >= W_VIEW && k < W_VIEW + CAVITY_VIEW) { if (off >> 32) return -3; t.view[k - W_VIEW] = (int32_t)((int64_t)off - INT64_C(2147483648)); }
    }
    if (!seen || !t.dir) return -3;
    inputs_cut(-(int64_t)CAVITY_EPOCH);
    for (uint32_t i = 0; i < (bytes - 32u) / 16u; i++) {
        const uint64_t bank = reg[4 + 2 * i], off = reg[5 + 2 * i], k = bank % ORIGIN;
        if (bank / ORIGIN != origin || k < 64u) continue;
        if (inputs_add((int64_t)k - (int64_t)CAVITY_EPOCH, (uint32_t)(off & 63u), off >> 9) != Q_OK) return -4;
    }
    *v = t;
    return 0;
}
