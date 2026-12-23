/* cavity_shim.c: the three definitions a freestanding module owes its compiler, once for every core in it. */
#include <stddef.h>
#if defined(__wasm__)
#define THREE(op) __asm__ volatile("local.get %0\nlocal.get %1\nlocal.get %2\n" op : : "r"(d), "r"(s), "r"(n) : "memory")
__attribute__((used)) void *memcpy(void *restrict d, const void *restrict s, size_t n) { THREE("memory.copy 0, 0"); return d; }
__attribute__((used)) void *memmove(void *d, const void *s, size_t n) { THREE("memory.copy 0, 0"); return d; }
__attribute__((used)) void *memset(void *d, int s, size_t n) { THREE("memory.fill 0"); return d; }
#else
typedef int cavity_shim_is_for_the_module;
#endif
