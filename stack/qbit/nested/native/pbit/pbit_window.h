#ifndef PBIT_WINDOW_H
#define PBIT_WINDOW_H

#include "pbit_core.h"
#include <stddef.h>

/* Transport words through bank zero. The caller owns the input and the
   visitor's state. The reader owns the empty pbit slab during the visit.
   Keep the source unchanged. The callback may read the bank and must leave
   it unchanged. A nonzero callback result stops dispatch and rewinds the
   window. Callback effects stay with the caller. NULL means success. */
enum { PBIT_WINDOW_WORDS = 1024 };

typedef int (*PbitWordVisitor)(void *, uint32_t, uint64_t);
typedef int (*PbitStreamVisitor)(void *, size_t, uint64_t);

static inline int pbit_window_empty(void) {
    return !pbit_vault_count() && !pbit_undo_depth() &&
           !pbit_undo_overflow_count() && pbit_verify_vault();
}

static inline const char *pbit_window_walk(const uint64_t *src, uint32_t n,
        int reverse, PbitWordVisitor visit, void *ctx) {
    if (!visit || (!src && n) || n > PBIT_WINDOW_WORDS)
        return "invalid pbit window";
    if (!pbit_window_empty()) return "pbit requires an empty, intact slab";

    const uint32_t delta = 2;
    uint64_t seal[4];
    for (unsigned k = 0; k < 4; ++k) seal[k] = pbit_seal_word(k);
    const char *error = NULL;
    uint32_t written = 0;
    for (; written < n; ++written) {
        if (pbit_write(0, written, src[written], delta)) {
            error = "pbit window write failed";
            goto restore;
        }
    }
    if (pbit_undo_depth() != n || pbit_vault_count() != n ||
        pbit_undo_overflow_count() || !pbit_verify_vault()) {
        error = "pbit window integrity failure";
        goto restore;
    }
    for (uint32_t k = 0; k < n; ++k) {
        const uint32_t i = reverse ? n - 1 - k : k;
        uint32_t tag;
        const uint64_t word = pbit_probe_fast(0, i, &tag);
        if (tag != delta || word != src[i]) {
            error = "pbit window readback failed";
            break;
        }
        if (visit(ctx, i, word)) {
            error = "pbit visitor stopped";
            break;
        }
    }
restore:
    if (pbit_rewind(written) != (int32_t)written || !pbit_window_empty())
        return "pbit window rewind failed";
    for (unsigned k = 0; k < 4; ++k)
        if (pbit_seal_word(k) != seal[k]) return "pbit window seal changed";
    return error;
}

/* Visit one window in ascending order. Coordinates start at zero. */
static inline const char *pbit_visit_window(const uint64_t *src, uint32_t n,
        PbitWordVisitor visit, void *ctx) {
    return pbit_window_walk(src, n, 0, visit, ctx);
}

typedef struct {
    size_t first;
    PbitStreamVisitor visit;
    void *ctx;
} PbitStreamCursor;

static inline int pbit_stream_dispatch(void *cursor, uint32_t i, uint64_t word) {
    const PbitStreamCursor *c = (const PbitStreamCursor *)cursor;
    return c->visit(c->ctx, c->first + i, word);
}

/* Choose a window of 1..1024 words. The callback gets the original absolute
   index in ascending order, or descending order when reverse is nonzero. */
static inline const char *pbit_visit_stream(const uint64_t *src, size_t n,
        uint32_t width, int reverse, PbitStreamVisitor visit, void *ctx) {
    if (!visit || (!src && n) || !width || width > PBIT_WINDOW_WORDS ||
        n > SIZE_MAX / sizeof(*src)) return "invalid pbit stream";
    if (!n) return pbit_window_empty() ? NULL : "pbit requires an empty, intact slab";

    for (size_t left = n; left; ) {
        const uint32_t count = left < width ? (uint32_t)left : width;
        PbitStreamCursor cursor = {reverse ? left - count : n - left, visit, ctx};
        const char *error = pbit_window_walk(src + cursor.first, count, reverse,
                                              pbit_stream_dispatch, &cursor);
        if (error) return error;
        left -= count;
    }
    return NULL;
}

#endif
