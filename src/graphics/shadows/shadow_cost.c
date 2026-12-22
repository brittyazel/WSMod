// shadow_cost - the GPU time of the shadows' work, logged with debug_log_cost (see shadow_cost.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_cost.h"

#include "../../platform/clock.h"
#include "../../platform/d3d11/timer.h"
#include "../../platform/log.h"
#include "../../utils/interval.h"

#include <stdio.h>
#include <string.h>

#define COST_SLOTS 32
#define COST_LOG_MS 10000

static const char* const COST_NAMES[WSMOD_SHADOW_COST_KINDS] = {
        "the game's shadow pass", "our filter", "the G-buffer copy", "frame"
    };

static bool g_on;
static bool g_characters; // the character map is on: it is paused every other window, and its CPU time logged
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
// the character map: off every other window, to compare the frame with it and without it; and the CPU time it takes,
// in performance-counter ticks
static bool g_characters_paused;
static int64_t g_character_ticks;
static unsigned g_character_draws;

/// Notes that timing is wanted.
void wsmod_shadow_cost_enable(const bool characters) {
    g_on = true;
    g_characters = characters;
}

/// Makes the timer; off if it cannot be made.
void wsmod_shadow_cost_device_made(ID3D11Device* device) {
    if (g_on) {
        g_timer = wsmod_gpu_timer_create(device, COST_SLOTS, "shadows");
        g_on = g_timer != nullptr;
    }
}

/// Enabled and the timer made.
bool wsmod_shadow_cost_on() {
    return g_on;
}

/// Notes the slot's kind.
int wsmod_shadow_cost_begin(ID3D11DeviceContext* c, const WSModShadowCostKind kind) {
    const int slot = wsmod_gpu_timer_begin(g_timer, c);
    if (slot != WSMOD_GPU_TIMER_NONE) {
        g_kinds[slot] = kind;
    }
    return slot;
}

/// Ends the timer's slot.
void wsmod_shadow_cost_end(ID3D11DeviceContext* c, const int slot) {
    wsmod_gpu_timer_end(g_timer, c, slot);
}

/// wsmod_gpu_timer_collect's callback for a timing the GPU has finished: added to its kind's total, longest and count.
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

/// Takes the timings that have reached the CPU, and every COST_LOG_MS logs them per frame (and turns the character map
/// off or back on for the next window, to compare).
///
/// @param c  The immediate context.
static void collect(ID3D11DeviceContext* c) {
    wsmod_gpu_timer_collect(g_timer, c, timed, nullptr);
    uint64_t elapsed_ms = 0;
    if (!wsmod_interval_due(&g_interval, GetTickCount64(), COST_LOG_MS, &elapsed_ms)) {
        return;
    }
    if (g_frames && elapsed_ms) {
        char line[768];
        int used = snprintf(line, sizeof line, "shadows: GPU time per frame over %u frames (%.0f a second):",
                            g_frames, g_frames * 1000.0 / (double)elapsed_ms);
        for (int k = 0; k < WSMOD_SHADOW_COST_KINDS && used > 0 && (size_t)used < sizeof line; k++) {
            const unsigned n = g_count[k];
            // the frame's own: its average; the rest may run several times a frame (or not at all): their total over
            // the frames
            const double per_frame = k == WSMOD_SHADOW_COST_FRAME
                                         ? (n ? g_total_ms[k] / n : 0.0)
                                         : g_total_ms[k] / g_frames;
            used += snprintf(line + used, sizeof line - (size_t)used, "%s %s %.3f ms (%u timed, longest %.3f)",
                             k ? ";" : "", COST_NAMES[k], per_frame, n, g_max_ms[k]);
        }
        if (g_characters) {
            const double cpu_ms = wsmod_clock_ms(g_character_ticks) / g_frames;
            snprintf(line + used, used > 0 && (size_t)used < sizeof line ? sizeof line - (size_t)used : 0,
                     "; the character map %s: %.1f characters' draws a frame, %.3f ms of CPU a frame",
                     g_characters_paused ? "OFF" : "ON", (double)g_character_draws / g_frames, cpu_ms);
        }
        wsmod_log("%s", line);
    }
    if (g_characters) {
        g_characters_paused = !g_characters_paused; // the next window the other way
        g_character_ticks = 0;
        g_character_draws = 0;
    }
    memset(g_total_ms, 0, sizeof g_total_ms);
    memset(g_max_ms, 0, sizeof g_max_ms);
    memset(g_count, 0, sizeof g_count);
    g_frames = 0;
}

/// The first binding since a lighting draw: a new shadow pass.
void wsmod_shadow_cost_map_bound(ID3D11DeviceContext* c) {
    if (!g_on || !g_lit) {
        return;
    }
    g_lit = false;
    if (g_map_slot == WSMOD_GPU_TIMER_NONE) {
        g_map_slot = wsmod_shadow_cost_begin(c, WSMOD_SHADOW_COST_MAP);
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
void wsmod_shadow_cost_draw_seen(ID3D11DeviceContext* c, const bool into_map) {
    if (g_on && g_new_frame) {
        g_new_frame = false;
        wsmod_shadow_cost_end(c, g_frame_slot);
        collect(c);
        g_frames++;
        g_frame_slot = wsmod_shadow_cost_begin(c, WSMOD_SHADOW_COST_FRAME);
    }
    if (g_on && g_map_slot != WSMOD_GPU_TIMER_NONE && !into_map) {
        wsmod_shadow_cost_end(c, g_map_slot);
        g_map_slot = WSMOD_GPU_TIMER_NONE;
    }
}

/// Off every other window, with the character map and debug_log_cost.
bool wsmod_shadow_cost_characters_paused() {
    return g_characters_paused;
}

/// Adds to the window's sums.
void wsmod_shadow_cost_add_characters(const int64_t ticks, const unsigned draws) {
    g_character_ticks += ticks;
    g_character_draws += draws;
}
