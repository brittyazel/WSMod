// hook_cost.c - adding up and logging what the listeners take (see hook_cost.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hook_cost.h"

#include "../../log.h"
#include "../../../utils/interval.h"

#include <stdio.h>

WSModD3D11HookCost wsmod_d3d11_hook_cost;
// since when: ticks are turned into milliseconds against the tick count
static unsigned long long g_start_tsc;
static ULONGLONG g_start_ms;

/// Every WSMOD_LOG_INTERVAL_MS: how much of the time the listeners took.
static void log_sums() {
    const ULONGLONG now_ms = GetTickCount64();
    const unsigned long long now_tsc = __rdtsc();
    if (!g_start_ms) {
        g_start_ms = now_ms;
        g_start_tsc = now_tsc;
        return;
    }
    if (now_ms - g_start_ms < WSMOD_LOG_INTERVAL_MS) {
        return;
    }
    const double seconds = (double)(now_ms - g_start_ms) / 1000.0;
    const double ticks_per_ms = (double)(now_tsc - g_start_tsc) / (seconds * 1000.0);
    char line[512];
    int used = snprintf(line, sizeof line, "d3d11: CPU time in the features' hooks, a second (of the thread that "
                        "renders): ");
    double total = 0;
    for (size_t i = 0; i < wsmod_d3d11_hook_state.count && used > 0 && (size_t)used < sizeof line; i++) {
        const double ms = (double)wsmod_d3d11_hook_cost.ticks[i] / ticks_per_ms / seconds;
        total += ms;
        used += snprintf(line + used, sizeof line - (size_t)used, "%s%s %.2f ms", i ? ", " : "",
                         wsmod_d3d11_hook_state.names[i], ms);
        wsmod_d3d11_hook_cost.ticks[i] = 0;
    }
    if (used > 0 && (size_t)used < sizeof line) {
        snprintf(line + used, sizeof line - (size_t)used, "; %.2f ms in all (%.2f%% of the time), %.0f draws a second",
                 total, total / 10.0, (double)wsmod_d3d11_hook_cost.draws / seconds);
    }
    wsmod_log("%s", line);
    wsmod_d3d11_hook_cost.draws = 0;
    g_start_ms = now_ms;
    g_start_tsc = now_tsc;
}

/// Counts the draw first, so that it is in the sums.
void wsmod_d3d11_hook_cost_draw() {
    wsmod_d3d11_hook_cost.draws++;
    log_sums();
}

/// Logs that it is on, once.
void wsmod_d3d11_log_cost() {
    if (!wsmod_d3d11_hook_cost.on) {
        wsmod_d3d11_hook_cost.on = true;
        wsmod_log("d3d11: logging the CPU time the features' hooks take, every %u seconds",
                  WSMOD_LOG_INTERVAL_MS / 1000);
    }
}
