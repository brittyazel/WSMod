// test_walls.c - host unit tests of `foliage`'s `wall_sweep` and `solid_shape`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/foliage/wall_sweep.h"
#include "platform/game/solid_shape.h"

#include <math.h>

/// A number from 0 to 1, the same in each run.
///
/// @return The next one.
static float next_number() {
    static uint32_t state = 12345;
    state = state * 1664525u + 1013904223u;
    return (float)(state >> 8) / 16777216.0f;
}

/// Marks the plants that come out of a triangle of a shape.
///
/// @param context  The plants (a WSModWallSweep).
/// @param points   The triangle's corners.
/// @return True: all are wanted.
static bool sweep_triangle(void* context, const float points[3][3]) {
    wsmod_wall_sweep_triangle(context, points);
    return true;
}

/// Marks the plants that come out of some triangles.
///
/// @param lines      The plants; their marks are cleared first.
/// @param count      How many.
/// @param triangles  The triangles.
/// @param number     How many.
static void sweep_all(WSModPlantLine* lines, const size_t count, const float (*triangles)[3][3], const size_t number) {
    for (size_t i = 0; i < count; i++) {
        lines[i].comes_out = false;
    }
    WSModWallSweep sweep;
    CHECK(wsmod_wall_sweep_init(&sweep, lines, count));
    for (size_t i = 0; i < number; i++) {
        wsmod_wall_sweep_triangle(&sweep, triangles[i]);
    }
    wsmod_wall_sweep_free(&sweep);
}

/// A wall at x = 10, 20 m wide and 5 m high, whose front looks to lower x: plants behind it that lean out are marked;
/// not one in front that leans in, one that stays behind, one beside the wall, or one over it.
static void test_wall() {
    static const float WALL[2][3][3] = {
            {{10, 0, 0}, {10, 0, 20}, {10, 5, 0}},
            {{10, 5, 20}, {10, 5, 0}, {10, 0, 20}},
        };
    WSModPlantLine lines[] = {
            {.root = {10.5f, 0, 5}, .tip = {9.5f, 1, 5}},
            {.root = {9.5f, 0, 5}, .tip = {10.5f, 1, 5}},
            {.root = {10.5f, 0, 5}, .tip = {10.2f, 1, 5}},
            {.root = {10.5f, 0, 21}, .tip = {9.5f, 1, 21}},
            {.root = {10.5f, 6, 5}, .tip = {9.5f, 7, 5}},
            {.root = {10.5f, 3, 15}, .tip = {9.5f, 4, 15}},
        };
    sweep_all(lines, 6, WALL, 2);
    CHECK(lines[0].comes_out && !lines[1].comes_out && !lines[2].comes_out && !lines[3].comes_out);
    CHECK(!lines[4].comes_out && lines[5].comes_out);
    sweep_all(lines, 1, WALL, 2); // alone in the grid
    CHECK(lines[0].comes_out);
    sweep_all(lines, 6, WALL, 0);
    CHECK(!lines[0].comes_out && !lines[5].comes_out);
}

/// Tells, by where a line meets a triangle's plane, whether it leaves through its front: worked out in another way
/// than wall_sweep does.
///
/// @param line      The line.
/// @param triangle  The triangle.
/// @param edge      Set if it is so near an edge or its end that rounding decides.
/// @return True if so.
static bool leaves_front(const WSModPlantLine* line, const float triangle[3][3], bool* edge) {
    double sides[3][3];
    double from[3][3];
    double along[3];
    for (size_t axis = 0; axis < 3; axis++) {
        along[axis] = (double)line->tip[axis] - line->root[axis];
        for (size_t i = 0; i < 3; i++) {
            sides[i][axis] = (double)triangle[(i + 1) % 3][axis] - triangle[i][axis];
            from[i][axis] = (double)triangle[i][axis] - line->root[axis];
        }
    }
    // the six-fold volumes the line spans with each side: all of one sign if it passes inside
    bool inside = true;
    for (size_t i = 0; i < 3; i++) {
        const double* side = sides[i];
        const double* start = from[i];
        const double volume = along[0] * (side[1] * start[2] - side[2] * start[1]) +
            along[1] * (side[2] * start[0] - side[0] * start[2]) + along[2] * (side[0] * start[1] - side[1] * start[0]);
        *edge = *edge || fabs(volume) < 1e-3;
        inside = inside && volume < 0;
    }
    const double* first_side = sides[0];
    const double* second_side = sides[1];
    const double front[3] = {
            first_side[1] * second_side[2] - first_side[2] * second_side[1],
            first_side[2] * second_side[0] - first_side[0] * second_side[2],
            first_side[0] * second_side[1] - first_side[1] * second_side[0],
        };
    double out = 0;
    double where = 0;
    for (size_t axis = 0; axis < 3; axis++) {
        out += along[axis] * front[axis];
        where += from[0][axis] * front[axis];
    }
    *edge = *edge || fabs(where) < 1e-3 || fabs(where - out) < 1e-3;
    return inside && out > 0 && where >= 0 && where <= out;
}

/// Many plants and triangles of all sizes at random: the grid must find what testing each against each finds.
///
/// @param width  How wide the ground is that they stand on.
static void test_random(const float width) {
    enum { PLANTS = 600, TRIANGLES = 300 };
    static WSModPlantLine lines[PLANTS];
    static float triangles[TRIANGLES][3][3];
    for (size_t i = 0; i < PLANTS; i++) {
        const float root[3] = {-80 + width * next_number(), 3 * next_number(), 50 + width * next_number()};
        for (size_t axis = 0; axis < 3; axis++) {
            lines[i].root[axis] = root[axis];
            lines[i].tip[axis] = root[axis] + (axis == 1 ? 1.5f * next_number() : 3 * next_number() - 1.5f);
        }
    }
    for (size_t i = 0; i < TRIANGLES; i++) {
        const float size = i % 3 == 0 ? 2.0f : 30.0f;
        const float corner[3] = {
                -85 + (width + 10) * next_number(), 4 * next_number() - 1, 45 + (width + 10) * next_number(),
            };
        for (size_t k = 0; k < 3; k++) {
            for (size_t axis = 0; axis < 3; axis++) {
                triangles[i][k][axis] = corner[axis] + size * (next_number() - 0.5f);
            }
        }
    }
    sweep_all(lines, PLANTS, triangles, TRIANGLES);
    unsigned found = 0;
    for (size_t i = 0; i < PLANTS; i++) {
        bool wanted = false;
        bool edge = false;
        for (size_t k = 0; k < TRIANGLES; k++) {
            wanted = leaves_front(&lines[i], triangles[k], &edge) || wanted;
        }
        CHECK(edge || lines[i].comes_out == wanted);
        found += wanted;
    }
    CHECK(found > PLANTS / 50 && found < PLANTS * 7 / 8);
}

/// A model's tree and a building's list with the same wall, placed and turned: the same plants, and only by solid
/// triangles of a list.
static void test_shapes() {
    // the wall in its own coordinates: at z = 0, front to lower z
    static const float CORNERS[4][3] = {{0, 0, 0}, {20, 0, 0}, {20, 5, 0}, {0, 5, 0}};
    static const uint32_t INDICES[6] = {0, 2, 1, 0, 3, 2};
    static const WSModSolidNode NODES[4] = {
            {.children = {9, 9}}, {.children = {2, 3}}, {.first_index = 0, .index_count = 3},
            {.first_index = 3, .index_count = 3},
        };
    // turned so that its x is the world's z and its z the world's x, twice as big, and moved to x = 10
    WSModSolidShape tree = {
            .corners = CORNERS[0],
            .indices = INDICES,
            .axes = {{0, 0, 2}, {0, 2, 0}, {2, 0, 0}},
            .position = {10, 0, 100},
            .nodes = NODES,
            .root = 1,
        };
    // that mirrors it, so its front is the other side: plants at lower x come out
    WSModPlantLine lines[] = {
            {.root = {9.5f, 0, 105}, .tip = {10.5f, 1, 105}},
            {.root = {9.5f, 8, 105}, .tip = {10.5f, 9, 105}},
            {.root = {10.5f, 0, 105}, .tip = {9.5f, 1, 105}},
            {.root = {9.5f, 0, 142}, .tip = {10.5f, 1, 142}},
        };
    WSModWallSweep sweep;
    CHECK(wsmod_wall_sweep_init(&sweep, lines, 4));
    wsmod_solid_shape_triangles(&tree, sweep.least, sweep.most, sweep_triangle, &sweep);
    CHECK(lines[0].comes_out && lines[1].comes_out && !lines[2].comes_out && !lines[3].comes_out);

    static const uint8_t FLAGS[4] = {2 | 1, 0, 1, 0}; // only the first is solid
    WSModSolidShape list = {.corners = CORNERS[0], .indices = INDICES, .flags = FLAGS, .triangle_count = 2};
    // the matrix from the world into it: the other way around
    static const float INTO[16] = {0, 0, 0.5f, 0, 0, 0.5f, 0, 0, 0.5f, 0, 0, 0, -50, 0, -5, 1};
    CHECK(wsmod_solid_shape_place(&list, INTO));
    for (size_t row = 0; row < 3; row++) {
        CHECK(list.position[row] == tree.position[row]);
        for (size_t axis = 0; axis < 3; axis++) {
            CHECK(list.axes[row][axis] == tree.axes[row][axis]);
        }
    }
    lines[0].comes_out = false;
    lines[1].comes_out = false;
    wsmod_solid_shape_triangles(&list, sweep.least, sweep.most, sweep_triangle, &sweep);
    CHECK(lines[0].comes_out && !lines[1].comes_out); // the wall's lower half is solid
    static const float FLAT[16] = {};
    CHECK(!wsmod_solid_shape_place(&list, FLAT));
    wsmod_wall_sweep_free(&sweep);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_wall();
    test_random(32);
    test_random(90); // wider than the grid
    test_shapes();
    return check_report();
}
