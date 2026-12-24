// orbit.c - see orbit.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "orbit.h"

#include <math.h>
#include <string.h>

static constexpr float RADIANS = 3.14159265f / 180.0f;
/// How high they get, in degrees: straight overhead things would have no shadow beside them.
static constexpr float TOP = 65.0f;
/// The same for the moon and the rings, until wsmod_orbit_lean_rings.
static constexpr float RINGS_TOP = 53.0f;
/// How much lower the circle is for each hour that one is behind.
static constexpr float LOWER_AN_HOUR = 6.0f;
/// When the sun comes up and goes down, and the hours the game's skies have their dawn and dusk.
static constexpr float RISES = 6.0f;
static constexpr float SETS = 18.0f;
static constexpr float SKY_DAWN = 2.5f;
static constexpr float SKY_DUSK = 21.5f;

/// A circle: when it rises, the way to where it does and to where it leans, level, and how high it gets in degrees.
typedef struct {
    float rises;
    float from[3];
    float leans[3];
    float top;
} Circle;
static Circle g_circles[] = {
        [WSMOD_ORBIT_SUN] = {.rises = RISES, .from = {-1.0f, 0.0f, 0.0f}, .leans = {0.0f, 0.0f, -1.0f}, .top = TOP},
        [WSMOD_ORBIT_MOON] = {
            .rises = SETS, .from = {0.0f, 0.0f, 1.0f}, .leans = {-1.0f, 0.0f, 0.0f}, .top = RINGS_TOP,
        },
        [WSMOD_ORBIT_PLANET] = {.rises = 20.0f, .from = {-1.0f, 0.0f, 0.0f}, .leans = {0.0f, 0.0f, 1.0f}, .top = 45.0f},
        [WSMOD_ORBIT_OUTER_RING] = {
            .rises = SETS, .from = {0.0f, 0.0f, 1.0f}, .leans = {1.0f, 0.0f, 0.0f}, .top = RINGS_TOP,
        },
    };

/// Both by as much, to one side and to the other.
void wsmod_orbit_lean_rings(const float degrees) {
    g_circles[WSMOD_ORBIT_MOON].top = 90.0f - degrees;
    g_circles[WSMOD_ORBIT_OUTER_RING].top = 90.0f - degrees;
}

/// By the hour alone.
WSModOrbit wsmod_orbit_up(const float hour) {
    return hour >= RISES && hour < SETS ? WSMOD_ORBIT_SUN : WSMOD_ORBIT_MOON;
}

/// Through where it rises, its top, which leans to one side of overhead, and where it sets.
void wsmod_orbit_stand(const WSModOrbit orbit, const float hour, const float behind, float to[3]) {
    const Circle* circle = &g_circles[orbit];
    const float way = (hour - behind - circle->rises) / 24.0f * 360.0f * RADIANS;
    const float top = (circle->top - LOWER_AN_HOUR * behind) * RADIANS;
    const float along = cosf(way);
    const float lean = sinf(way) * cosf(top);
    to[0] = along * circle->from[0] + lean * circle->leans[0];
    to[1] = sinf(way) * sinf(top);
    to[2] = along * circle->from[2] + lean * circle->leans[2];
}

/// The cross product.
///
/// @param a    One vector.
/// @param b    The other.
/// @param out  Receives a x b.
static void cross(const float a[3], const float b[3], float out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

/// Its straight ahead goes where the moon is, and its axis where the circle's is: across what is on it and what will be
/// a quarter round.
void wsmod_orbit_band(const WSModOrbit orbit, const float hour, const float own[3], const float width,
                      float matrix[16]) {
    float world[3][3]; // the axis, the way to what is on the circle, and across both
    float quarter_on[3];
    wsmod_orbit_stand(orbit, hour, 0.0f, world[1]);
    wsmod_orbit_stand(orbit, hour + 6.0f, 0.0f, quarter_on);
    cross(world[1], quarter_on, world[0]);
    if (world[0][1] < 0.0f) {
        for (int axis = 0; axis < 3; axis++) {
            world[0][axis] = -world[0][axis];
        }
    }
    cross(world[0], world[1], world[2]);
    // the same three in the model: ahead is { 0, 0, -1 }, less what of it is along the axis
    float mine[3][3];
    memcpy(mine[0], own, sizeof mine[0]);
    const float level = sqrtf(1.0f - own[2] * own[2]);
    mine[1][0] = own[2] * own[0] / level;
    mine[1][1] = own[2] * own[1] / level;
    mine[1][2] = (own[2] * own[2] - 1.0f) / level;
    cross(mine[0], mine[1], mine[2]);
    const float sizes[3] = {width, 1.0f, 1.0f};
    memset(matrix, 0, 16 * sizeof matrix[0]);
    for (int row = 0; row < 3; row++) {
        for (int column = 0; column < 3; column++) {
            for (int k = 0; k < 3; k++) {
                matrix[row * 4 + column] += mine[k][row] * sizes[k] * world[k][column];
            }
        }
    }
    matrix[15] = 1.0f;
}

/// The day's hours stretched over the light ones, the night's over the dark.
float wsmod_orbit_sky_hour(const float hour) {
    if (hour >= RISES && hour < SETS) {
        return SKY_DAWN + (hour - RISES) / (SETS - RISES) * (SKY_DUSK - SKY_DAWN);
    }
    const float since = hour >= SETS ? hour - SETS : hour + 24.0f - SETS;
    const float dark = 24.0f - SKY_DUSK + SKY_DAWN;
    return fmodf(SKY_DUSK + since / (24.0f - SETS + RISES) * dark, 24.0f);
}

/// The height by its sine.
void wsmod_orbit_angles(const float to[3], float angles[2]) {
    angles[0] = asinf(fmaxf(fminf(to[1], 1.0f), -1.0f)) / RADIANS;
    angles[1] = atan2f(-to[0], -to[2]) / RADIANS;
}

/// As the game does.
void wsmod_orbit_direction(const float angles[2], float to[3]) {
    const float level = cosf(angles[0] * RADIANS);
    to[0] = -sinf(angles[1] * RADIANS) * level;
    to[1] = sinf(angles[0] * RADIANS);
    to[2] = -cosf(angles[1] * RADIANS) * level;
}

/// First tipped so that the disc is as high as wanted, then turned round to where it is wanted.
void wsmod_orbit_model_angles(const float own[3], const float to[3], float angles[2]) {
    // tipped by an angle p, the disc is at { x, y cos p - z sin p, y sin p + z cos p }
    const float reach = hypotf(own[1], own[2]);
    const float up = reach > 0.0f ? fmaxf(fminf(to[1] / reach, 1.0f), -1.0f) : 0.0f;
    const float tipped = asinf(up) - atan2f(own[1], -own[2]);
    const float back = own[1] * sinf(tipped) + own[2] * cosf(tipped);
    float round_way = (atan2f(-to[0], -to[2]) - atan2f(-own[0], -back)) / RADIANS;
    if (round_way > 180.0f) {
        round_way -= 360.0f;
    }
    if (round_way <= -180.0f) {
        round_way += 360.0f;
    }
    angles[0] = tipped / RADIANS;
    angles[1] = round_way;
}
