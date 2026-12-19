// Small portability layer: threads with explicit stack size, sleeping. Same code on x86-64 Linux (host test) and Switch (libnx/newlib).
#pragma once
#include <pthread.h>
#include <cstdio>
#include <time.h>
#include <cstddef>

inline bool g3_spawn(void* (*fn)(void*), void* arg, size_t stackSize = 4u << 20) {
    pthread_attr_t a; pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, stackSize);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    pthread_t t; const int rc = pthread_create(&t, &a, fn, arg);
    pthread_attr_destroy(&a);
    if (rc) fprintf(stderr, "[thread] pthread_create(stack %zu KB) failed rc=%d\n", stackSize >> 10, rc);
    return rc == 0;
}
inline void g3_sleep_us(unsigned us) { timespec ts{(time_t)(us / 1000000), (long)(us % 1000000) * 1000}; nanosleep(&ts, nullptr); }
inline void g3_yield() { g3_sleep_us(50); }
