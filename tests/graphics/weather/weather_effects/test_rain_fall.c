// test_rain_fall.c - host unit tests of `weather`'s `rain_fall`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/weather/weather_effects/rain_fall.h"
#include "graphics/weather/weather_effects/rain_sizes.h"

#include <math.h>

static const WSModRainLook LOOK = {
        .drops = 1000.0f, .opacity = 0.5f, .width_m = 0.01f, .length_m = 0.6f, .speed = 13.0f, .slant = 0.2f,
        .near_m = 2.0f, .light = 2.0f, .splashes = 500.0f, .splash_m = 0.05f, .splash_opacity = 0.5f,
    };
/// A camera that looks along the world's z, as the game writes its matrix: a place's numbers one after the other.
static const float TO_CLIP[16] = {
        1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, -4450.0f, 1680.0f, 2177.0f, 2177.0f,
    };
static const float EYE[3] = {4450.0f, -840.0f, -2177.0f};
static const float LIGHT[3] = {0.1f, 0.2f, 0.3f};
static const float PLAYER[3] = {4451.0f, -842.0f, -2170.0f};
static const WSModRainView VIEW = {
        .to_clip = TO_CLIP, .eye = EYE, .player = PLAYER, .light = LIGHT, .height = 1000,
    };

/// The numbers at the rain there is.
///
/// @param rain  How hard it rains.
/// @return Them.
static WSModRainRows rows_at(const float rain) {
    WSModRainRows rows;
    CHECK(wsmod_rain_rows(&LOOK, rain, &VIEW, &rows).drops > 0);
    return rows;
}

/// Where a drop is in its box, as rain.hlsl works it out, along one of the axes.
///
/// @param rows    The numbers.
/// @param axis    0, 1, or 2.
/// @param scale   1, or WSMOD_RAIN_FAR for the farther box.
/// @param faster  By how many steps it falls faster.
/// @param slant   And more aslant.
/// @return From 0 to 1.
static double place_in_box(const WSModRainRows* rows, const int axis, const int scale, const int faster,
                           const int slant) {
    const double box = (axis == 1 ? WSMOD_RAIN_UP_M : WSMOD_RAIN_ACROSS_M) * scale;
    const double aslant = axis == 1 ? 0.0 : (double)slant / WSMOD_RAIN_STEPS;
    const double moved = rows->fallen[axis] * (1.0 + (double)faster / WSMOD_RAIN_STEPS) +
        fabs((double)rows->fallen[1]) * aslant;
    const double at = (moved - (double)rows->eye[axis]) / box;
    return at - floor(at);
}

/// No drop jumps, in either box and however it differs, also when what has fallen starts anew.
static void test_no_jump() {
    static constexpr float FRAME = 0.02f;
    const float most = LOOK.speed * 1.2f * FRAME;
    // to right before it starts anew
    const float whole = (float)WSMOD_RAIN_PERIOD_M / LOOK.speed;
    for (int i = 0; i < 100; i++) {
        wsmod_rain_fall(&LOOK, 1.0f, whole / 100.0f - 0.01f);
    }
    bool started_anew = false;
    WSModRainRows before = rows_at(1.0f);
    for (int i = 0; i < 150; i++) {
        wsmod_rain_fall(&LOOK, 1.0f, FRAME);
        const WSModRainRows rows = rows_at(1.0f);
        started_anew = started_anew || fabsf(rows.fallen[1]) < fabsf(before.fallen[1]);
        for (int n = 0; n < 3 * 2 * 3; n++) {
            const int axis = n % 3;
            const int scale = n / 3 % 2 ? WSMOD_RAIN_FAR : 1;
            const int differs = n / 6 - 1; // -1 to 1
            const int faster = differs * WSMOD_RAIN_SPEED_STEPS;
            const int slant = differs * WSMOD_RAIN_SLANT_STEPS;
            const double box = (axis == 1 ? WSMOD_RAIN_UP_M : WSMOD_RAIN_ACROSS_M) * scale;
            double step = fabs(place_in_box(&rows, axis, scale, faster, slant) -
                               place_in_box(&before, axis, scale, faster, slant));
            step = fmin(step, 1.0 - step) * box;
            CHECK(step < (double)most);
        }
        before = rows;
    }
    CHECK(started_anew);
}

/// The matrix is the game's, moved to the camera.
static void test_view() {
    const WSModRainRows rows = rows_at(1.0f);
    // a place 5 m in front, 1 to the side, and 2 up
    const float from_eye[4] = {1.0f, 2.0f, 5.0f, 1.0f};
    float clip[4] = {};
    for (int row = 0; row < 4; row++) {
        for (int i = 0; i < 4; i++) {
            clip[row] += rows.to_clip[row][i] * from_eye[i];
        }
    }
    CHECK(near(clip[0], 1.0f, 1e-4f) && near(clip[1], 4.0f, 1e-4f) && near(clip[2], 5.0f, 1e-4f) &&
        near(clip[3], 5.0f, 1e-4f));
    CHECK(near(rows.pixel, 1.0f / 2000.0f, 1e-7f)); // half a pixel: the picture is a meter high a meter away
    CHECK(near(rows.color[1], 0.4f, 1e-6f) && near(rows.half_width_m, 0.005f, 1e-7f));
}

/// Harder rain is more of it, faster and longer, and all of it leans one way.
static void test_how_hard() {
    const WSModRainRows light = rows_at(0.2f);
    const WSModRainRows heavy = rows_at(1.0f);
    WSModRainRows rows;
    const WSModRainAmount few = wsmod_rain_rows(&LOOK, 0.2f, &VIEW, &rows);
    const WSModRainAmount many = wsmod_rain_rows(&LOOK, 1.0f, &VIEW, &rows);
    CHECK(few.drops == 400 && few.splashes == 100 && many.drops == 2000 && many.splashes == 500);
    CHECK(heavy.speed[1] == -13.0f && light.speed[1] > heavy.speed[1] && light.speed[1] < -5.0f);
    CHECK(light.length_m < heavy.length_m && light.opacity == heavy.opacity);
    CHECK(near(light.speed[0] / light.speed[1], heavy.speed[0] / heavy.speed[1], 1e-5f));
    CHECK(near(hypotf(heavy.speed[0], heavy.speed[2]) / 13.0f, LOOK.slant, 1e-3f));
}

/// The drops are as bright as what an even sky lights, and no brighter with some sun: four times that was a white
/// curtain in the game.
static void test_light() {
    float block[WSMOD_SUN_BLOCK_FLOATS] = {};
    for (size_t color = 0; color < 3; color++) {
        // the light of a sky that is 0.3 bright all over, as the game has it: divided by 0.282
        block[WSMOD_SUN_BLOCK_SKY + color * WSMOD_SUN_BLOCK_SKY_STRIDE] = 0.3f / 0.28209481f;
    }
    float light[3];
    wsmod_rain_light(block, light);
    CHECK(near(light[0], 0.3f, 1e-4f) && near(light[1], 0.3f, 1e-4f) && near(light[2], 0.3f, 1e-4f));
    block[WSMOD_SUN_BLOCK_SUN] = 0.1f;
    wsmod_rain_light(block, light);
    CHECK(light[0] > 0.3f && light[0] < 0.4f && near(light[2], 0.3f, 1e-4f));
}

/// Whether an amount is nothing at all.
///
/// @param amount  The amount.
/// @return True if so.
static bool is_nothing(const WSModRainAmount amount) {
    return amount.drops == 0 && amount.splashes == 0;
}

/// Splashes: where the player is from the camera, how far the depth says something is, and that their turns never end.
static void test_splashes() {
    // a camera with a near plane at 0.1 m and a far one at 3,072, turned to the side
    const float far_part = 3072.0f / (3072.0f - 0.1f);
    const float to_clip[16] = {
            0.0f, 0.0f, far_part, 1.0f, 0.0f, 2.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f,
            2177.0f, 1680.0f, -4450.0f * far_part - 0.1f * far_part, -4450.0f,
        };
    WSModRainView view = VIEW;
    view.to_clip = to_clip;
    WSModRainRows rows;
    CHECK(!is_nothing(wsmod_rain_rows(&LOOK, 1.0f, &view, &rows)));
    CHECK(rows.player[0] == 1.0f && rows.player[1] == -2.0f && rows.player[2] == 7.0f);
    for (float meters = 1.0f; meters < 40.0f; meters *= 1.7f) {
        const float depth = (far_part * meters - 0.1f * far_part) / meters;
        CHECK(near(rows.to_meters[1] / (depth - rows.to_meters[0]), meters, 0.02f * meters));
    }
    float last = rows.turns;
    bool started_anew = false;
    for (int i = 0; i < 2000; i++) {
        wsmod_rain_fall(&LOOK, 1.0f, 1.0f);
        const WSModRainRows next = rows_at(1.0f);
        started_anew = started_anew || next.turns < last;
        CHECK(next.turns >= 0.0f && next.turns < (float)WSMOD_SPLASH_TURNS);
        last = next.turns;
    }
    CHECK(started_anew);
    CHECK(WSMOD_RAIN_PERIOD_M % WSMOD_SPLASH_ACROSS_M == 0); // or they would leap as the camera crosses it
}

/// The map of roofs: where its middle is from the camera, and that it is of rain that falls as the drops do.
static void test_roofs() {
    static WSModRoofMap roofs;
    float slant[2];
    wsmod_rain_slant(&LOOK, slant);
    const float middle[3] = {4460.0f, -845.0f, -2180.0f};
    wsmod_roof_map_start(&roofs, middle, slant);
    WSModRainView view = VIEW;
    view.roofs = &roofs;
    WSModRainRows rows;
    CHECK(!is_nothing(wsmod_rain_rows(&LOOK, 0.4f, &view, &rows)));
    CHECK(rows.has_roofs == 1.0f && rows.roof_middle[0] == 10.0f && rows.roof_middle[1] == -5.0f &&
        rows.roof_middle[2] == -3.0f);
    CHECK(near(rows.speed[0] / -rows.speed[1], rows.roof_slant[0], 1e-6f));
    CHECK(near(rows.speed[2] / -rows.speed[1], rows.roof_slant[1], 1e-6f));
    CHECK(rows_at(1.0f).has_roofs == 0.0f);
}

/// No rain is nothing to draw.
static void test_none() {
    WSModRainRows rows;
    CHECK(is_nothing(wsmod_rain_rows(&LOOK, 0.0f, &VIEW, &rows)));
    CHECK(is_nothing(wsmod_rain_rows(&LOOK, NAN, &VIEW, &rows)));
    WSModRainView no_picture = VIEW;
    no_picture.height = 0;
    CHECK(is_nothing(wsmod_rain_rows(&LOOK, 1.0f, &no_picture, &rows)));
}

/// Runs all of them.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_no_jump();
    test_view();
    test_how_hard();
    test_light();
    test_splashes();
    test_roofs();
    test_none();
    return check_report();
}
