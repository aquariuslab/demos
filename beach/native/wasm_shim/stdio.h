#ifndef SOFTSPACE_BEACH_SHIM_STDIO_H
#define SOFTSPACE_BEACH_SHIM_STDIO_H

#include <stdint.h>

typedef struct { int dummy; } FILE;

static inline FILE *fopen(const char *p, const char *m) { (void)p; (void)m; return NULL; }
static inline int fclose(FILE *f) { (void)f; return 0; }
static inline char *fgets(char *s, int n, FILE *f) { (void)s; (void)n; (void)f; return NULL; }
static inline int fscanf(FILE *f, const char *fmt, ...) { (void)f; (void)fmt; return 0; }
static inline size_t fread(void *p, size_t sz, size_t nm, FILE *f) { (void)p; (void)sz; (void)nm; (void)f; return 0; }
static inline int printf(const char *fmt, ...) { (void)fmt; return 0; }
static inline int snprintf(char *s, size_t n, const char *fmt, ...) {
    (void)fmt;
    if (s && n > 0) s[0] = '\0';
    return 0;
}

#endif
