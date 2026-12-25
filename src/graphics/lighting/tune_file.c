// tune_file.c - reading the settings from the file (see tune_file.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "tune_file.h"

#include "../../platform/files.h"
#include "../../platform/log.h"

static WSModFileText g_file;
static bool g_known; ///< Its path is.

/// Only a changed file is looked at closer.
bool wsmod_lighting_tune(const uint64_t now_ms, const WSModLightingOptions* settings, WSModLightingOptions* options) {
    if (!g_known) {
        g_known = true;
        (void)wsmod_file_text_init(&g_file, "wsmod\\lighting_tune.txt"); // else: never there
    }
    if (!wsmod_file_text_changed(&g_file, now_ms)) {
        return false;
    }
    WSModLightingOptions read = *settings;
    char error[160];
    if (!wsmod_lighting_options_tune(g_file.text, &read, error, sizeof error)) {
        wsmod_log("lighting: wsmod\\lighting_tune.txt not used (%s)", error);
        return false;
    }
    *options = read;
    wsmod_log("lighting: tuned: sun_from_sky_percent %u, moon_saturation_percent %u, sky_percent %u, "
              "sky_night_percent %u, "
              "sky_brightness_percent %u, sky_haze_percent %u, keep_hue_percent %u, "
              "sun_shine_percent %u, room_to_shade_percent %u, room_glow_start_percent %u, ground_most_percent %u, "
              "lamp_most_percent %u, lamp_least_percent %u, lamp_reach_percent %u, "
              "highlight_start_percent %u, bloom_limit_percent %u",
              read.sun_from_sky_percent, read.moon_saturation_percent, read.sky_percent, read.sky_night_percent,
              read.sky_brightness_percent,
              read.sky_haze_percent, read.keep_hue_percent,
              read.sun_shine_percent, read.room_to_shade_percent, read.room_glow_start_percent, read.ground_most_percent,
              read.lamp_most_percent, read.lamp_least_percent, read.lamp_reach_percent,
              read.highlight_start_percent, read.bloom_limit_percent);
    return true;
}
