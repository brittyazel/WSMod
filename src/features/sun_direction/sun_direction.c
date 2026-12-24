// sun_direction.c - reading the file, and where the sun stands at an hour (see sun_direction.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sun_direction.h"

#include "handover.h"
#include "orbit.h"
#include "sky_disc.h"
#include "sky_orbits.h"

#include "../../platform/d3d11/hooks.h"
#include "../../platform/files.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/log.h"
#include "../../platform/game/image.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FILE_PATH "wsmod\\sun_direction.txt"
static constexpr uint64_t READ_INTERVAL_MS = 250;
static constexpr float RADIANS = 3.14159265f / 180.0f;

/// The world object (a pointer to it), and its time of day in seconds.
static constexpr uint32_t WORLD_RVA = 0xc65898;
static constexpr size_t WORLD_CLOCK = 0x72c0;

/// The lowest it may stand: below it shadows reach further than the map does.
static constexpr float LOWEST = 25.0f;
/// The highest it gets, at noon.
static constexpr float HIGHEST = 65.0f;
/// The middle of dawn and dusk in Celestion, in hours: the sun crosses the sky between them, the moon from the second.
static constexpr float DAWN = 2.5f;
static constexpr float DUSK = 21.5f;

/// The game's own direction.
static constexpr float GAMES_HEIGHT = 45.0f;
static constexpr float GAMES_ROUND = 45.0f;

/// Where the sun gives way to the moon, and the moon is behind the hills, in degrees. The sun and the moon share the
/// sky for hours: in Algoroc the moon is highest at 16, 52 degrees up at 18 with the sun at 30, and down before 22.
static constexpr float LOW_SUN = 30.0f;
static constexpr float LOW_MOON = 14.0f;

/// How much of its width Nexus's ring keeps: whole, it was streaks all over the sky.
static constexpr float RING_WIDTH_PERCENT = 40.0f;
/// And its inner one of ring_shape.h's.
static constexpr float INNER_WIDTH_PERCENT = 100.0f;
/// How far from upright the moon's leans to the west, in degrees.
static constexpr float MOON_LEAN = 25.0f;
/// How large Algoroc's nebulas are: whole, their pictures of 512 pixels were spread over 68 degrees each, and they are
/// to be as far off as the stars.
static constexpr float NEBULA_PERCENT = 30.0f;

/// What the file asks for.
typedef enum { WAY_GAMES, WAY_FIXED, WAY_DAY, WAY_CLOCK, WAY_SKY, WAY_ORBIT } Way;

// all on the thread that renders
static Way g_way;
static float g_height;
static float g_round;
static float g_day_seconds;
static float g_ring_width;
static float g_inner_width;
static float g_nebula_size;
static float g_low_sun;
static float g_low_moon;
static uint64_t g_started_ms;
static uint64_t g_next_read_ms;
static char g_last_text[32];
static WSModHandover g_handover;
static uint64_t g_stepped_ms;

/// Reads the file, and logs what it says when that changes.
///
/// @param now_ms  The time.
static void read_file(const uint64_t now_ms) {
    char text[sizeof g_last_text] = "";
    char path[WSMOD_MAX_PATH];
    if (wsmod_files_install_path(FILE_PATH, path, sizeof path) && wsmod_files_exists(path)) {
        char* read = wsmod_files_read_text(path);
        if (read && strlen(read) < sizeof text) {
            strcpy(text, read);
        }
        free(read);
    }
    if (strcmp(text, g_last_text) == 0) {
        return;
    }
    strcpy(g_last_text, text);
    g_way = WAY_GAMES;
    if (sscanf(text, "%f %f", &g_height, &g_round) == 2 && g_height >= 10.0f && g_height <= 90.0f) {
        g_way = WAY_FIXED;
        wsmod_log("sun_direction: %.0f degrees high, %.0f round", (double)g_height, (double)g_round);
    }
    else if (sscanf(text, "day %f", &g_day_seconds) == 1 && g_day_seconds >= 10.0f) {
        g_way = WAY_DAY;
        g_started_ms = now_ms;
        wsmod_log("sun_direction: a day in %.0f seconds", (double)g_day_seconds);
    }
    else if (strncmp(text, "orbit", 5) == 0) {
        g_way = WAY_ORBIT;
        float ring = RING_WIDTH_PERCENT;
        float inner = INNER_WIDTH_PERCENT;
        // else: it gives neither or one, and the rest stays
        float lean = MOON_LEAN;
        float nebula = NEBULA_PERCENT;
        (void)sscanf(text, "orbit %f %f %f %f", &ring, &inner, &lean, &nebula);
        g_nebula_size = fminf(fmaxf(nebula, 10.0f), 100.0f) / 100.0f;
        lean = fminf(fmaxf(lean, 5.0f), 70.0f);
        wsmod_orbit_lean_moon(lean);
        g_ring_width = fminf(fmaxf(ring, 5.0f), 500.0f) / 100.0f;
        g_inner_width = fminf(fmaxf(inner, 5.0f), 500.0f) / 100.0f;
        wsmod_log("sun_direction: the sun from the west to the east from 6 to 18, the moon from the south to the north "
                  "after it, the ring %.0f%% as wide, the inner one %.0f%%, the moon's leaning %.0f degrees, "
                  "the nebulas %.0f%% as large", (double)g_ring_width * 100.0, (double)g_inner_width * 100.0,
                  (double)lean, (double)g_nebula_size * 100.0);
    }
    else if (strncmp(text, "sky", 3) == 0) {
        g_way = WAY_SKY;
        g_low_sun = LOW_SUN;
        g_low_moon = LOW_MOON;
        // else: it gives neither or one, and the rest stays
        (void)sscanf(text, "sky %f %f", &g_low_sun, &g_low_moon);
        wsmod_log("sun_direction: from the sun or moon in the sky, the moon once the sun is below %.0f, till it is "
                  "below %.0f", (double)g_low_sun, (double)g_low_moon);
    }
    else if (strncmp(text, "clock", 5) == 0) {
        g_way = WAY_CLOCK;
        wsmod_log("sun_direction: by the world's clock");
    }
    else {
        wsmod_log("sun_direction: the game's own way%s", text[0] ? " (" FILE_PATH " not understood)" : "");
    }
}

/// Where the sun stands at an hour, or at night the moon: up on one side, down on the other.
///
/// @param hour  0 to 24.
static void stand_at(const float hour) {
    const float day = DUSK - DAWN;
    const bool is_day = hour >= DAWN && hour < DUSK;
    const float since_dusk = hour >= DUSK ? hour - DUSK : hour + 24.0f - DUSK;
    const float way = is_day ? (hour - DAWN) / day : since_dusk / (24.0f - day);
    g_height = LOWEST + (HIGHEST - LOWEST) * sinf(way * 180.0f * RADIANS);
    g_round = 90.0f - 180.0f * way;
}

/// Takes the direction from the sky. One lower than LOWEST counts as that high, its shadows as long as they get. With
/// neither sun nor moon to be seen it is the game's own.
///
/// @param now_ms  The time.
/// @return False if the sky cannot be read now: the direction stays as it is.
static bool follow_sky(const uint64_t now_ms) {
    const uint8_t* scene = wsmod_scene_view_world();
    float to_disc[3];
    const WSModSkyLight light = scene ? wsmod_sky_disc(scene, g_low_sun, g_low_moon, to_disc) : WSMOD_SKY_UNKNOWN;
    if (light == WSMOD_SKY_UNKNOWN) {
        return false;
    }
    float height = GAMES_HEIGHT;
    float round_way = GAMES_ROUND;
    if (light != WSMOD_SKY_NEITHER) {
        height = asinf(fminf(to_disc[1], 1.0f)) / RADIANS;
        round_way = atan2f(-to_disc[0], -to_disc[2]) / RADIANS;
    }
    static uint64_t next_line_ms;
    static WSModSkyLight last;
    if (now_ms >= next_line_ms || light != last) {
        next_line_ms = now_ms + 60000;
        last = light;
        if (light == WSMOD_SKY_NEITHER) {
            wsmod_log("sun_direction: neither sun nor moon to be seen, the game's own direction");
        }
        else {
            wsmod_log("sun_direction: the %s stands %.1f degrees high, %.1f round",
                      light == WSMOD_SKY_SUN ? "sun" : "moon", (double)height, (double)round_way);
        }
    }
    g_height = fmaxf(height, LOWEST);
    g_round = round_way;
    return true;
}

/// The world's hour.
///
/// @param hour  Receives it, 0 to 24.
/// @return False if there is no world.
static bool world_hour(float* hour) {
    const uint8_t* const* world = wsmod_game_image_rva_to_ptr(WORLD_RVA, sizeof(void*));
    if (!world || !*world) {
        return false;
    }
    float seconds;
    memcpy(&seconds, *world + WORLD_CLOCK, sizeof seconds);
    *hour = fmodf(seconds / 3600.0f, 24.0f);
    return true;
}

/// Takes the direction from the circle of the one that is up; the game's own where the sky has no sun.
///
/// @param hour  The world's hour.
static void follow_orbit(const float hour) {
    if (!wsmod_sky_orbits_shown()) {
        g_height = GAMES_HEIGHT;
        g_round = GAMES_ROUND;
        return;
    }
    const WSModOrbit up = wsmod_orbit_up(hour);
    float to[3];
    float angles[2];
    wsmod_orbit_stand(up, hour, 0.0f, to);
    wsmod_orbit_angles(to, angles);
    static uint64_t next_line_ms;
    static WSModOrbit last = WSMOD_ORBIT_MOON;
    const uint64_t now_ms = GetTickCount64();
    if (now_ms >= next_line_ms || up != last) {
        next_line_ms = now_ms + 60000;
        last = up;
        wsmod_log("sun_direction: %.1f h, the %s stands %.1f degrees high, %.1f round", (double)hour,
                  up == WSMOD_ORBIT_SUN ? "sun" : "moon", (double)angles[0], (double)angles[1]);
    }
    g_height = fmaxf(angles[0], LOWEST);
    g_round = angles[1];
}

/// Once a frame: works the direction out, and hands it on for the next shadow map.
///
/// @param swap_chain  Not used.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    const uint64_t now_ms = GetTickCount64();
    if (now_ms >= g_next_read_ms) {
        g_next_read_ms = now_ms + READ_INTERVAL_MS;
        read_file(now_ms);
    }
    if (g_way == WAY_GAMES) {
        wsmod_scene_view_set_to_sun(nullptr);
        wsmod_scene_view_set_sunlight(1.0f);
        g_handover.begun = false;
        wsmod_sky_orbits_stop();
        return;
    }
    if (g_way == WAY_DAY) {
        const float days = (float)(now_ms - g_started_ms) / 1000.0f / g_day_seconds;
        stand_at(fmodf(DAWN + 24.0f * days, 24.0f));
    }
    if (g_way == WAY_SKY && !follow_sky(now_ms) && !g_handover.begun) {
        return; // (else what was last seen still counts: a handover under way must end)
    }
    float hour = 0.0f;
    if ((g_way == WAY_CLOCK || g_way == WAY_ORBIT) && !world_hour(&hour)) {
        return;
    }
    if (g_way == WAY_CLOCK) {
        stand_at(hour);
    }
    if (g_way == WAY_ORBIT) {
        follow_orbit(hour);
    }
    const float level = cosf(g_height * RADIANS);
    const float to_sun[3] = {
            -sinf(g_round * RADIANS) * level, sinf(g_height * RADIANS), -cosf(g_round * RADIANS) * level,
        };
    // a long gap, as in a loading screen, is no step of the light's
    const float seconds = fminf((float)(now_ms - g_stepped_ms) / 1000.0f, 0.1f);
    g_stepped_ms = now_ms;
    const float light = wsmod_handover_step(&g_handover, to_sun, seconds);
    wsmod_scene_view_set_to_sun(g_handover.to_light);
    if (g_way == WAY_ORBIT) {
        wsmod_sky_orbits_set(wsmod_scene_view_world(), hour, g_handover.to_light, g_ring_width,
                             g_inner_width, g_nebula_size);
    }
    else {
        wsmod_sky_orbits_stop();
    }
    wsmod_scene_view_set_sunlight(light);
}

/// Needs to be told nothing of the shadow maps, only that the hook is there that turns them.
///
/// @param rendered  Not used.
static void shadows_start([[maybe_unused]] const bool rendered) {
}

static const WSModD3D11Listener LISTENER = {.before_present = before_present};

/// Checks the game's code and asks to be told about each frame.
///
/// @param settings  The section, which has no keys of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    if (!wsmod_scene_view_known()) {
        wsmod_log("sun_direction: the scene's code is not the build this knows, nothing changed");
        return;
    }
    if (!wsmod_sky_orbits_install()) {
        wsmod_log("sun_direction: no orbits");
    }
    if (wsmod_scene_view_watch_shadows(shadows_start) && wsmod_d3d11_listen("sun_direction", &LISTENER)) {
        wsmod_log("sun_direction: shadows are cast as " FILE_PATH " says while that file is there");
    }
}

const WSModFeature wsmod_sun_direction_feature = {
        .name = "sun_direction",
        .enabled_by_default = false,
        .description =
        "# Off by default. A trial: the shadows of the sun cast another way. While wsmod\\sun_direction.txt is there\n"
        "# they are cast as it says: 45 45 (the game's own: how high the sun is, and where round the horizon),\n"
        "# day 120 (a day in 120 seconds), clock (by the world's time) or sky (from\n"
        "# the sun or moon seen; sky 30 14: from the moon once the sun is below 30 degrees, till it is below 14)\n"
        "# or orbit (the sun and moon moved too: the sun from west to east by day, the moon from south to north by\n"
        "# night; orbit 30 150 20 60: Nexus's rings 30% and 150% as wide, leaning 20 degrees, nebulas 60%).\n",
        .keys = nullptr,
        .apply = apply,
    };
