// time_of_day.c - reading the file and holding the world's clock (see time_of_day.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "time_of_day.h"

#include "world_clock.h"

#include "../../platform/d3d11/hooks.h"
#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/log.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define FILE_PATH "wsmod\\time_of_day.txt"
/// How often the file is read, in milliseconds.
static constexpr uint64_t READ_INTERVAL_MS = 250;

/// The world object (a pointer to it).
static constexpr uint32_t WORLD_RVA = 0xc65898;
// where the world works its time out each frame (in FUN_1403e85d0): the rate, then what is taken off, then the time
static constexpr uint32_t RATE_READ_RVA = 0x3e87c3;
#define RATE_READ "F3 0F 10 8E CC 72 00 00"
static constexpr uint32_t BASE_READ_RVA = 0x3e87ed;
#define BASE_READ "F3 0F 58 86 C4 72 00 00"
static constexpr uint32_t TIME_WRITE_RVA = 0x3e8803;
#define TIME_WRITE "F3 0F 11 86 C0 72 00 00"

// all on the thread that renders, which is the one the world is updated on
static uint64_t g_next_read_ms;
static bool g_wanted;
static float g_seconds;
static float g_day_seconds; // how long a day that runs takes; 0: the clock stands
static uint64_t g_started_ms; // when that day began
static char g_last_text[32];
static WSModWorldClock g_clock;

/// Reads the file, and logs what it says when that changes.
static void read_file() {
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
    g_wanted = wsmod_running_day_read(text, &g_seconds, &g_day_seconds);
    if (g_wanted) {
        g_started_ms = GetTickCount64();
        wsmod_log("time_of_day: a day in %.0f seconds", (double)g_day_seconds);
        return;
    }
    g_day_seconds = 0.0f;
    g_wanted = wsmod_time_read(text, &g_seconds);
    if (g_wanted) {
        const unsigned minutes = (unsigned)g_seconds / 60;
        wsmod_log("time_of_day: the world's clock stands at %02u:%02u", minutes / 60, minutes % 60);
    } else {
        wsmod_log("time_of_day: %s", text[0] ? FILE_PATH " not understood (day, night, 22 or 22:30): the clock runs"
                                             : "the clock runs");
    }
}

/// Once a frame: holds the clock, or lets it go.
///
/// @param swap_chain  Not used.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    const uint64_t now_ms = GetTickCount64();
    if (now_ms >= g_next_read_ms) {
        g_next_read_ms = now_ms + READ_INTERVAL_MS;
        read_file();
    }
    if (!g_wanted && !g_clock.held) {
        return;
    }
    uint8_t* const* world = wsmod_game_image_rva_to_ptr(WORLD_RVA, sizeof(void*));
    if (!world || !*world) {
        g_clock.held = false; // it went with its world
        return;
    }
    uint8_t* clock = *world + WSMOD_WORLD_CLOCK;
    if (g_wanted) {
        const float passed = (float)(now_ms - g_started_ms) / 1000.0f;
        const float seconds = g_day_seconds > 0.0f ? wsmod_running_day_time(g_seconds, g_day_seconds, passed)
                                                   : g_seconds;
        wsmod_world_clock_hold(&g_clock, clock, seconds);
    } else {
        wsmod_world_clock_release(&g_clock, clock);
    }
}

static const WSModD3D11Listener LISTENER = {.before_present = before_present};

/// Checks that the game keeps its clock where this expects, and asks to be told about each frame.
///
/// @param settings  The section, which has no keys of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    if (!wsmod_game_image_matches_pattern(RATE_READ_RVA, RATE_READ) ||
        !wsmod_game_image_matches_pattern(BASE_READ_RVA, BASE_READ) ||
        !wsmod_game_image_matches_pattern(TIME_WRITE_RVA, TIME_WRITE)) {
        wsmod_log("time_of_day: the world's clock is not the build this knows, nothing changed");
        return;
    }
    if (wsmod_d3d11_listen("time_of_day", &LISTENER)) {
        wsmod_log("time_of_day: the world's clock stands at the time in " FILE_PATH " while that file is there");
    }
}

const WSModFeature wsmod_time_of_day_feature = {
        .name = "time_of_day",
        .enabled_by_default = false,
        .description =
        "# Off by default. A diagnostic: day or night on demand, to look at the lighting. While the file\n"
        "# wsmod\\time_of_day.txt is there the world stands at the time in it: day, night, 22 or 22:30; or a day\n"
        "# runs from it, 5:00 120 in 120 seconds. Only what you see changes; the server is told nothing.\n",
        .keys = nullptr,
        .apply = apply,
    };
