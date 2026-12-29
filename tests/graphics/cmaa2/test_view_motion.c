// test_view_motion.c - where on the screen a thing was in the last frame (src/graphics/cmaa2/view_motion.c)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"

#include "graphics/cmaa2/view_motion.h"
#include "platform/game/world.h"

#include <math.h>
#include <string.h>

static constexpr float NEAR = 0.1f;
static constexpr float FAR = 3072.0f;

/// A camera as the game has it, and its scene.
typedef struct {
    double eye[3];
    double axes[3][3]; ///< To the right, up, and back.
    alignas(8) uint8_t scene[0x800];
} Camera;

/// Puts a camera somewhere.
///
/// @param camera  Receives it.
/// @param x       Where it is.
/// @param y       The same.
/// @param z       The same.
/// @param turned  How far it is turned about the upright axis.
/// @param tipped  And up.
static void put(Camera* camera, const double x, const double y, const double z, const double turned,
                const double tipped) {
    const double eye[3] = {x, y, z};
    const double axes[3][3] = {
            {cos(turned), 0.0, -sin(turned)}, {sin(turned) * sin(tipped), cos(tipped), cos(turned) * sin(tipped)},
            {sin(turned) * cos(tipped), -sin(tipped), cos(turned) * cos(tipped)},
        };
    memcpy(camera->eye, eye, sizeof eye);
    memcpy(camera->axes, axes, sizeof axes);
    const double across = 0.9;
    const double up = 2.1445;
    const double stretch[4][4] = {
            {across}, {0.0, up}, {0.0, 0.0, -FAR / (FAR - NEAR), -1.0}, {0.0, 0.0, -NEAR * FAR / (FAR - NEAR), 0.0},
        };
    float view[4][4] = {};
    float projection[4][4];
    float to_clip[4][4] = {};
    for (size_t row = 0; row < 4; row++) {
        for (size_t column = 0; column < 4; column++) {
            projection[row][column] = (float)stretch[row][column];
            double sum = row == 3 ? stretch[3][column] : 0.0;
            for (size_t k = 0; k < 3; k++) {
                double seen = 0.0; // a place, or for the last row the middle of the world, along an axis
                for (size_t j = 0; j < 3; j++) {
                    if (row == 3) {
                        seen -= eye[j] * axes[k][j];
                    }
                    else if (j == row) {
                        seen += axes[k][j];
                    }
                }
                sum += seen * stretch[k][column];
            }
            to_clip[row][column] = (float)sum;
        }
    }
    for (size_t i = 0; i < 3; i++) {
        for (size_t j = 0; j < 3; j++) {
            view[i][j] = (float)axes[i][j];
        }
        view[3][i] = (float)eye[i];
    }
    memcpy(camera->scene + WSMOD_SCENE_VIEW_AXES, view, sizeof view);
    memcpy(camera->scene + WSMOD_SCENE_PROJECTION, projection, sizeof projection);
    memcpy(camera->scene + WSMOD_SCENE_TO_CLIP, to_clip, sizeof to_clip);
}

/// Where a camera sees a place.
///
/// @param camera  It.
/// @param at      The place.
/// @param seen    Receives where on the screen, how far along the view, and its depth.
static void look(const Camera* camera, const double at[3], double seen[4]) {
    double way[3] = {};
    for (size_t k = 0; k < 3; k++) {
        for (size_t j = 0; j < 3; j++) {
            way[k] += (at[j] - camera->eye[j]) * camera->axes[k][j];
        }
    }
    seen[2] = -way[2];
    seen[0] = way[0] * 0.9 / seen[2];
    seen[1] = way[1] * 2.1445 / seen[2];
    seen[3] = (double)FAR / (FAR - NEAR) - (double)NEAR * FAR / (FAR - NEAR) / seen[2];
}

/// Places all over the picture, near and far, are where the last frame saw them: to a tenth of a pixel. In a corner of
/// the map the game's own numbers for the camera's place are half a millimeter apart, which shows on what is right
/// before it.
static void test_moved() {
    static Camera now;
    static Camera before;
    put(&now, 6129.3, -886.2, -3711.4, 0.8, -0.2);
    put(&before, 6128.9, -886.3, -3711.6, 0.79, -0.195);
    const WSModSeen seen_now = wsmod_seen_from(now.scene);
    const WSModSeen seen_before = wsmod_seen_from(before.scene);
    float rows[3][4];
    CHECK(wsmod_view_motion(&seen_now, &seen_before, rows));
    for (int i = 0; i < 500; i++) {
        const double along = 1.5 * pow(1.013, i);
        const double x = 0.9 * sin(i * 1.7) / 0.9 * along;
        const double y = 0.9 * cos(i * 2.3) / 2.1445 * along;
        double at[3];
        for (size_t j = 0; j < 3; j++) {
            at[j] = now.eye[j] + x * now.axes[0][j] + y * now.axes[1][j] - along * now.axes[2][j];
        }
        double here[4];
        double there[4];
        look(&now, at, here);
        look(&before, at, there);
        const float nearness = ((float)here[3] - seen_now.depth[0]) / seen_now.depth[1];
        CHECK(fabs(nearness * along - 1.0) < 0.02 || along > 300.0);
        const float place[4] = {(float)here[0], (float)here[1], 1.0f, (float)(1.0 / along)};
        float was[3] = {};
        for (size_t row = 0; row < 3; row++) {
            for (size_t column = 0; column < 4; column++) {
                was[row] += rows[row][column] * place[column];
            }
        }
        const double most = 0.1 + 0.0005 / along * 2.1445 * 720.0;
        CHECK(fabs(was[0] / was[2] - there[0]) * 1720.0 < most && fabs(was[1] / was[2] - there[1]) * 720.0 < most);
    }
}

/// Standing still nothing moves; after a leap, or without a view, the last frame is of no use.
static void test_useless() {
    static Camera here;
    static Camera elsewhere;
    put(&here, 100.0, 10.0, 50.0, 0.3, 0.1);
    put(&elsewhere, 130.0, 10.0, 50.0, 0.3, 0.1);
    const WSModSeen seen = wsmod_seen_from(here.scene);
    const WSModSeen far = wsmod_seen_from(elsewhere.scene);
    const WSModSeen none = {};
    float rows[3][4];
    CHECK(wsmod_view_motion(&seen, &seen, rows));
    for (size_t row = 0; row < 3; row++) {
        for (size_t column = 0; column < 4; column++) {
            CHECK(near(rows[row][column], row == column ? 1.0f : 0.0f, 1e-5f));
        }
    }
    CHECK(!wsmod_view_motion(&seen, &far, rows) && !wsmod_view_motion(&none, &seen, rows));
}

/// Runs both.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_moved();
    test_useless();
    return check_report();
}
