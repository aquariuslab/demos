#ifndef SOFTSPACE_BEACH_SHIM_TIME_H
#define SOFTSPACE_BEACH_SHIM_TIME_H

#include <stdint.h>

#define CLOCK_MONOTONIC 1

struct timespec {
    int64_t tv_sec;
    long    tv_nsec;
};

static inline int clock_gettime(int clk, struct timespec *ts) {
    (void)clk;
    if (ts) {
        ts->tv_sec = 0;
        ts->tv_nsec = 0;
    }
    return 0;
}

#endif
