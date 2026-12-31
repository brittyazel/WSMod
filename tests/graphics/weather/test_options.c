// test_options.c - host unit tests of `weather`'s `options`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "graphics/weather/options.h"

#include <string.h>

OPTIONS_READER(read_weather, WSModWeatherOptions, wsmod_weather_options_read)

/// Runs the checks every feature's options get, with the debug_* keys only in diagnostics.ini.
static void test_options() {
    static const char texts[] = WSMOD_WEATHER_DEFAULT_SETTINGS WSMOD_WEATHER_DIAGNOSTICS_SETTINGS;
    check_options("weather", WSMOD_WEATHER_KEYS, texts, read_weather, sizeof(WSModWeatherOptions));
    check_split("weather", WSMOD_WEATHER_DEFAULT_SETTINGS, WSMOD_WEATHER_DIAGNOSTICS_SETTINGS);
    char err[256];
    WSModWeatherOptions options;
    CHECK(read_options("weather", "debug_tune = yes\n", read_weather, &options, err, sizeof err) &&
        options.debug_tune && !options.debug_log_cost && options.look.drops > 0.0f);
}

/// debug_tune's file: what it sets is read, the rest is as fixed, and a wrong file changes nothing.
static void test_look() {
    char err[256];
    WSModRainLook fixed;
    CHECK(wsmod_weather_look_read("", &fixed, err, sizeof err));
    WSModRainLook look;
    CHECK(wsmod_weather_look_read("length_cm = 90\nopacity_percent = 20\n", &look, err, sizeof err));
    CHECK(near(look.length_m, 0.9f, 1e-5f) && near(look.opacity, 0.2f, 1e-5f) && look.speed == fixed.speed &&
        look.drops == fixed.drops && look.light == fixed.light);
    const WSModRainLook before = look;
    CHECK(!wsmod_weather_look_read("length_cm = 1\nlenght_cm = 2\n", &look, err, sizeof err));
    CHECK(strstr(err, "lenght_cm") != nullptr);
    CHECK(!wsmod_weather_look_read("drops = 200001\n", &look, err, sizeof err));
    CHECK(memcmp(&look, &before, sizeof look) == 0);
}

/// Runs all of them.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_options();
    test_look();
    return check_report();
}
