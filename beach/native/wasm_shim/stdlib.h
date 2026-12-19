#ifndef SOFTSPACE_BEACH_SHIM_STDLIB_H
#define SOFTSPACE_BEACH_SHIM_STDLIB_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void *malloc(size_t n);
void  free(void *p);
int   atoi(const char *s);
const char *getenv(const char *name);
unsigned long long strtoull(const char *s, char **endp, int base);
float strtof(const char *s, char **endp);
unsigned long strtoul(const char *s, char **endp, int base);

#ifdef __cplusplus
}
#endif

#endif
