// round_trace.c - the kinds of round seen, and the lines (see round_trace.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "round_trace.h"

#include "../../platform/log.h"
#include "../../utils/interval.h"

#include <windows.h>

#include <stdio.h>
#include <string.h>

static const char* const OUTCOME_NAMES[] = {
        [WSMOD_ROUND_NOT_SCENE] = "not the scene", [WSMOD_ROUND_APPLIED] = "applied",
        [WSMOD_ROUND_NOT_READY] = "textures not made", [WSMOD_ROUND_NO_FIT] = "no camera or views of another size",
        [WSMOD_ROUND_NO_NORMAL_TARGET] = "normal texture not writable",
    };

#define TRACE_KINDS 64 // the most kinds told apart
#define TRACE_WINDOW_MS 2000

static char g_kinds[TRACE_KINDS][320]; // the kinds already logged
static unsigned g_window[TRACE_KINDS]; // how many rounds of each since the last line
static WSModInterval g_interval;
static unsigned g_kind_count;
static unsigned g_missed; // rounds that light the scene but went without the occlusion

/// Rounds are told apart by their description.
void wsmod_round_trace(const WSModRound* ended, const WSModRoundOutcome outcome, const bool views_match,
                       const uintptr_t scene_normals) {
    const WSModRoundDraw* d = &ended->deciding;
    char variants[96] = "";
    size_t used = 0;
    for (int v = 0; v < WSMOD_SUN_VARIANTS && used + 8 < sizeof variants; v++) {
        if (ended->sun_variants[v / 64] & ((uint64_t)1 << (v % 64))) {
            used += (size_t)snprintf(variants + used, sizeof variants - used, "%s%d", used ? " " : "", v);
        }
    }
    const char* normals = !d->normals ? "none" : d->normals == scene_normals ? "the scene's" : "other";
    char kind[sizeof g_kinds[0]];
    snprintf(kind, sizeof kind,
             "target %ux%u, viewport %.1f,%.1f %.1fx%.1f, depth %s, normals %s, sun [%s]%s%s, %s%s%s",
             d->target_width, d->target_height, (double)d->viewport_x, (double)d->viewport_y,
             (double)d->viewport_width, (double)d->viewport_height,
             !ended->decided ? "?" : !d->depth_bound ? "none" : d->depth_is_buffer ? "buffer" : "not a buffer",
             normals, variants, ended->fill_draws ? ", fill" : "", ended->point_draws ? ", point lights" : "",
             OUTCOME_NAMES[outcome], ended->scene && !views_match ? ", reads other views than the occlusion's" : "",
             ended->scene && !ended->took_camera ? ", no camera taken" : "");
    unsigned index = 0;
    while (index < g_kind_count && strcmp(g_kinds[index], kind) != 0) {
        index++;
    }
    if (index == g_kind_count && g_kind_count < TRACE_KINDS) {
        memcpy(g_kinds[g_kind_count++], kind, sizeof kind);
        wsmod_log("ssao trace: kind %u, new (%u draws): %s", index, ended->draws, kind);
    }
    // every TRACE_WINDOW_MS, how many rounds of each kind there were
    if (index < TRACE_KINDS) {
        g_window[index]++;
    }
    uint64_t elapsed_ms = 0;
    if (wsmod_interval_due(&g_interval, GetTickCount64(), TRACE_WINDOW_MS, &elapsed_ms)) {
        char line[512];
        size_t n = 0;
        for (unsigned i = 0; i < g_kind_count && n + 16 < sizeof line; i++) {
            if (g_window[i]) {
                n += (size_t)snprintf(line + n, sizeof line - n, " %u:%u", i, g_window[i]);
            }
        }
        wsmod_log("ssao trace: rounds by kind in the last %.1f s (kind:count):%s", (double)elapsed_ms / 1000.0, line);
        memset(g_window, 0, sizeof g_window);
    }
    if (ended->scene && (outcome != WSMOD_ROUND_APPLIED || !views_match)) {
        g_missed++;
        if (g_missed <= 20 || g_missed % 600 == 0) {
            wsmod_log("ssao trace: scene round without the occlusion where it is read (%u so far): %s",
                      g_missed, kind);
        }
    }
}
