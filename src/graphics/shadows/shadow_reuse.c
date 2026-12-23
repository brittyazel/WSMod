// shadow_reuse.c - the rule asked once a frame, the switch and the log (see shadow_reuse.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_reuse.h"

#include "shadow_characters.h"
#include "shadow_switch.h"

#include "reuse_rule.h"

#include "../../platform/clock.h"
#include "../../platform/files.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/log.h"
#include "../../utils/interval.h"

#include <windows.h>

#include <string.h>

static constexpr uint64_t LOG_INTERVAL_MS = 10000;

// everything here is the main thread's
static WSModShadowReuse g_reuse;
static WSModFileSwitch g_off_switch;
static bool g_log_counts;
static unsigned g_answers[WSMOD_SHADOW_REUSE_ANSWERS]; ///< Frames since the last log, by what was done.
static WSModInterval g_log_interval;

/// With debug_log_cost, every LOG_INTERVAL_MS: how many frames drew the map and why, and starts the counts again.
///
/// @param now_ms  The time now, in milliseconds.
static void log_counts(const uint64_t now_ms) {
    uint64_t elapsed_ms;
    if (!g_log_counts || !wsmod_interval_due(&g_log_interval, now_ms, LOG_INTERVAL_MS, &elapsed_ms)) {
        return;
    }
    unsigned frames = 0;
    for (size_t i = 0; i < WSMOD_SHADOW_REUSE_ANSWERS; i++) {
        frames += g_answers[i];
    }
    wsmod_log("shadows: the map was used again in %u of %u frames, and in %u more for the scenery map; drawn in turn "
              "%u, too old %u, the camera moved %u%s", g_answers[WSMOD_SHADOW_REUSED], frames,
              g_answers[WSMOD_SHADOW_REUSED_AS_WISHED], g_answers[WSMOD_SHADOW_DRAWN_IN_TURN],
              g_answers[WSMOD_SHADOW_DRAWN_TOO_OLD], g_answers[WSMOD_SHADOW_DRAWN_CAMERA],
              g_reuse.slow ? "; the frame rate is low: no characters farther off in the scenery map" : "");
    memset(g_answers, 0, sizeof g_answers);
}

/// Asked by game/scene_view once a frame, before the world's shadow map would be drawn.
///
/// @param kept        Whether the last map is still there to use.
/// @param inverse     The camera's inverse view matrix: its axis along the view in row 2, where it is in row 3.
/// @param projection  Its projection matrix: its scales at 0 and 5.
/// @return True to use the last map again.
static bool use_again(const bool kept, const float* inverse, const float* projection) {
    const uint64_t now_ms = GetTickCount64();
    if (wsmod_file_switch_changed(&g_off_switch, now_ms)) {
        wsmod_log("shadows: the shadow map is drawn %s", g_off_switch.on ? "every frame" : "every second frame again");
    }
    const bool may = kept && !g_off_switch.on && !wsmod_shadow_switch_off();
    WSModShadowReuseCamera camera;
    memcpy(camera.along, inverse + 8, sizeof camera.along);
    memcpy(camera.eye, inverse + 12, sizeof camera.eye);
    camera.projection[0] = projection[0];
    camera.projection[1] = projection[5];
    const WSModShadowReuseAnswer answer = wsmod_reuse_rule_step(&g_reuse, &camera,
                                                                  wsmod_clock_ms(wsmod_clock_ticks()),
                                                                  may, wsmod_shadow_characters_wish());
    const bool wished = answer == WSMOD_SHADOW_REUSED_AS_WISHED;
    wsmod_shadow_characters_answered(wished, g_reuse.slow);
    g_answers[answer]++;
    log_counts(now_ms);
    return wished || answer == WSMOD_SHADOW_REUSED;
}

/// Asks game/scene_view to be asked.
void wsmod_shadow_reuse_install(const bool log_counts) {
    g_log_counts = log_counts;
    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\reuse_shadow_map_off", 1000);
    if (!wsmod_scene_view_reuse_shadows(use_again)) {
        wsmod_log("shadows: the shadow map's render cannot be watched: it is drawn every frame");
    }
}
