// world_skies.c - see world_skies.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "world_skies.h"

#include "sky_suns.h"

#include "../../platform/game/day_clock.h"
#include "../../platform/game/sky_day.h"
#include "../../platform/game/sky_set.h"
#include "../../platform/log.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// Where a sky has from what light on things glow in it. The game sets that for the hour each time it works the sky
/// out, then mixes the skies' by how much of each there is (FUN_1407c4fc0).
static constexpr size_t SKY_GLOW_FROM = 0xa7c;
static constexpr size_t SKY_GLOW_STRENGTH = 0xa80; ///< And how strongly that is added to the picture.

static bool g_changing; ///< False: the skies are the game's.
static WSModSkiesLook g_look;

/// How much of a day it is by the clock in the sky being worked out; below 0: it has one mood.
static float g_hour_day;

/// The skies of a frame, each by how much there is of it.
static struct {
    const uint8_t* skies; ///< What works them out: another's are another world's.
    bool ended; ///< The frame has ended: the next sky is of another.
    float told; ///< How much of the outdoors' sky are those that have a day,
    float day; ///< and that times how much of a day it is in them, ...
    float night; ///< ... or of a night.
    float untold; ///< How much are the others.
    float glow_from; ///< From what light on things glow outdoors,
    float glow_strength; ///< and how strongly.
    float painted; ///< How much of what is seen of the sky are those with a painting.
} g_frame;

/// From what light on things glowed outdoors in the last frame; 0: not known yet.
static float g_outdoors_glow;
static float g_outdoors_strength; ///< And how strongly.

/// Before the game works a sky out: looks whether it has a day.
///
/// @param sky  The sky.
static void sky_starts(uint8_t* sky) {
    g_hour_day = wsmod_sky_has_day(wsmod_sky_file(sky)) ? wsmod_day_clock_day() : -1.0f;
}

/// Starts the sums anew if a sky is the first of a frame, or of another world.
///
/// @param sky  The sky.
static void start_frame(const uint8_t* sky) {
    const uint8_t* skies = wsmod_sky_skies(sky);
    const bool other_world = skies != g_frame.skies;
    if (other_world) {
        g_outdoors_glow = 0.0f;
        g_outdoors_strength = 0.0f;
    }
    if (other_world || g_frame.ended) {
        memset(&g_frame, 0, sizeof g_frame);
        g_frame.skies = skies;
    }
}

/// Adds one of the outdoors' skies.
///
/// @param sky    The sky.
/// @param share  How much of the outdoors' sky is it.
static void add_outdoors(const uint8_t* sky, const float share) {
    float glow_from;
    memcpy(&glow_from, sky + SKY_GLOW_FROM, sizeof glow_from);
    g_frame.glow_from += share * glow_from;
    float glow_strength;
    memcpy(&glow_strength, sky + SKY_GLOW_STRENGTH, sizeof glow_strength);
    g_frame.glow_strength += share * glow_strength;
    if (g_hour_day < 0.0f) {
        g_frame.untold += share;
        return;
    }
    g_frame.told += share;
    g_frame.day += share * g_hour_day;
    g_frame.night += share * (1.0f - g_hour_day);
}

/// Raises the light from which things glow in a room. Its sky may come before the outdoors', so it goes by the last
/// frame's.
///
/// @param sky  The room's sky; changed.
static void dim_glow(uint8_t* sky) {
    float glow_from;
    memcpy(&glow_from, sky + SKY_GLOW_FROM, sizeof glow_from);
    const float least = g_outdoors_glow * g_look.room_glow;
    if (!(glow_from < least)) {
        return;
    }
    memcpy(sky + SKY_GLOW_FROM, &least, sizeof least);
    static bool said;
    if (!said) {
        said = true;
        wsmod_log(
            "lighting: the camera is in a room where more light glows than outdoors, where it does from %.0f%% of "
            "white on: here too now", (double)g_outdoors_glow * 100.0);
    }
}

/// Makes a sky's suns shine, and notes whether it is painted.
///
/// @param sky  The sky; changed.
static void look_at_things(uint8_t* sky) {
    const WSModSkyFound found = wsmod_sky_suns_brighten(sky, g_look.sun_shine);
    if (found.painted) {
        g_frame.painted += wsmod_sky_share(sky);
    }
    static bool said;
    if (found.suns > 0 && !said) {
        said = true;
        wsmod_log("lighting: the sky's suns shine %.0f%% as bright (%u here)", (double)g_look.sun_shine * 100.0,
                  found.suns);
    }
}

/// Once the game has worked one of the world's skies out: adds it, and changes it.
///
/// @param sky  The sky.
static void sky_worked_out(uint8_t* sky) {
    if (!wsmod_sky_of_world(sky)) {
        return;
    }
    start_frame(sky);
    const float outdoors = wsmod_sky_outdoor_share(sky);
    if (outdoors > 0.0f) {
        add_outdoors(sky, outdoors);
    }
    if (!g_changing) {
        return;
    }
    if (!(outdoors > 0.0f) && wsmod_sky_room_share(sky) > 0.0f) {
        dim_glow(sky);
    }
    look_at_things(sky);
}

/// Watches the skies being worked out.
bool wsmod_world_skies_install() {
    const WSModSkyWatcher watcher = {.before = sky_starts, .after = sky_worked_out};
    if (!wsmod_sky_set_watch(&watcher)) {
        wsmod_log("lighting: the skies cannot be watched: they and the lights stay the game's");
        return false;
    }
    return true;
}

/// Keeps a copy.
void wsmod_world_skies_set(const WSModSkiesLook* look) {
    g_changing = look != nullptr;
    if (look) {
        g_look = *look;
    }
}

/// The sums stay until the next sky: a frame may be lit without one.
void wsmod_world_skies_frame_end() {
    const float share = g_frame.told + g_frame.untold;
    if (share > 0.0f) {
        g_outdoors_glow = g_frame.glow_from / share;
        g_outdoors_strength = g_frame.glow_strength / share;
    }
    g_frame.ended = true;
}

/// The mean of the outdoors' skies.
float wsmod_world_skies_day(const float by_the_light) {
    const float share = g_frame.told + g_frame.untold;
    return share > 0.0f ? (g_frame.day + g_frame.untold * by_the_light) / share : by_the_light;
}

/// The same mean, where a sky of one mood has none.
float wsmod_world_skies_night() {
    const float share = g_frame.told + g_frame.untold;
    return share > 0.0f ? g_frame.night / share : 0.0f;
}

/// Of the last frame.
WSModSkiesGlow wsmod_world_skies_glow() {
    return (WSModSkiesGlow){.from = g_outdoors_glow, .strength = g_outdoors_strength};
}

/// At most all of it, however the shares were rounded.
float wsmod_world_skies_painted() {
    return g_changing ? fminf(g_frame.painted, 1.0f) : 0.0f;
}
