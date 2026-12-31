// test_overcast.c - host unit tests of `weather`'s `overcast`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/weather/weather_effects/overcast.h"

#include <string.h>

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
    wsmod_overcast_light(light, 0.0f);
    wsmod_overcast_backdrop(light, 0.0f);
    CHECK(memcmp(light, before, sizeof light) == 0);
    float sun[] = {0.8f, 0.7f, 0.3f};
    wsmod_overcast_sun(sun, 0.0f);
    CHECK(sun[0] == 0.8f && sun[1] == 0.7f && sun[2] == 0.3f);
    float start = 50.0f;
    float end = 700.0f;
    wsmod_overcast_haze(&start, &end, 0.0f);
    CHECK(start == 50.0f && end == 700.0f);
}

/// Under clouds the light is dimmer, paler, and more alike from all sides, and what is not used stays.
static void test_gray() {
    float light[WSMOD_SKY_LIGHT_COLORS][WSMOD_SKY_LIGHT_STRIDE] = {
            {0.4f, 0.2f, [9] = 5.0f}, {0.6f, 0.2f, [9] = 5.0f}, {1.0f, 0.2f, [9] = 5.0f},
        };
    wsmod_overcast_light(light, 1.0f);
    CHECK(light[1][0] < 0.6f && light[1][0] > 0.3f);
    CHECK(light[2][0] / light[0][0] < 1.5f); // it was 2.5
    CHECK(light[1][1] / light[1][0] < 0.2f); // it was a third
    CHECK(light[1][9] == 5.0f);
    float sun[] = {0.8f, 0.7f, 0.3f};
    float highlight[] = {0.8f, 0.7f, 0.3f};
    wsmod_overcast_sun(sun, 1.0f);
    wsmod_overcast_highlight(highlight, 1.0f);
    CHECK(sun[0] < 0.2f && sun[0] > 0.0f && highlight[0] < sun[0]);
}

/// Clouds change it little by little, always the same way.
static void test_in_between() {
    float last = 1.0f;
    for (int i = 1; i <= 10; i++) {
        float color[] = {1.0f, 1.0f, 1.0f};
        wsmod_overcast_thing(color, (float)i / 10.0f);
        CHECK(color[0] < last && near(color[0], last, 0.05f));
        last = color[0];
        float start = 50.0f;
        float end = 700.0f;
        wsmod_overcast_haze(&start, &end, (float)i / 10.0f);
        CHECK(start < 50.0f && end < 700.0f && end > start);
    }
}

/// Runs all of them.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_clear();
    test_gray();
    test_in_between();
    return check_report();
}
