// skybox_orbit.c - the world's clock, and who is told where the light is (see skybox_orbit.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "skybox_orbit.h"

#include "orbit.h"
#include "sky_orbits.h"

#include "../../platform/d3d11/hooks.h"
#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/game/sky_light.h"
#include "../../platform/log.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

#define OFF_SWITCH_PATH "wsmod\\skybox_orbit_off"
static constexpr uint64_t SWITCH_INTERVAL_MS = 1000;

/// The world object (a pointer to it), and its time of day in seconds.
static constexpr uint32_t WORLD_RVA = 0xc65898;
static constexpr size_t WORLD_CLOCK = 0x72c0;

static WSModFileSwitch g_off_switch;
static uint64_t g_last_ms;
static float g_last_hour;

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

/// Logs when the sun hands over to the moon, or the moon to it.
///
/// @param up  Which is up.
static void note_up(const WSModOrbit up) {
    static bool said;
    static WSModOrbit last;
    if (!said || up != last) {
        said = true;
        last = up;
        wsmod_log("skybox_orbit: the %s is up", up == WSMOD_ORBIT_SUN ? "sun" : "moon");
    }
}

/// Gives the sky and the light back to the game at once.
static void give_back() {
    wsmod_sky_orbits_stop();
    wsmod_sky_light_leap();
}

/// Once a frame: says where the light is, then has the next sky put on its circles.
///
/// @param swap_chain  Not used.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    const uint64_t now_ms = GetTickCount64();
    // a long gap, as in a loading screen, is no step of the light's
    const float seconds = fminf((float)(now_ms - g_last_ms) / 1000.0f, 0.1f);
    g_last_ms = now_ms;
    if (wsmod_file_switch_changed(&g_off_switch, now_ms)) {
        wsmod_log("skybox_orbit: %s", g_off_switch.on ? "off (" OFF_SWITCH_PATH " is there)" : "back on");
    }
    if (g_off_switch.on) {
        wsmod_sky_orbits_stop();
        wsmod_sky_light_say(nullptr, seconds);
        return;
    }
    float hour;
    if (!world_hour(&hour)) { // the character screen's skies are its own
        give_back();
        return;
    }
    if (wsmod_orbit_leapt(g_last_hour, hour)) {
        wsmod_sky_light_leap();
    }
    g_last_hour = hour;
    if (wsmod_sky_orbits_shown()) {
        const WSModOrbit up = wsmod_orbit_up(hour);
        float to_light[3];
        wsmod_orbit_stand(up, hour, 0.0f, to_light);
        note_up(up);
        wsmod_sky_light_say(to_light, seconds);
    }
    else {
        wsmod_sky_light_say(nullptr, seconds);
    }
    float cast_from[3];
    const bool turned = wsmod_sky_light_cast_from(cast_from);
    wsmod_sky_orbits_set(wsmod_scene_view_world(), hour, turned ? cast_from : nullptr);
}

// (once the device is another no frame is reported, but the game goes on working its sky out)
static const WSModD3D11Listener LISTENER = {.device_lost = give_back, .before_present = before_present};

/// Checks the game's code and asks to be told about each frame.
///
/// @param settings  The section, which has no keys of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    if (!wsmod_scene_view_known() || !wsmod_sky_orbits_install()) {
        wsmod_log("skybox_orbit: the sky's code is not the build this knows, nothing changed");
        return;
    }
    // else: never there
    (void)wsmod_file_switch_init(&g_off_switch, OFF_SWITCH_PATH, SWITCH_INTERVAL_MS);
    // else: the sky goes round all the same, and what it lights stays as it was
    (void)wsmod_sky_light_start();
    if (wsmod_d3d11_listen("skybox_orbit", &LISTENER)) {
        wsmod_log("skybox_orbit: on");
    }
}

const WSModFeature wsmod_skybox_orbit_feature = {
        .name = "skybox_orbit",
        .enabled_by_default = false,
        .description =
        "# Off by default: an experiment. A sky that goes round: the sun from the west to the east by day, the moon\n"
        "# from the south to the north by night, each half of the day, with a planet, the stars and Nexus's rings.\n"
        "# The shadows and godrays features follow the sun and moon while this is on. So far looked at in Algoroc\n",
        .keys = nullptr,
        .apply = apply,
    };
