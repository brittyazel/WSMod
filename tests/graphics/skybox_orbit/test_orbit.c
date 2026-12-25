// test_orbit.c - the sun's and the moon's circles (src/graphics/skybox_orbit/orbit.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../support/check.h"

#include "../../../src/graphics/skybox_orbit/orbit.h"

#include <math.h>

/// Whether two directions are the same.
///
/// @param a  One.
/// @param b  The other.
/// @return True if so.
static bool same(const float a[3], const float b[3]) {
    return near(a[0], b[0], 2e-3f) && near(a[1], b[1], 2e-3f) && near(a[2], b[2], 2e-3f);
}

/// Where a disc on a model ends up, as the game turns it: tipped, then turned round.
///
/// @param own     The disc in the model's axes.
/// @param angles  The model's angles.
/// @param to      Receives the direction.
static void turn(const float own[3], const float angles[2], float to[3]) {
    const float p = angles[0] * 3.14159265f / 180.0f;
    const float r = angles[1] * 3.14159265f / 180.0f;
    // the model's axes in the world, as they are in the game at 20 and 53 degrees
    const float side[3] = {cosf(r), 0.0f, -sinf(r)};
    const float up[3] = {sinf(p) * sinf(r), cosf(p), sinf(p) * cosf(r)};
    const float back[3] = {cosf(p) * sinf(r), -sinf(p), cosf(p) * cosf(r)};
    for (int axis = 0; axis < 3; axis++) {
        to[axis] = own[0] * side[axis] + own[1] * up[axis] + own[2] * back[axis];
    }
}

/// Whether one stands in a direction at an hour.
///
/// @param orbit  Which.
/// @param hour   The hour.
/// @param x      The direction's.
/// @param y      The same.
/// @param z      The same.
/// @return True if so.
static bool stands(const WSModOrbit orbit, const float hour, const float x, const float y, const float z) {
    const float wanted[3] = {x, y, z};
    float to[3];
    wsmod_orbit_stand(orbit, hour, 0.0f, to);
    return same(to, wanted);
}

/// The sun from the west to the east by day, the moon from the south to the north by night; one up at a time.
static void test_circles() {
    CHECK(stands(WSMOD_ORBIT_SUN, 6.0f, -1.0f, 0.0f, 0.0f));
    CHECK(stands(WSMOD_ORBIT_SUN, 12.0f, 0.0f, 0.9063f, -0.4226f));
    CHECK(stands(WSMOD_ORBIT_SUN, 18.0f, 1.0f, 0.0f, 0.0f));
    CHECK(stands(WSMOD_ORBIT_MOON, 18.0f, 0.0f, 0.0f, 1.0f));
    CHECK(stands(WSMOD_ORBIT_MOON, 0.0f, -0.4226f, 0.9063f, 0.0f));
    CHECK(stands(WSMOD_ORBIT_MOON, 6.0f, 0.0f, 0.0f, -1.0f));
    CHECK(stands(WSMOD_ORBIT_INNER_RING, 18.0f, 0.8537f, 0.0f, 0.5208f));
    float last[2][3];
    wsmod_orbit_stand(WSMOD_ORBIT_SUN, 0.0f, 0.0f, last[0]);
    wsmod_orbit_stand(WSMOD_ORBIT_MOON, 0.0f, 0.0f, last[1]);
    for (int i = 1; i < 960; i++) {
        const float hour = 0.025f * (float)i;
        for (int k = 0; k < 2; k++) {
            float to[3];
            wsmod_orbit_stand(k == 0 ? WSMOD_ORBIT_SUN : WSMOD_ORBIT_MOON, hour, 0.0f, to);
            const float cosine = to[0] * last[k][0] + to[1] * last[k][1] + to[2] * last[k][2];
            CHECK(near(cosine, cosf(0.025f / 24.0f * 6.2831853f), 1e-5f)); // evenly round
            const bool up = wsmod_orbit_up(hour) == (k == 0 ? WSMOD_ORBIT_SUN : WSMOD_ORBIT_MOON);
            CHECK(up ? to[1] > -1e-3f : to[1] < 1e-3f);
            for (int axis = 0; axis < 3; axis++) {
                last[k][axis] = to[axis];
            }
        }
    }
}

/// A band goes along the moon's circle, its ahead always where the moon is, and only its width shrinks.
static void test_band() {
    static const float axis[3] = {-0.7984f, 0.6018f, 0.0209f};
    for (int i = 0; i < 48; i++) {
        float matrix[16];
        float moon[3];
        wsmod_orbit_stand(WSMOD_ORBIT_MOON, 0.5f * (float)i, 0.0f, moon);
        wsmod_orbit_band(WSMOD_ORBIT_MOON, 0.5f * (float)i, axis, 0.4f, matrix);
        // of the band: straight ahead but for the little of it along the axis; and the axis
        const float ahead[3] = {0.0209f * axis[0], 0.0209f * axis[1], 0.0209f * axis[2] - 1.0f};
        float to[3] = {};
        float across[3] = {};
        for (int row = 0; row < 3; row++) {
            for (int column = 0; column < 3; column++) {
                to[column] += ahead[row] * matrix[row * 4 + column];
                across[column] += axis[row] * matrix[row * 4 + column];
            }
        }
        CHECK(same(to, moon));
        CHECK(near(across[0], 0.4f * 0.9063f, 2e-3f) && near(across[1], 0.4f * 0.4226f, 2e-3f) &&
            near(across[2], 0.0f, 2e-3f));
        const float turned = matrix[0] * (matrix[5] * matrix[10] - matrix[6] * matrix[9]) -
            matrix[1] * (matrix[4] * matrix[10] - matrix[6] * matrix[8]) +
            matrix[2] * (matrix[4] * matrix[9] - matrix[5] * matrix[8]);
        CHECK(near(turned, 0.4f, 1e-3f)); // not a mirror image
        CHECK(matrix[15] == 1.0f && matrix[3] == 0.0f && matrix[12] == 0.0f);
    }
}

/// The inner ring stands as the game's own did: its model at a height of 75 and 153 round.
static void test_inner_ring() {
    static const float own[3] = {-0.0740f, 0.9973f, 0.0039f};
    static const float games[2] = {75.0f, 153.0f};
    float axis[3];
    turn(own, games, axis);
    for (int hour = 0; hour < 24; hour++) {
        float to[3];
        wsmod_orbit_stand(WSMOD_ORBIT_INNER_RING, (float)hour, 0.0f, to);
        CHECK(near(axis[0] * to[0] + axis[1] * to[1] + axis[2] * to[2], 0.0f, 2e-3f));
    }
}

/// A second sun comes up later.
static void test_behind() {
    float to[3];
    wsmod_orbit_stand(WSMOD_ORBIT_SUN, 6.5f, 1.0f, to);
    CHECK(to[1] < 0.0f);
    wsmod_orbit_stand(WSMOD_ORBIT_SUN, 7.5f, 1.0f, to);
    CHECK(to[1] > 0.0f);
}

/// The sky is light while the sun is up, and its hours never go back.
static void test_sky_hours() {
    CHECK(near(wsmod_orbit_sky_hour(6.0f), 2.0f, 1e-3f));
    CHECK(near(wsmod_orbit_sky_hour(12.0f), 12.0f, 1e-3f));
    CHECK(near(wsmod_orbit_sky_hour(18.0f), 22.0f, 1e-3f));
    CHECK(near(wsmod_orbit_sky_hour(0.0f), 0.0f, 1e-3f) || near(wsmod_orbit_sky_hour(0.0f), 24.0f, 1e-3f));
    CHECK(near(wsmod_orbit_sky_hour(5.99f), 2.0f, 0.01f));
    for (int i = 0; i < 240; i++) {
        const float now = wsmod_orbit_sky_hour(0.1f * (float)i);
        float step = wsmod_orbit_sky_hour(fmodf(0.1f * (float)(i + 1), 24.0f)) - now;
        step += step < -12.0f ? 24.0f : 0.0f;
        CHECK(now >= 0.0f && now < 24.0f && step > 0.0f && step < 0.2f);
    }
}

/// Angles there and back, and a disc that has moved on its model brought to where it is wanted.
static void test_angles() {
    static const float ahead[3] = {0.0f, 0.0f, -1.0f};
    static const float discs[3][3] = {{0.0f, 0.0f, -1.0f}, {0.0f, 0.6947f, -0.7193f}, {0.06f, -0.2583f, -0.9642f}};
    for (int i = 0; i < 48; i++) {
        float to[3];
        wsmod_orbit_stand(i % 2 == 0 ? WSMOD_ORBIT_SUN : WSMOD_ORBIT_MOON, 0.5f * (float)i, 0.0f, to);
        float angles[2];
        float again[3];
        wsmod_orbit_angles(to, angles);
        wsmod_orbit_direction(angles, again);
        CHECK(same(to, again));
        turn(ahead, angles, again);
        CHECK(same(to, again));
        for (int k = 0; k < 3; k++) {
            wsmod_orbit_model_angles(discs[k], to, angles);
            turn(discs[k], angles, again);
            CHECK(same(to, again));
        }
    }
}

/// The way to a place on a model.
///
/// @param matrix  The model's.
/// @param own     The place in its own axes.
/// @param to      Receives the way, a unit vector.
static void way_to(const float matrix[16], const float own[3], float to[3]) {
    float squared = 0.0f;
    for (int column = 0; column < 3; column++) {
        to[column] = own[0] * matrix[column] + own[1] * matrix[4 + column] + own[2] * matrix[8 + column];
        squared += to[column] * to[column];
    }
    for (int column = 0; column < 3; column++) {
        to[column] /= sqrtf(squared);
    }
}

/// What is far off goes round as the sun does; smaller, its edges are nearer its middle.
static void test_far() {
    static const float middle[3] = {0.0f, 1.0f, 0.0f};
    static const float edges[2][3] = {{0.5f, 0.8660f, 0.0f}, {0.0f, 0.8660f, 0.5f}};
    static const float pole[3] = {0.0f, 0.4226f, 0.9063f};
    float matrix[16];
    float to[3];
    for (int hour = 0; hour < 24; hour++) {
        float sun[3];
        wsmod_orbit_stand(WSMOD_ORBIT_SUN, (float)hour, 0.0f, sun);
        float on_circle[3];
        wsmod_orbit_on_suns_circle(((float)hour - 12.0f) * 15.0f, on_circle);
        wsmod_orbit_far(((float)hour - 12.0f) * 15.0f, 1.0f, matrix);
        way_to(matrix, middle, to);
        CHECK(same(to, sun) && same(on_circle, sun));
        for (int k = 0; k < 2; k++) {
            const float size = k == 0 ? 1.0f : 0.5f;
            wsmod_orbit_far(((float)hour - 12.0f) * 15.0f, size, matrix);
            way_to(matrix, middle, to);
            CHECK(near(to[0] * pole[0] + to[1] * pole[1] + to[2] * pole[2], 0.0f, 1e-3f));
            for (int i = 0; i < 2; i++) {
                float edge[3];
                way_to(matrix, edges[i], edge);
                const float off = acosf(edge[0] * to[0] + edge[1] * to[1] + edge[2] * to[2]) * 57.29578f;
                CHECK(near(off, k == 0 ? 30.0f : 16.1f, 0.1f));
            }
        }
    }
}

/// A dome that has not turned is as the game has it, and one that has goes with the rest.
static void test_dome() {
    static const float angles[2] = {30.0f, 67.0f};
    static const float star[3] = {0.4243f, 0.8f, -0.4243f};
    float matrix[16];
    float to[3];
    float game[3];
    turn(star, angles, game);
    wsmod_orbit_dome(angles, 0.0f, matrix);
    way_to(matrix, star, to);
    CHECK(same(to, game));
    float back[3];
    wsmod_orbit_dome(angles, 40.0f, matrix);
    way_to(matrix, star, back);
    static const float pole[3] = {0.0f, 0.4226f, 0.9063f};
    CHECK(near(back[0] * pole[0] + back[1] * pole[1] + back[2] * pole[2],
               game[0] * pole[0] + game[1] * pole[1] + game[2] * pole[2], 1e-3f) && !same(back, game));
    CHECK(wsmod_orbit_from_midnight(0.0f) == 0.0f && wsmod_orbit_from_midnight(18.0f) == -6.0f &&
        wsmod_orbit_from_midnight(6.0f) == 6.0f && wsmod_orbit_from_midnight(12.0f) == -12.0f);
}

/// A clock that runs, even a day in ten seconds at 30 frames, and one that is set.
static void test_leapt() {
    CHECK(!wsmod_orbit_leapt(5.0f, 5.0f) && !wsmod_orbit_leapt(5.0f, 5.08f) && !wsmod_orbit_leapt(23.95f, 0.03f));
    CHECK(wsmod_orbit_leapt(9.0f, 11.0f) && wsmod_orbit_leapt(16.0f, 11.0f) && wsmod_orbit_leapt(23.5f, 0.5f));
}

/// The sun's light where it stands higher than the game's.
static void test_strength() {
    CHECK(wsmod_orbit_sun_strength(0.5f, 0.5f) == 1.0f && wsmod_orbit_sun_strength(0.5f, 0.42f) == 1.0f);
    // a morning's: neither the ground as bright as from above nor what faces the sun as dim as the ground asks for
    const float morning = wsmod_orbit_sun_strength(0.174f, 0.64f);
    CHECK(near(morning, 0.521f, 1e-3f));
    CHECK(near(wsmod_orbit_sun_strength(0.64f, 0.906f), 0.84f, 1e-3f)); // noon
    CHECK(wsmod_orbit_sun_strength(-0.2f, 0.5f) == 0.0f && wsmod_orbit_sun_strength(0.0f, 0.0f) == 1.0f);
}

int main() {
    test_circles();
    test_leapt();
    test_strength();
    test_band();
    test_inner_ring();
    test_behind();
    test_sky_hours();
    test_angles();
    test_far();
    test_dome();
    // a light is the sun's or the moon's by where it stands, held 25 degrees up at least: at 6 and 18 the last one's
    // goes on for a while
    for (int i = 0; i < 240; i++) {
        const float hour = 0.1f * (float)i;
        for (int k = 0; k < 2; k++) {
            const WSModOrbit orbit = k == 0 ? WSMOD_ORBIT_SUN : WSMOD_ORBIT_MOON;
            float to[3];
            wsmod_orbit_stand(orbit, hour, 0.0f, to);
            if (to[1] < -0.02f) {
                continue;
            }
            const float level = hypotf(to[0], to[2]);
            if (to[1] < 0.4226f) {
                to[0] *= 0.9063f / level;
                to[1] = 0.4226f;
                to[2] *= 0.9063f / level;
            }
            CHECK(wsmod_orbit_of_light(to, hour) == orbit);
        }
    }
    return check_report();
}
