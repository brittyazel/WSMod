// clock.c - the performance counter (see clock.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "clock.h"

#include <windows.h>

#include <stdatomic.h>

/// Reads QueryPerformanceCounter.
int64_t wsmod_clock_ticks() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

/// The counter's frequency is fixed at boot: read once, by whichever thread first needs it.
double wsmod_clock_ms(const int64_t ticks) {
    static atomic_llong frequency;
    int64_t per_second = atomic_load_explicit(&frequency, memory_order_relaxed);
    if (per_second == 0) {
        LARGE_INTEGER read;
        QueryPerformanceFrequency(&read);
        per_second = read.QuadPart;
        atomic_store_explicit(&frequency, per_second, memory_order_relaxed);
    }
    return (double)ticks * 1000.0 / (double)per_second;
}
