// test_overcast.c - host unit tests of `weather`'s `overcast`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/weather/weather_effects/overcast.h"

#include <string.h>

static const WSModWeather CLEAR = {.clouds = 0.0f, .rain = 0.0f};
static const WSModWeather DRIZZLE = {.clouds = 1.0f, .rain = 0.15f};
static const WSModWeather DOWNPOUR = {.clouds = 1.0f, .rain = 1.0f};

/// Without clouds nothing changes at all.
static void test_clear() {
    float light[WSMOD_SKY_LIGHT_COLORS][WSMOD_SKY_LIGHT_STRIDE];
    float before[WSMOD_SKY_LIGHT_COLORS][WSMOD_SKY_LIGHT_STRIDE];
    for (size_t color = 0; color < WSMOD_SKY_LIGHT_COLORS; color++) {
        for (size_t i = 0; i < WSMOD_SKY_LIGHT_STRIDE; i++) {
            light[color][i] = (float)(color + 1) * 0.1f - (float)i * 0.03f;
        }
    }
    memcpy(before, light, sizeof before);
    wsmod_overcast_light(light, &CLEAR);
    wsmod_overcast_backdrop(light, &CLEAR);
    CHECK(memcmp(light, before, sizeof light) == 0);
    float sun[] = {0.8f, 0.7f, 0.3f};
    wsmod_overcast_sun(sun, &CLEAR);
    CHECK(sun[0] == 0.8f && sun[1] == 0.7f && sun[2] == 0.3f);
    float start = 50.0f;
    float end = 700.0f;
    wsmod_overcast_haze(&start, &end, &CLEAR);
    CHECK(start == 50.0f && end == 700.0f);
}

/// Under clouds the light is dimmer, paler, and more alike from all sides, and what is not used stays.
static void test_gray() {
    float light[WSMOD_SKY_LIGHT_COLORS][WSMOD_SKY_LIGHT_STRIDE] = {
            {0.4f, 0.2f, [9] = 5.0f}, {0.6f, 0.2f, [9] = 5.0f}, {1.0f, 0.2f, [9] = 5.0f},
        };
    wsmod_overcast_light(light, &DOWNPOUR);
    CHECK(light[1][0] < 0.6f && light[1][0] > 0.3f);
    CHECK(light[2][0] / light[0][0] < 1.5f); // it was 2.5
    CHECK(light[1][1] / light[1][0] < 0.2f); // it was a third
    CHECK(light[1][9] == 5.0f);
    float sun[] = {0.8f, 0.7f, 0.3f};
    float highlight[] = {0.8f, 0.7f, 0.3f};
    wsmod_overcast_sun(sun, &DOWNPOUR);
    wsmod_overcast_highlight(highlight, &DOWNPOUR);
    CHECK(sun[0] < 0.2f && sun[0] > 0.0f && highlight[0] < sun[0]);
}

/// How bright a white thing in the sky is, and where its haze ends.
///
/// @param weather  The weather.
/// @param end      Receives that, in meters.
/// @return The first.
static float gray_of(const WSModWeather* weather, float* end) {
    float color[] = {1.0f, 1.0f, 1.0f};
    wsmod_overcast_thing(color, weather);
    float start = 50.0f;
    *end = 700.0f;
    wsmod_overcast_haze(&start, end, weather);
    CHECK(*end > start);
    return color[0];
}

/// It gets darker little by little as clouds come, and then as it rains harder.
static void test_in_between() {
    float last_end;
    float last = gray_of(&CLEAR, &last_end);
    for (int i = 1; i <= 20; i++) {
        const WSModWeather weather = {
                .clouds = i < 10 ? (float)i / 10.0f : 1.0f, .rain = i > 10 ? (float)(i - 10) / 10.0f : 0.0f,
            };
        float end;
        const float gray = gray_of(&weather, &end);
        CHECK(gray < last && near(gray, last, 0.05f) && end < last_end && near(end, last_end, 30.0f));
        last = gray;
        last_end = end;
    }
}

/// A drizzle has a sky not much darker than a fine day's, and a downpour one that is.
static void test_by_rain() {
    float drizzle_end;
    float downpour_end;
    const float drizzle = gray_of(&DRIZZLE, &drizzle_end);
    const float downpour = gray_of(&DOWNPOUR, &downpour_end);
    CHECK(drizzle > 0.8f && drizzle < 0.95f && downpour < 0.65f);
    CHECK(drizzle_end > 550.0f && downpour_end < 500.0f);
    float light[WSMOD_SKY_LIGHT_COLORS][WSMOD_SKY_LIGHT_STRIDE] = {{0.4f}, {0.6f}, {1.0f}};
    float sun[] = {0.8f, 0.7f, 0.3f};
    wsmod_overcast_light(light, &DRIZZLE);
    wsmod_overcast_sun(sun, &DRIZZLE);
    CHECK(light[1][0] > 0.5f && sun[0] > 0.2f && sun[0] < 0.4f);
}

/// Runs all of them.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_clear();
    test_gray();
    test_in_between();
    test_by_rain();
    return check_report();
}
