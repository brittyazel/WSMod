// test_sky_light.c - the light's direction said by one feature and followed by others (src/platform/game/sky_light.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"

#include "platform/game/scene_view.h"
#include "platform/game/sky_light.h"
#include "platform/log.h"
#include "utils/handover.h"

#include <math.h>
#include <string.h>

static bool g_can_watch;
static bool g_turned; ///< The map is turned, to g_to_sun.
static float g_to_sun[3];

/// Says nothing.
void wsmod_log([[maybe_unused]] const char* format, ...) {
}

/// It is the build it knows.
bool wsmod_scene_view_known() {
    return true;
}

/// Watches nothing.
bool wsmod_scene_view_watch_shadows([[maybe_unused]] WSModShadowRenderStarts* starts) {
    return g_can_watch;
}

/// Notes how the map is turned.
void wsmod_scene_view_set_to_sun(const float* to_sun) {
    g_turned = to_sun != nullptr;
    if (to_sun) {
        memcpy(g_to_sun, to_sun, sizeof g_to_sun);
    }
}

/// Says the same for a while.
///
/// @param to_light  What.
/// @param seconds   How long.
static void say(const float* to_light, const float seconds) {
    for (float passed = 0.0f; passed < seconds; passed += 0.05f) {
        wsmod_sky_light_say(to_light, 0.05f);
    }
}

/// Whether shadows are cast from a direction, in full light.
///
/// @param x  The direction's.
/// @param y  The same.
/// @param z  The same.
/// @return True if so.
static bool cast_from(const float x, const float y, const float z) {
    float to_light[3];
    return wsmod_sky_light_cast_from(to_light) && g_turned && memcmp(to_light, g_to_sun, sizeof to_light) == 0 &&
        near(to_light[0], x, 1e-3f) && near(to_light[1], y, 1e-3f) && near(to_light[2], z, 1e-3f) &&
        wsmod_sky_light_share() == 1.0f;
}

/// Whether the map is the game's own.
///
/// @return True if so.
static bool games() {
    float to_light[3];
    return !g_turned && !wsmod_sky_light_cast_from(to_light) && wsmod_sky_light_share() == 1.0f;
}

/// Whether the game had the light in a direction.
///
/// @param x         The direction's.
/// @param y         The same.
/// @param z         The same.
/// @param strength  How much of its light was kept.
/// @return True if so.
static bool games_was(const float x, const float y, const float z, const float strength) {
    float to_light[3];
    float kept;
    return wsmod_sky_light_games(to_light, &kept) && near(to_light[0], x, 1e-3f) && near(to_light[1], y, 1e-3f) &&
        near(to_light[2], z, 1e-3f) && near(kept, strength, 1e-3f);
}

/// Where the game had the light: as said in this frame or the last, of two skies the mean, and forgotten with the light
/// and once no sky is moved any more.
static void test_games() {
    static const float sun[3] = {-0.6f, 0.8f, 0.0f};
    static const float east[3] = {1.0f, 0.0f, 0.0f};
    static const float up[3] = {0.0f, 1.0f, 0.0f};
    float to_light[3];
    float strength;
    say(sun, 0.05f);
    CHECK(!wsmod_sky_light_games(to_light, &strength));
    wsmod_sky_light_moved(east, 0.5f, 1.0f);
    CHECK(games_was(1.0f, 0.0f, 0.0f, 0.5f));
    say(sun, 0.05f);
    CHECK(games_was(1.0f, 0.0f, 0.0f, 0.5f)); // a frame may be lit before its skies are worked out
    wsmod_sky_light_moved(east, 0.5f, 0.5f);
    wsmod_sky_light_moved(up, 1.0f, 0.5f);
    CHECK(games_was(0.7071f, 0.7071f, 0.0f, 0.75f));
    wsmod_sky_light_moved(east, 0.1f, 0.0f); // a room's, laid over them
    CHECK(games_was(0.7071f, 0.7071f, 0.0f, 0.75f));
    say(sun, 0.05f);
    say(sun, 0.05f);
    CHECK(!wsmod_sky_light_games(to_light, &strength));
    wsmod_sky_light_moved(east, 0.5f, 1.0f);
    wsmod_sky_light_leap();
    CHECK(!wsmod_sky_light_games(to_light, &strength));
}

int main() {
    static const float sun[3] = {-0.6f, 0.8f, 0.0f};
    static const float moon[3] = {0.0f, 0.6f, 0.8f};
    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_SHADOWS, true);
    say(sun, 1.0f);
    CHECK(games()); // not started
    CHECK(!wsmod_sky_light_start());
    say(sun, 1.0f);
    CHECK(games()); // it could not be
    g_can_watch = true;
    CHECK(wsmod_sky_light_start());

    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_SHADOWS, false);
    say(sun, 1.0f);
    CHECK(games()); // nobody follows
    // either is enough, and each can stop
    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_BEAMS, true);
    say(sun, 0.1f);
    CHECK(cast_from(-0.6f, 0.8f, 0.0f));
    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_SHADOWS, true);
    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_BEAMS, false);
    say(sun, 0.1f);
    CHECK(cast_from(-0.6f, 0.8f, 0.0f));
    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_SHADOWS, false);
    say(sun, 0.05f);
    CHECK(games());

    // a low light is raised on the side where it is, one under the ground too
    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_SHADOWS, true);
    static const float low[3] = {-0.8f, 0.0f, -0.6f};
    say(low, 0.1f);
    CHECK(cast_from(-0.8f * 0.9063f, 0.4226f, -0.6f * 0.9063f));
    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_SHADOWS, false);
    say(low, 0.05f);
    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_SHADOWS, true);

    // from the sun to the moon through the dark
    say(sun, 0.1f);
    say(moon, WSMOD_HANDOVER_SECONDS / 2.0f);
    CHECK(near(g_to_sun[0], -0.6f, 1e-3f) && near(wsmod_sky_light_share(), 0.5f, 0.05f));
    CHECK(wsmod_sky_light_ground_share() == wsmod_sky_light_share());
    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_BEAMS, true);
    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_SHADOWS, false); // the beams alone: the ground stays light
    CHECK(wsmod_sky_light_ground_share() == 1.0f && wsmod_sky_light_share() < 0.6f);
    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_SHADOWS, true);
    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_BEAMS, false);
    say(moon, WSMOD_HANDOVER_SECONDS * 2.0f);
    CHECK(cast_from(0.0f, 0.6f, 0.8f));

    // the sky leaps: at once
    wsmod_sky_light_leap();
    say(sun, 0.05f);
    CHECK(cast_from(-0.6f, 0.8f, 0.0f));
    wsmod_sky_light_leap();
    say(nullptr, 0.05f);
    CHECK(games());
    say(moon, 0.05f);
    CHECK(cast_from(0.0f, 0.6f, 0.8f));

    test_games();
    say(moon, 0.05f);
    // nothing said, as in a cave: back to the game's own the same way, and then the map is let go
    say(nullptr, WSMOD_HANDOVER_SECONDS / 2.0f);
    CHECK(g_turned && near(g_to_sun[2], 0.8f, 1e-3f) && wsmod_sky_light_share() < 0.6f);
    say(nullptr, WSMOD_HANDOVER_SECONDS);
    CHECK(g_turned && near(g_to_sun[0], -0.5f, 1e-3f) && near(g_to_sun[2], -0.5f, 1e-3f));
    say(nullptr, WSMOD_HANDOVER_SECONDS);
    CHECK(games());
    say(nullptr, 1.0f);
    CHECK(games());
    return check_report();
}
