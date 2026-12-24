// tune_file.c - reading the settings from the file (see tune_file.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "tune_file.h"

#include "../../platform/files.h"
#include "../../platform/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/// How often the file is read, in milliseconds.
static constexpr uint64_t READ_INTERVAL_MS = 250;
/// The most of it that is read.
static constexpr size_t MAX_TEXT = 1024;

static uint64_t g_next_read_ms;
static char g_last_text[MAX_TEXT]; ///< The file as it was last read; empty for none.
static bool g_read_before;

/// Reads the file.
///
/// @param text  Receives it, empty if it is not there or too long.
static void read_text(char text[MAX_TEXT]) {
    text[0] = '\0';
    char path[WSMOD_MAX_PATH];
    if (!wsmod_files_install_path("wsmod\\lighting_tune.txt", path, sizeof path) || !wsmod_files_exists(path)) {
        return;
    }
    char* read = wsmod_files_read_text(path);
    if (read && strlen(read) < MAX_TEXT) {
        strcpy(text, read);
    }
    free(read);
}

/// Only a changed file is looked at closer.
bool wsmod_lighting_tune(const uint64_t now_ms, const WSModLightingOptions* settings, WSModLightingOptions* options) {
    if (now_ms < g_next_read_ms) {
        return false;
    }
    g_next_read_ms = now_ms + READ_INTERVAL_MS;
    char text[MAX_TEXT];
    read_text(text);
    if (g_read_before && strcmp(text, g_last_text) == 0) {
        return false;
    }
    g_read_before = true;
    strcpy(g_last_text, text);
    WSModLightingOptions read = *settings;
    char error[160];
    if (!wsmod_lighting_options_tune(text, &read, error, sizeof error)) {
        wsmod_log("lighting: wsmod\\lighting_tune.txt not used (%s)", error);
        return false;
    }
    *options = read;
    wsmod_log("lighting: tuned: sun_from_sky_percent %u, moon_saturation_percent %u, sky_percent %u, "
              "sky_night_percent %u, "
              "sky_brightness_percent %u, sky_haze_percent %u, keep_hue_percent %u, "
              "sun_shine_percent %u, fog_overhead %s, room_night_percent %u, "
              "room_day_percent %u, lamp_night_percent %u, lamp_day_percent %u, lamp_reach_percent %u, "
              "highlight_start_percent %u, bloom_limit_percent %u",
              read.sun_from_sky_percent, read.moon_saturation_percent, read.sky_percent, read.sky_night_percent,
              read.sky_brightness_percent,
              read.sky_haze_percent, read.keep_hue_percent,
              read.sun_shine_percent, read.fog_overhead ? "yes" : "no", read.room_night_percent,
              read.room_day_percent, read.lamp_night_percent, read.lamp_day_percent, read.lamp_reach_percent,
              read.highlight_start_percent, read.bloom_limit_percent);
    return true;
}
