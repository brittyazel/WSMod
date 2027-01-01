// sky_orbits.c - see sky_orbits.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_orbits.h"

#include "added_moon.h"
#include "nebula.h"
#include "model_matrices.h"
#include "orbit.h"
#include "ring_shape.h"
#include "sky_places.h"
#include "sun_disc.h"

#include "../../platform/game/day_clock.h"
#include "../../platform/game/sky_day.h"
#include "../../platform/game/sky_light.h"
#include "../../platform/game/sky_set.h"
#include "../../platform/log.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

// a sky: the angles its light on things comes from
static constexpr size_t SKY_LIGHT_ANGLES = 0x9d0;
static constexpr size_t SKY_LIGHT_COLOR = 0x9b0; // its red, green, and blue

// all on the thread that renders
static bool g_on;
static float g_hour;
static float g_inner_hour; ///< Where on its circle the inner ring is: it does not start anew each day.
static bool g_turned_light; ///< The light on things is to come from g_light_angles.
static float g_light_angles[2];
static bool g_turns; ///< The sky being worked out has a sun and a day.
static constexpr float SHOWN_FOR = 0.5f; ///< Seconds: a frame may come without the world, and is no change of sky.
static float g_shown; ///< For how much longer the sky counts as one with a sun.

/// How fast the inner ring (ring_shape.h) goes around, against the moon: it is nearer to Nexus, so it is the faster.
static constexpr float INNER_RING_SPEED = 1.3f;

/// Before the game works a sky out: looks whether it is one that goes around.
///
/// @param sky  The sky.
static void before_sky(uint8_t* sky) {
    g_turns = g_on && wsmod_sky_places_has_sun(sky) && wsmod_sky_has_day(wsmod_sky_file(sky));
    if (!g_turns) {
        wsmod_sky_places_give_back(sky);
    }
}

/// Has the light on things come from where shadows are cast from, weaker where that is higher than the game had it, and
/// says where the game had it. The light of a sky that does not go around is only said.
///
/// @param sky  The sky, with the game's light for its hour.
static void turn_light(uint8_t* sky) {
    float games[2];
    float from[3];
    float to[3];
    float color[3];
    memcpy(games, sky + SKY_LIGHT_ANGLES, sizeof games);
    wsmod_orbit_direction(games, from);
    wsmod_orbit_direction(g_light_angles, to);
    const float strength = g_turns ? wsmod_orbit_light_strength(from[1], to[1]) : 1.0f;
    if (wsmod_sky_of_world(sky)) {
        wsmod_sky_light_moved(from, strength, wsmod_sky_outdoor_share(sky));
    }
    if (!g_turns) {
        return;
    }
    memcpy(color, sky + SKY_LIGHT_COLOR, sizeof color);
    for (int k = 0; k < 3; k++) {
        color[k] *= strength;
    }
    memcpy(sky + SKY_LIGHT_COLOR, color, sizeof color);
    memcpy(sky + SKY_LIGHT_ANGLES, g_light_angles, sizeof g_light_angles);
}

/// Once it has: puts everything in the sky where it is at this hour.
///
/// @param sky  The sky.
static void after_sky(uint8_t* sky) {
    if (g_on && g_turned_light) {
        turn_light(sky);
    }
    if (!g_turns) {
        return;
    }
    wsmod_sky_places_put(sky, g_hour, g_inner_hour);
    if (wsmod_sky_share(sky) > 0.0f) {
        g_shown = SHOWN_FOR;
    }
}

/// Turns the inner ring on.
///
/// @param passed  The hours since the last frame. The clock may have been set: a leap turns nothing.
static void turn_inner_ring(float passed) {
    passed += passed < -12.0f ? 24.0f : 0.0f; // past midnight
    if (passed > 0.0f && passed < 1.0f) {
        g_inner_hour = fmodf(g_inner_hour + passed * INNER_RING_SPEED, 24.0f);
    }
}

/// Hooks in.
bool wsmod_sky_orbits_install() {
    if (!wsmod_sky_set_known() || !wsmod_model_matrices_install() || !wsmod_day_clock_install()) {
        wsmod_log("skybox: the code that draws the sky's models is not the build this knows");
        return false;
    }
    if (!wsmod_nebula_install()) {
        wsmod_log("skybox: the nebulas' pictures stay as they are");
    }
    if (!wsmod_ring_shape_install()) {
        wsmod_log("skybox: the inner ring stays as it is, half a ring");
    }
    if (!wsmod_added_moon_install()) {
        wsmod_log("skybox: Whitevale stays without a moon");
    }
    const WSModSkyWatcher watcher = {.before = before_sky, .after = after_sky};
    return wsmod_sky_set_watch(&watcher);
}

/// Kept for the next sky; what is turned by itself goes on.
void wsmod_sky_orbits_set(const uint8_t* scene, const float hour, const float* to_light, const float seconds) {
    turn_inner_ring(g_on ? hour - g_hour : 0.0f);
    g_on = true;
    g_hour = hour;
    wsmod_day_clock_stretch(true);
    wsmod_model_matrices_age();
    g_shown -= g_shown > 0.0f ? seconds : 0.0f;
    g_turned_light = to_light != nullptr;
    if (to_light) {
        wsmod_orbit_angles(to_light, g_light_angles);
    }
    if (scene) {
        wsmod_sun_discs_measure();
    }
}

/// From the next sky on.
void wsmod_sky_orbits_stop() {
    g_on = false;
    g_shown = 0.0f;
    wsmod_day_clock_stretch(false);
    wsmod_model_matrices_drop();
}

/// By how long ago one was put there.
bool wsmod_sky_orbits_shown() {
    return g_shown > 0.0f;
}
