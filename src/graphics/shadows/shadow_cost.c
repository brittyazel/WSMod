// shadow_cost - the GPU time of the shadows' work, logged with debug_log_cost (see shadow_cost.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_cost.h"

#include "../../platform/d3d11/timer.h"
#include "../../platform/log.h"
#include "../../utils/interval.h"

#include <stdio.h>
#include <string.h>

#define COST_SLOTS 32

static const char* const COST_NAMES[WSMOD_SHADOW_COST_KINDS] = {
        "the game's shadow pass", "our filter", "putting it in", "frame"
    };

static bool g_on;
static WSModGpuTimer* g_timer;
static WSModShadowCostKind g_kinds[COST_SLOTS]; // what each of the timer's slots times
static double g_total_ms[WSMOD_SHADOW_COST_KINDS];
static double g_max_ms[WSMOD_SHADOW_COST_KINDS];
static unsigned g_count[WSMOD_SHADOW_COST_KINDS];
static unsigned g_frames; // frames begun since the last log
static bool g_new_frame = true; // the next draw is a frame's first
static WSModInterval g_interval;
static int g_map_slot = WSMOD_GPU_TIMER_NONE; // the shadow pass being timed
static int g_frame_slot = WSMOD_GPU_TIMER_NONE; // the frame being timed
static bool g_lit = true; // a lighting draw read the map since the last shadow pass began

/// Notes that timing is wanted.
void wsmod_shadow_cost_enable() {
    g_on = true;
}

/// Makes the timer; off if it cannot be made.
void wsmod_shadow_cost_device_made(ID3D11Device* device) {
    if (g_on) {
        g_timer = wsmod_gpu_timer_create(device, COST_SLOTS, "shadows");
        g_on = g_timer != nullptr;
    }
}

/// Notes the slot's kind.
int wsmod_shadow_cost_begin(ID3D11DeviceContext* context, const WSModShadowCostKind kind) {
    const int slot = wsmod_gpu_timer_begin(g_timer, context);
    if (slot != WSMOD_GPU_TIMER_NONE) {
        g_kinds[slot] = kind;
    }
    return slot;
}

/// Ends the timer's slot.
void wsmod_shadow_cost_end(ID3D11DeviceContext* context, const int slot) {
    wsmod_gpu_timer_end(g_timer, context, slot);
}

/// wsmod_gpu_timer_collect's callback for a timing the GPU has finished: added to its kind's total, longest, and count.
///
/// @param slot  The timer's slot, whose kind wsmod_shadow_cost_begin noted.
/// @param ms    How long it took, in milliseconds.
/// @param user  Unused.
static void timed(const int slot, const double ms, [[maybe_unused]] void* user) {
    const WSModShadowCostKind kind = g_kinds[slot];
    g_total_ms[kind] += ms;
    g_max_ms[kind] = ms > g_max_ms[kind] ? ms : g_max_ms[kind];
    g_count[kind]++;
}

/// Takes the timings that have reached the CPU, and every WSMOD_LOG_INTERVAL_MS logs them per frame.
///
/// @param context  The immediate context.
static void collect(ID3D11DeviceContext* context) {
    wsmod_gpu_timer_collect(g_timer, context, timed, nullptr);
    uint64_t elapsed_ms = 0;
    if (!wsmod_interval_due(&g_interval, GetTickCount64(), WSMOD_LOG_INTERVAL_MS, &elapsed_ms)) {
        return;
    }
    if (g_frames && elapsed_ms) {
        char line[768];
        int used = snprintf(line, sizeof line, "shadows: GPU time per frame over %u frames (%.0f a second):",
                            g_frames, g_frames * 1000.0 / (double)elapsed_ms);
        for (int k = 0; k < WSMOD_SHADOW_COST_KINDS && used > 0 && (size_t)used < sizeof line; k++) {
            const unsigned count = g_count[k];
            // the frame's own: its average; the rest may run several times a frame (or not at all): their total over
            // the frames
            const double per_frame = k == WSMOD_SHADOW_COST_FRAME
                                         ? (count ? g_total_ms[k] / count : 0.0)
                                         : g_total_ms[k] / g_frames;
            used += snprintf(line + used, sizeof line - (size_t)used, "%s %s %.3f ms (%u timed, longest %.3f)",
                             k ? ";" : "", COST_NAMES[k], per_frame, count, g_max_ms[k]);
        }
        wsmod_log("%s", line);
    }
    memset(g_total_ms, 0, sizeof g_total_ms);
    memset(g_max_ms, 0, sizeof g_max_ms);
    memset(g_count, 0, sizeof g_count);
    g_frames = 0;
}

/// The first binding since a lighting draw: a new shadow pass.
void wsmod_shadow_cost_map_bound(ID3D11DeviceContext* context) {
    if (!g_on || !g_lit) {
        return;
    }
    g_lit = false;
    if (g_map_slot == WSMOD_GPU_TIMER_NONE) {
        g_map_slot = wsmod_shadow_cost_begin(context, WSMOD_SHADOW_COST_MAP);
    }
}

/// Notes the lighting read the map.
void wsmod_shadow_cost_lit() {
    g_lit = true;
}

/// The next draw is a new frame's.
void wsmod_shadow_cost_frame_end() {
    g_new_frame = true;
}

/// At each frame's first draw: collects (in every frame, or the frames without a shadow map, as at the login screen,
/// would leave every slot waiting and nothing would be timed again), then times the frame from there to the next one's.
/// Ends the shadow pass's timing at the first draw not into the map.
void wsmod_shadow_cost_draw_seen(ID3D11DeviceContext* context, const bool into_map) {
    if (g_on && g_new_frame) {
        g_new_frame = false;
        wsmod_shadow_cost_end(context, g_frame_slot);
        collect(context);
        g_frames++;
        g_frame_slot = wsmod_shadow_cost_begin(context, WSMOD_SHADOW_COST_FRAME);
    }
    if (g_on && g_map_slot != WSMOD_GPU_TIMER_NONE && !into_map) {
        wsmod_shadow_cost_end(context, g_map_slot);
        g_map_slot = WSMOD_GPU_TIMER_NONE;
    }
}
