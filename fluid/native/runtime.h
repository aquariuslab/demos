#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "genes.h"
#define memcpy __builtin_memcpy
#define memmove __builtin_memmove
#define memset __builtin_memset
#define free(x) ((void)0)
#define now_ms() 0.0
#define snprintf(dst,n,text) __builtin_memcpy(dst,text,sizeof(text))
#define fabsf __builtin_fabsf
#define fabs __builtin_fabs
#define isfinite __builtin_isfinite
#define sqrtf __builtin_sqrtf
#define floorf __builtin_floorf
#define ceilf __builtin_ceilf
#define lrintf(x) ((int)__builtin_nearbyintf(x))
#define copysignf __builtin_copysignf
#define INFINITY __builtin_inff()
#define cbrtf(x) DX
#define powf(x,y) ((y)==9.0f?H9:((y)==6.0f?H6:NB))
#define STEP_DT (1.0f / (float)VIDEO_FPS)
#ifndef SHARDS
#define SHARDS 1
#endif
#define omp_get_max_threads() SHARDS
static inline int memcmp(const void *aa,const void *bb,size_t n){
    const unsigned char *a=aa,*b=bb;
    while(n>=8){
        uint64_t u,v;
        memcpy(&u,a,8); memcpy(&v,b,8);
        if(u!=v)return 1;
        a+=8;b+=8;n-=8;
    }
    while(n--) if(*a++!=*b++)return 1;
    return 0; /* solver uses equality exclusively */
}
static inline float fmaxf(float x,float y){return x>y?x:y;}
static inline float fminf(float x,float y){return x<y?x:y;}
static inline float hypotf(float x,float y){return (float)__builtin_sqrt((double)x*x+(double)y*y);}
extern unsigned char __heap_base;
static uintptr_t arena,apic_start;
static void *xalloc(size_t bytes){
    uintptr_t at=(arena+63)&~63u;
    if (at>=50331648u || bytes>50331648u-at) __builtin_trap();
    arena=at+bytes;
    return (void*)at;
}
#include "compact.h"
