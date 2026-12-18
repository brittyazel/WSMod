// interval.c - something done once every so often (see interval.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "interval.h"

/// A clock that went back (it should not) starts a new interval instead of waiting for it to catch up.
bool wsmod_interval_due(WSModInterval* interval, const uint64_t now_ms, const uint64_t period_ms,
                        uint64_t* elapsed_ms) {
    if (!interval->started || now_ms < interval->since_ms) {
        interval->started = true;
        interval->since_ms = now_ms;
        return false;
    }
    const uint64_t elapsed = now_ms - interval->since_ms;
    if (elapsed < period_ms) {
        return false;
    }
    if (elapsed_ms) {
        *elapsed_ms = elapsed;
    }
    interval->since_ms = now_ms;
    return true;
}
