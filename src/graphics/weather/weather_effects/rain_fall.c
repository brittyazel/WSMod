// rain_fall.c - see rain_fall.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "rain_fall.h"

#include "rain_sizes.h"

#include "../../../platform/game/shading.h"

#include <math.h>
#include <string.h>

/// Light rain falls slower, in shorter streaks: what is left of both when it hardly rains.
static constexpr float LEAST_SPEED = 0.65f;
static constexpr float LEAST_LENGTH = 0.5f;
/// The wind's way along the ground, a unit vector: that in which the game's own rain leans.
static constexpr float WIND[2] = {0.95f, -0.31f};

/// How much of the sun's light is in the drops, next to all of the sky's.
static constexpr float SUN_IN_DROPS = 0.25f;

/// How far the rain has fallen, in meters: less than WSMOD_RAIN_PERIOD_M each way.
static double g_fallen[3];
/// How many splashes there were in each place: less than WSMOD_SPLASH_TURNS.
static double g_turns;

/// Which way the rain falls, and how fast.
///
/// @param look   How it looks.
/// @param rain   How hard it rains, 0 to 1.
/// @param speed  Receives it, in meters a second.
static void speed_of(const WSModRainLook* look, const float rain, float speed[3]) {
    const float down = look->speed * (LEAST_SPEED + (1.0f - LEAST_SPEED) * rain);
    float slant[2];
    wsmod_rain_slant(look, slant);
    speed[0] = slant[0] * down;
    speed[1] = -down;
    speed[2] = slant[1] * down;
}

/// The wind's way, as far as the look has it.
void wsmod_rain_slant(const WSModRainLook* look, float slant[2]) {
    slant[0] = WIND[0] * look->slant;
    slant[1] = WIND[1] * look->slant;
}

/// Each way by itself, starting anew after the period.
void wsmod_rain_fall(const WSModRainLook* look, const float rain, const float seconds) {
    float speed[3];
    speed_of(look, rain, speed);
    for (int i = 0; i < 3; i++) {
        g_fallen[i] = fmod(g_fallen[i] + (double)speed[i] * (double)seconds, (double)WSMOD_RAIN_PERIOD_M);
    }
    g_turns = fmod(g_turns + (double)seconds / WSMOD_SPLASH_S, (double)WSMOD_SPLASH_TURNS);
}

/// The sky's light on average is the first of its nine numbers for a color, times what the game's shaders have for it.
void wsmod_rain_light(const float block[WSMOD_SUN_BLOCK_FLOATS], float light[3]) {
    for (size_t color = 0; color < 3; color++) {
        const float sky = block[WSMOD_SUN_BLOCK_SKY + color * WSMOD_SUN_BLOCK_SKY_STRIDE] * WSMOD_SKY_EVEN;
        const float sun = block[WSMOD_SUN_BLOCK_SUN + color] * SUN_IN_DROPS;
        light[color] = sky + sun;
    }
}

/// The matrix is moved to the camera first: a place in the world has too many digits for the graphics card's floats.
WSModRainAmount wsmod_rain_rows(const WSModRainLook* look, const float rain, const WSModRainView* view,
                                WSModRainRows* rows) {
    WSModRainAmount amount = {.drops = 0, .splashes = 0};
    if (!(rain > 0.0f) || view->height == 0) {
        return amount;
    }
    memset(rows, 0, sizeof *rows);
    for (int row = 0; row < 4; row++) {
        double at_eye = view->to_clip[3 * 4 + row];
        for (int axis = 0; axis < 3; axis++) {
            rows->to_clip[row][axis] = view->to_clip[axis * 4 + row];
            at_eye += (double)view->to_clip[axis * 4 + row] * (double)view->eye[axis];
        }
        rows->to_clip[row][3] = (float)at_eye;
    }
    speed_of(look, rain, rows->speed);
    for (int i = 0; i < 3; i++) {
        rows->fallen[i] = (float)g_fallen[i];
        rows->eye[i] = (float)fmod((double)view->eye[i], (double)WSMOD_RAIN_PERIOD_M);
        rows->color[i] = view->light[i] * look->light;
    }
    rows->length_m = look->length_m * (LEAST_LENGTH + (1.0f - LEAST_LENGTH) * rain);
    rows->half_width_m = look->width_m * 0.5f;
    // how much of half the picture's height a meter takes, one meter away
    const float* up = rows->to_clip[1];
    const float zoom = sqrtf(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
    rows->pixel = zoom > 0.0f ? 1.0f / (zoom * (float)view->height) : 0.0f;
    rows->opacity = look->opacity;
    rows->near_m = look->near_m;
    // clip z is how far along the view a place is, times one number, plus another; the depth is that by how far it is
    const float* depth = rows->to_clip[2];
    const float* along = rows->to_clip[3];
    const float times = depth[0] * along[0] + depth[1] * along[1] + depth[2] * along[2];
    rows->to_meters[0] = times; // `along` is a way: its length is 1
    rows->to_meters[1] = depth[3] - times * along[3];
    for (int i = 0; i < 3; i++) {
        rows->player[i] = view->player[i] - view->eye[i];
    }
    if (view->roofs) {
        rows->has_roofs = 1.0f;
        for (int i = 0; i < 3; i++) {
            rows->roof_middle[i] = view->roofs->middle[i] - view->eye[i];
        }
        memcpy(rows->roof_slant, view->roofs->slant, sizeof rows->roof_slant);
    }
    rows->turns = (float)g_turns;
    rows->splash_m = look->splash_m;
    rows->splash_opacity = look->splash_opacity;
    amount.drops = (uint32_t)(look->drops * rain) * 2;
    amount.splashes = (uint32_t)(look->splashes * rain);
    return amount;
}
