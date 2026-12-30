// hook_cost - the CPU time each listener's callbacks take on the thread that renders (wsmod_d3d11_log_cost)
//
// In ticks of the time-stamp counter (rdtsc): a timer call per hook would cost as much as what it measures. Off, it
// costs a look at one bool.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_HOOK_COST_H
#define WSMOD_D3D11_HOOK_COST_H

#include "hook_state.h"

#include <x86intrin.h>

/// The sums since the last line in the log.
typedef struct {
    bool on; ///< wsmod_d3d11_log_cost was called.
    unsigned long long ticks[WSMOD_D3D11_MAX_LISTENERS];
    unsigned long long draws;
} WSModD3D11HookCost;

/// The one there is (hook_cost.c).
extern WSModD3D11HookCost wsmod_d3d11_hook_cost;

/// Call before a listener's callback.
///
/// @return The time now for wsmod_d3d11_hook_cost_end; 0 when it is off.
[[nodiscard]] static inline unsigned long long wsmod_d3d11_hook_cost_begin() {
    return wsmod_d3d11_hook_cost.on ? __rdtsc() : 0;
}

/// Call after it.
///
/// @param listener  The listener's number.
/// @param start     What wsmod_d3d11_hook_cost_begin returned.
static inline void wsmod_d3d11_hook_cost_end(const size_t listener, const unsigned long long start) {
    if (wsmod_d3d11_hook_cost.on) {
        wsmod_d3d11_hook_cost.ticks[listener] += __rdtsc() - start;
    }
}

/// Call for each of the game's draws, when it is on: counts it, and logs the sums every WSMOD_LOG_INTERVAL_MS.
void wsmod_d3d11_hook_cost_draw();

#endif
