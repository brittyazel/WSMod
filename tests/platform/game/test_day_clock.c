// test_day_clock.c - the one clock of day and night (src/platform/game/day_clock.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"

#include "platform/game/day_clock.h"
#include "platform/game/image.h"
#include "platform/game/world.h"
#include "platform/hook.h"

#include <math.h>
#include <string.h>

typedef uint64_t SetTime(uint8_t* scene, uint32_t seconds);
static SetTime* g_set_time;
static uint8_t g_scenes[2][0x384]; ///< The world's and another.
static bool g_world = true;
static uint32_t g_given; ///< What the game's function was given.

/// The game's.
static uint64_t real_set_time(uint8_t* scene, const uint32_t seconds) {
    g_given = seconds;
    memcpy(scene + 0x380, &seconds, sizeof seconds);
    return 7;
}

/// Hands out the stand-in.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    CHECK(rva == 0x367de0);
    g_set_time = (SetTime*)detour;
    *original = (void*)real_set_time;
    return true;
}

/// It is the build this knows.
bool wsmod_game_image_matches_pattern(const uint32_t rva, [[maybe_unused]] const char* pattern) {
    return rva == 0x367de0;
}

/// The first, while there is a world.
const uint8_t* wsmod_world_scene() {
    return g_world ? g_scenes[0] : nullptr;
}

/// The hour a scene is given.
///
/// @param scene  Which.
/// @param hour   The world's.
/// @return It.
static float given(const size_t scene, const float hour) {
    CHECK(g_set_time(g_scenes[scene], (uint32_t)(hour * 3600.0f)) == 7);
    return (float)g_given / 3600.0f;
}

/// The sky is light while the sun is up, and its hours never go back.
static void test_sky_hours() {
    CHECK(near(wsmod_day_clock_games_hour(6.0f), 2.0f, 1e-3f));
    CHECK(near(wsmod_day_clock_games_hour(12.0f), 12.0f, 1e-3f));
    CHECK(near(wsmod_day_clock_games_hour(18.0f), 22.0f, 1e-3f));
    CHECK(near(wsmod_day_clock_games_hour(0.0f), 0.0f, 1e-3f) || near(wsmod_day_clock_games_hour(0.0f), 24.0f, 1e-3f));
    CHECK(near(wsmod_day_clock_games_hour(5.99f), 2.0f, 0.01f));
    for (int i = 0; i < 240; i++) {
        const float now = wsmod_day_clock_games_hour(0.1f * (float)i);
        float step = wsmod_day_clock_games_hour(fmodf(0.1f * (float)(i + 1), 24.0f)) - now;
        step += step < -12.0f ? 24.0f : 0.0f;
        CHECK(now >= 0.0f && now < 24.0f && step > 0.0f && step < 0.2f);
    }
}

int main() {
    test_sky_hours();
    CHECK(wsmod_day_clock_install());
    CHECK(given(0, 18.0f) == 18.0f); // not asked for yet
    wsmod_day_clock_stretch(true);
    // the game's night, 22 to 2, lasts from 18 to 6: its lamps come on as ours begins; noon and midnight stay
    static const float hours[6][2] = {{6, 2}, {12, 12}, {18, 22}, {21, 23}, {0, 0}, {3, 1}};
    for (size_t i = 0; i < 6; i++) {
        CHECK(near(given(0, hours[i][0]), hours[i][1], 0.01f));
    }
    CHECK(near(given(0, 24.0f + 18.0f), 22.0f, 0.01f)); // the world's clock may go on past a day
    CHECK(given(1, 18.0f) == 18.0f); // a window's scene
    // what everything goes by: day while the sun is up, night while the moon is, with a dusk before and a dawn after
    static const float days[8][2] = {{5, 0}, {6, 0}, {6.3f, 0.5f}, {7, 1}, {15, 1}, {17, 1}, {17.7f, 0.5f}, {18, 0}};
    for (size_t i = 0; i < 8; i++) {
        (void)given(0, days[i][0]);
        CHECK(near(wsmod_day_clock_day(), days[i][1], 0.01f));
    }
    // without skybox_orbit the game's own hours, a long day and a short night, from the next frame on
    CHECK(given(0, 20.0f) != 20.0f && wsmod_day_clock_day() == 0.0f);
    wsmod_day_clock_stretch(false);
    CHECK(given(0, 20.0f) == 20.0f && wsmod_day_clock_day() == 1.0f);
    static const float games_days[10][2] = {{0, 0}, {2, 0}, {2.5f, 0.5f}, {3, 1}, {5, 1}, {12, 1}, {18, 1}, {21, 1},
                                            {21.5f, 0.5f}, {22, 0}};
    for (size_t i = 0; i < 10; i++) {
        CHECK(given(0, games_days[i][0]) == games_days[i][0]);
        CHECK(near(wsmod_day_clock_day(), games_days[i][1], 0.01f));
    }
    g_world = false;
    CHECK(wsmod_day_clock_day() == 1.0f);
    return check_report();
}
