// test_light_facts.c - host unit tests of `light_probe`'s `light_facts`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "features/light_probe/light_facts.h"

#include <math.h>

/// A full-size draw of a shader.
///
/// @param role          The shader's role.
/// @param first_target  Whether it is into the frame's first sun and sky target.
/// @return The draw.
static WSModLightDraw draw_of(const WSModLightingRole role, const bool first_target) {
    const WSModLightDraw draw = {
            .shader = {.role = role, .variant = 51}, .viewport_width = 3440, .viewport_height = 1440,
            .target_width = 3440, .target_height = 1440, .first_target = first_target,
        };
    return draw;
}

/// Each shader's part of the lighting; the plants told by their target; portraits and small targets left out.
static void test_kinds() {
    WSModLightDraw draw = draw_of(WSMOD_LIGHTING_SUN_DEPTH, true);
    CHECK(wsmod_light_kind(&draw) == WSMOD_LIGHT_SUN);
    draw.viewport_width = 64; // a portrait, on the scene's own target
    draw.viewport_height = 64;
    CHECK(wsmod_light_kind(&draw) == WSMOD_LIGHT_NONE);
    draw = draw_of(WSMOD_LIGHTING_SUN_DEPTH, false);
    CHECK(wsmod_light_kind(&draw) == WSMOD_LIGHT_SUN_PLANTS);
    draw.target_height = 128;
    CHECK(wsmod_light_kind(&draw) == WSMOD_LIGHT_NONE);
    draw = draw_of(WSMOD_LIGHTING_SUN, true);
    CHECK(wsmod_light_kind(&draw) == WSMOD_LIGHT_WATER);
    draw = draw_of(WSMOD_LIGHTING_FILL, false);
    CHECK(wsmod_light_kind(&draw) == WSMOD_LIGHT_LAMPS);
    draw = draw_of(WSMOD_LIGHTING_POINT, true);
    CHECK(wsmod_light_kind(&draw) == WSMOD_LIGHT_LAMPS);
    draw = draw_of(WSMOD_LIGHTING_NONE, true);
    CHECK(wsmod_light_kind(&draw) == WSMOD_LIGHT_NONE);
}

/// The sky's light in a direction, summed as the game's shader does.
///
/// @param rows    The constants.
/// @param colour  Which colour.
/// @param x       The direction.
/// @param y       ...
/// @param z       ...
/// @return The light.
static double sky_towards(const float rows[][4], const unsigned colour, const double x, const double y,
                          const double z) {
    const float* linear = rows[colour];
    const float* squares = rows[3 + colour];
    return linear[0] * x + linear[1] * y + linear[2] * z + linear[3] + squares[0] * x * y + squares[1] * y * z +
        squares[2] * z * z + squares[3] * z * x + rows[6][colour] * (x * x - y * y);
}

/// The sky's average compared with one taken over many directions; the sun's numbers from their rows; no sky.
static void test_sun_facts() {
    float rows[10][4] = {
            {0.3f, 0.2f, -0.1f, 0.5f}, {0.1f, 0.4f, 0.2f, 0.6f}, {-0.2f, 0.1f, 0.3f, 0.7f},
            {0.05f, -0.1f, 0.3f, 0.2f}, {0.1f, 0.1f, -0.15f, 0.0f}, {0.0f, 0.2f, 0.09f, -0.1f},
            {0.1f, -0.2f, 0.3f, 0.0f}, {0.0f, 0.6f, 0.8f, 0.0f}, {1.0f, 0.9f, 0.5f, 0.25f}, {0.4f, 0.4f, 0.4f, 0.0f},
        };
    WSModSunFacts facts;
    wsmod_sun_facts(rows, &facts);
    static constexpr unsigned STEPS = 20000;
    for (unsigned colour = 0; colour < 3; colour++) {
        double sum = 0.0;
        for (unsigned i = 0; i < STEPS; i++) { // evenly over the sphere: a golden-angle spiral
            const double z = 1.0 - (2.0 * i + 1.0) / STEPS;
            const double around = sqrt(1.0 - z * z);
            const double angle = 2.399963229728653 * i;
            sum += sky_towards(rows, colour, around * cos(angle), around * sin(angle), z);
        }
        CHECK(fabs(sum / STEPS - (double)facts.sky[colour]) < 1e-3);
    }
    CHECK(facts.shadow_lift == 0.25f && facts.sun[1] == 0.9f && facts.to_sun[2] == 0.8f);
    CHECK(fabsf(facts.sun_brightness - 0.89238f) < 1e-4f);
    CHECK(fabsf(facts.sun_to_sky - facts.sun_brightness / facts.sky_brightness) < 1e-5f);
    for (unsigned row = 0; row < 7; row++) {
        for (unsigned column = 0; column < 4; column++) {
            rows[row][column] = 0.0f;
        }
    }
    wsmod_sun_facts(rows, &facts);
    CHECK(facts.sky_brightness == 0.0f && facts.sun_to_sky == 0.0f);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_kinds();
    test_sun_facts();
    return check_report();
}
