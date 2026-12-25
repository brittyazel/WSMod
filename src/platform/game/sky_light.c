// sky_light.c - see sky_light.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_light.h"

#include "scene_view.h"
#include "../log.h"
#include "../../utils/handover.h"

#include <math.h>
#include <string.h>

/// The game's own direction.
static const float GAMES[3] = {-0.5f, 0.70710677f, -0.5f};
/// The sine of 25 degrees: the lower the light, the nearer to the camera the map ends on a slope.
static constexpr float LOWEST = 0.42261826f;

static bool g_started;
static bool g_follows[WSMOD_SKY_LIGHT_FOLLOWERS];
static WSModHandover g_handover; ///< Begun: the map is turned.
static float g_share = 1.0f;

/// Needs to be told nothing of the shadow maps, only that the hook is there that turns them.
///
/// @param rendered  Not used.
static void shadows_start([[maybe_unused]] const bool rendered) {
}

/// Has the shadow map's render hooked.
bool wsmod_sky_light_start() {
    g_started = wsmod_scene_view_known() && wsmod_scene_view_watch_shadows(shadows_start);
    if (!g_started) {
        wsmod_log("sky_light: the shadow map cannot be turned: shadows and godrays stay as the game has them");
    }
    return g_started;
}

/// Gives the map back to the game at once.
static void let_go() {
    if (g_handover.begun) {
        g_handover.begun = false;
        g_share = 1.0f;
        wsmod_scene_view_set_to_sun(nullptr);
    }
}

/// Raises a direction that is too low, on the side where it is.
///
/// @param to_light  The direction.
/// @param raised    Receives it.
static void raise(const float to_light[3], float raised[3]) {
    memcpy(raised, to_light, 3 * sizeof raised[0]);
    const float level = hypotf(to_light[0], to_light[2]);
    if (to_light[1] >= LOWEST || !(level > 0.0f)) {
        return;
    }
    const float wanted = sqrtf(1.0f - LOWEST * LOWEST);
    raised[0] = to_light[0] / level * wanted;
    raised[1] = LOWEST;
    raised[2] = to_light[2] / level * wanted;
}

/// With nothing said it hands over to the game's own, and lets go once that is in full light.
void wsmod_sky_light_say(const float* to_light, const float seconds) {
    bool followed = false;
    for (int i = 0; i < WSMOD_SKY_LIGHT_FOLLOWERS; i++) {
        followed = followed || g_follows[i];
    }
    if (!g_started || !followed) {
        let_go();
        return;
    }
    if (!to_light && !g_handover.begun) {
        return;
    }
    float wanted[3];
    raise(to_light ? to_light : GAMES, wanted);
    g_share = wsmod_handover_step(&g_handover, wanted, seconds);
    if (!to_light && g_share >= 1.0f) {
        let_go();
        return;
    }
    wsmod_scene_view_set_to_sun(g_handover.to_light);
}

/// As if nothing had been said yet.
void wsmod_sky_light_leap() {
    let_go();
}

/// Counts from the next frame on.
void wsmod_sky_light_follow(const WSModSkyLightFollower follower, const bool follows) {
    g_follows[follower] = follows;
}

/// The handover's.
bool wsmod_sky_light_cast_from(float to_light[3]) {
    if (g_handover.begun) {
        memcpy(to_light, g_handover.to_light, sizeof g_handover.to_light);
    }
    return g_handover.begun;
}

/// As the last frame left it.
float wsmod_sky_light_share() {
    return g_share;
}

/// The share, if shadows follows.
float wsmod_sky_light_ground_share() {
    return g_follows[WSMOD_SKY_LIGHT_SHADOWS] ? g_share : 1.0f;
}
