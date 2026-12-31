// test_weather_file.c - host unit tests of `weather`'s `weather_file`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/weather/zone_forecast/weather_file.h"

/// Reads a text that is right.
///
/// @param text  The text.
/// @return What it asks for.
static WSModWeatherWish read(const char* text) {
    WSModWeatherWish wish = {.seconds = -1.0f};
    CHECK(wsmod_weather_file_read(text, &wish));
    return wish;
}

/// What can be asked for.
static void test_right() {
    WSModWeatherWish wish = read("rain\n");
    CHECK(wish.to.rain == 1.0f && wish.to.clouds == 1.0f && wish.seconds == 20.0f);
    wish = read("  rain 50 5\r\n");
    CHECK(wish.to.rain == 0.5f && wish.to.clouds == 1.0f && wish.seconds == 5.0f);
    wish = read("clouds 30");
    CHECK(wish.to.rain == 0.0f && near(wish.to.clouds, 0.3f, 1e-6f) && wish.seconds == 20.0f);
    wish = read("clear 100 0");
    CHECK(wish.to.rain == 0.0f && wish.to.clouds == 0.0f && wish.seconds == 0.0f);
    wish = read("rain 0");
    CHECK(wish.to.rain == 0.0f && wish.to.clouds == 0.0f);
}

/// What is not understood changes nothing.
static void test_wrong() {
    static const char* const texts[] = {
            "", "\n", "snow", "rainy", "rain much", "rain 50 soon", "rain 50 5 5", "rain 101", "rain -1",
            "rain nan", "rain 50 nan", "rain 50 -5", "rain 50 1e9", "rain50", "rain\nclear", "thunderstorm",
        };
    for (size_t i = 0; i < sizeof texts / sizeof texts[0]; i++) {
        WSModWeatherWish wish = {.seconds = -1.0f};
        const bool understood = wsmod_weather_file_read(texts[i], &wish);
        if (understood) {
            printf("understood: %s\n", texts[i]);
        }
        CHECK(!understood && wish.seconds == -1.0f);
    }
}

/// Runs all of them.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_right();
    test_wrong();
    return check_report();
}
