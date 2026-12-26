// test_simple_shape.c - host unit tests of `lod`'s `simple_shape`, on a ball and a board made up here
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lod/simple_shape.h"

#include <math.h>
#include <string.h>

#define ROWS 24
#define COLUMNS 32
static constexpr uint32_t SIDE = 4;

static WSModModelPoint g_points[(ROWS + 1) * (COLUMNS + 1)];
static uint16_t g_indices[ROWS * COLUMNS * 6];
static uint8_t g_red[SIDE * SIDE * 4];
static uint8_t g_blue[SIDE * SIDE * 4];
static uint8_t* g_textures[1][WSMOD_MODEL_LAYERS] = {{g_red, g_blue}};
static WSModSimpleShape g_simple;

/// Makes a shape of a grid of points, each two of them a triangle.
///
/// @param rows     How many rows of squares it has.
/// @param columns  And how many columns.
/// @return The shape; its size is still to be filled in.
static WSModModelShape make_grid(const uint32_t rows, const uint32_t columns) {
    uint32_t count = 0;
    for (uint32_t row = 0; row < rows; row++) {
        for (uint32_t column = 0; column < columns; column++) {
            const uint16_t corner = (uint16_t)(row * (columns + 1) + column);
            const uint16_t below = (uint16_t)(corner + columns + 1);
            const uint16_t two[6] = {
                    corner, (uint16_t)(corner + 1), below, (uint16_t)(corner + 1), (uint16_t)(below + 1), below,
                };
            memcpy(&g_indices[count], two, sizeof two);
            count += 6;
        }
    }
    const WSModModelShape shape = {
            .points = g_points, .indices = g_indices, .point_count = (rows + 1) * (columns + 1), .index_count = count,
            .part_count = 1, .parts = {{.count = count}},
        };
    return shape;
}

/// Makes a ball of 10 m, red above and blue below. Its seam has two points in each place.
///
/// @return It.
static WSModModelShape make_ball() {
    for (uint32_t row = 0; row <= ROWS; row++) {
        for (uint32_t column = 0; column <= COLUMNS; column++) {
            const float down = 3.14159265f * (float)row / ROWS;
            const float round = 6.2831853f * (float)(column % COLUMNS) / COLUMNS;
            const float wide = row % ROWS == 0 ? 0.0f : 10.0f * sinf(down);
            const float red = down < 1.5f ? 1.0f : 0.0f;
            const WSModModelPoint point = {
                    .place = {wide * cosf(round), 10.0f * cosf(down), wide * sinf(round)},
                    .picture = {(float)column / COLUMNS, (float)row / ROWS}, .color = {0.5f, 0.5f, 0.5f},
                    .shares = {red, 1.0f - red},
                };
            g_points[row * (COLUMNS + 1) + column] = point;
        }
    }
    WSModModelShape shape = make_grid(ROWS, COLUMNS);
    shape.low = -10.0f;
    shape.high = 10.0f;
    shape.wide = 10.0f;
    return shape;
}

/// How many triangles the simple shape has, as those left over have no surface.
///
/// @return So many.
static uint32_t triangles_left() {
    uint32_t count = 0;
    for (size_t i = 0; i < WSMOD_SIMPLE_TRIANGLES; i++) {
        const float* a = g_simple.corners[i * 3].place;
        const float* b = g_simple.corners[i * 3 + 1].place;
        count += memcmp(a, b, 3 * sizeof *a) != 0;
    }
    return count;
}

/// Turns every triangle of the ball over.
///
/// @param ball  It.
static void turn_over(const WSModModelShape* ball) {
    for (uint32_t i = 0; i < ball->index_count; i += 3) {
        const uint16_t first = g_indices[i];
        g_indices[i] = g_indices[i + 2];
        g_indices[i + 2] = first;
    }
}

/// The ball stays one: about as large, closed, facing out, and with its colours where they were.
///
/// @param inside_out  The model's surfaces face in.
static void test_ball(const bool inside_out) {
    const WSModModelShape ball = make_ball();
    if (inside_out) {
        turn_over(&ball);
    }
    CHECK(wsmod_simple_shape_make(&ball, g_textures, SIDE, 1, &g_simple));
    const uint32_t left = triangles_left();
    CHECK(left > 80 && left <= WSMOD_SIMPLE_TRIANGLES);
    double inside = 0.0;
    for (size_t i = 0; i < left * 3; i++) {
        const WSModSimpleCorner* corner = &g_simple.corners[i];
        const float* p = corner->place;
        const float* n = corner->normal;
        const float away = sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
        CHECK(away > 9.0f && away < 11.5f);
        CHECK(near(n[0] * n[0] + n[1] * n[1] + n[2] * n[2], 1.0f, 0.001f));
        CHECK((p[0] * n[0] + p[1] * n[1] + p[2] * n[2]) / away > 0.9f && corner->two_sided == 0.0f);
        CHECK(p[1] < 5.0f || (corner->color[0] > 0.9f && corner->color[2] < 0.1f));
        CHECK(p[1] > -5.0f || (corner->color[2] > 0.9f && corner->color[0] < 0.1f));
        if (i % 3 == 2) {
            const float* a = g_simple.corners[i - 2].place;
            const float* b = g_simple.corners[i - 1].place;
            inside += (double)(a[0] * (b[1] * p[2] - b[2] * p[1]) + a[1] * (b[2] * p[0] - b[0] * p[2]) +
                a[2] * (b[0] * p[1] - b[1] * p[0])) / 6.0;
        }
    }
    CHECK(inside > 3600.0 && inside < 4300.0); // the ball has 4,189; below 0 it would go round the wrong way
}

/// A fine shape goes over all its parts, has as many triangles as they can, and is nearer to the ball.
static void test_fine() {
    const WSModModelShape ball = make_ball();
    static WSModSimpleShape fine[4];
    CHECK(wsmod_simple_shape_make(&ball, g_textures, SIDE, 4, fine));
    size_t left = 0;
    for (size_t i = 0; i < 4 * WSMOD_SIMPLE_TRIANGLES * 3; i++) {
        const float* p = fine[i / (WSMOD_SIMPLE_TRIANGLES * 3)].corners[i % (WSMOD_SIMPLE_TRIANGLES * 3)].place;
        const float away = sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
        left += away > 0.0f;
        CHECK(away == 0.0f || (away > 9.7f && away < 10.4f));
    }
    CHECK(left > 370 * 3 && left <= 384 * 3);
}

/// Surfaces that are there twice, once for each side, count once: the ball is the same as with one.
static void test_two_sides() {
    static uint16_t both[2 * ROWS * COLUMNS * 6];
    WSModModelShape ball = make_ball();
    for (uint32_t i = 0; i < ball.index_count; i += 3) {
        const uint16_t* one = &g_indices[i];
        const uint16_t two[6] = {one[0], one[1], one[2], one[2], one[1], one[0]};
        memcpy(&both[2 * i], two, sizeof two);
    }
    static WSModSimpleShape one_sided;
    CHECK(wsmod_simple_shape_make(&ball, g_textures, SIDE, 1, &one_sided));
    ball.indices = both;
    ball.index_count *= 2;
    ball.parts[0].count = ball.index_count;
    CHECK(wsmod_simple_shape_make(&ball, g_textures, SIDE, 1, &g_simple));
    for (size_t i = 0; i < WSMOD_SIMPLE_TRIANGLES * 3; i++) {
        CHECK(g_simple.corners[i].two_sided == 1.0f || i >= triangles_left() * 3);
        g_simple.corners[i].two_sided = 0.0f;
    }
    CHECK(memcmp(&g_simple, &one_sided, sizeof g_simple) == 0);
}

/// A shape that is simple already stays as it is; without a texture it is grey.
static void test_simple_already() {
    static const float corners[4][3] = {{0.0f, 0.0f, 0.0f}, {8.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 4.0f}, {8.0f, 3.0f, 4.0f}};
    for (size_t i = 0; i < 4; i++) {
        const WSModModelPoint point = {
                .place = {corners[i][0], corners[i][1], corners[i][2]}, .color = {0.5f, 0.5f, 0.5f},
                .shares = {[2] = 1.0f},
            };
        g_points[i] = point;
    }
    WSModModelShape shape = make_grid(1, 1);
    shape.high = 3.0f;
    shape.wide = sqrtf(80.0f);
    CHECK(wsmod_simple_shape_make(&shape, g_textures, SIDE, 1, &g_simple));
    CHECK(triangles_left() == 2 && g_simple.corners[1].place[0] == 8.0f);
    CHECK(near(g_simple.corners[0].color[1], 0.5f, 0.01f));
}

/// The outline of an open surface stays, and nothing of it is folded.
static void test_outline() {
    for (uint32_t row = 0; row <= ROWS; row++) {
        for (uint32_t column = 0; column <= COLUMNS; column++) {
            const float x = (float)column - COLUMNS / 2.0f;
            const float z = (float)row - ROWS / 2.0f;
            const WSModModelPoint point = {
                    .place = {x, 1.5f * sinf(x) * cosf(z) + x * 0.2f, z}, .color = {0.5f, 0.5f, 0.5f}, .shares = {1.0f},
                };
            g_points[row * (COLUMNS + 1) + column] = point;
        }
    }
    WSModModelShape shape = make_grid(ROWS, COLUMNS);
    shape.low = -3.0f;
    shape.high = 3.0f;
    shape.wide = 20.0f;
    CHECK(wsmod_simple_shape_make(&shape, g_textures, SIDE, 1, &g_simple));
    float most[2] = {};
    for (size_t i = 0; i < WSMOD_SIMPLE_TRIANGLES * 3; i++) {
        most[0] = fmaxf(most[0], fabsf(g_simple.corners[i].place[0]));
        most[1] = fmaxf(most[1], fabsf(g_simple.corners[i].place[2]));
    }
    CHECK(near(most[0], 16.0f, 0.3f) && near(most[1], 12.0f, 0.3f));
    // seen from above no triangle has turned over
    uint32_t over = 0;
    float covered = 0.0f;
    for (size_t i = 0; i < WSMOD_SIMPLE_TRIANGLES; i++) {
        const float* p = g_simple.corners[i * 3].place;
        const float* q = g_simple.corners[i * 3 + 1].place;
        const float* r = g_simple.corners[i * 3 + 2].place;
        const float surface = ((q[0] - p[0]) * (r[2] - p[2]) - (q[2] - p[2]) * (r[0] - p[0])) / 2.0f;
        over += surface < 0.0f;
        covered += surface;
    }
    CHECK(over == 0 && covered > 0.9f * 32.0f * 24.0f);
}

/// What cannot be made simple without losing its size is refused: many thin pieces. So is what is all holes.
static void test_refused() {
    for (uint32_t i = 0; i < 250; i++) {
        for (uint32_t c = 0; c < 3; c++) {
            const float round = (float)i * 2.4f;
            const float out = 1.0f + (float)i * 0.1f;
            const float size = 0.1f - (float)i * 0.0003f; // the outer ones are smaller, and go first
            const WSModModelPoint point = {
                    .place = {out * cosf(round) + (c == 1 ? size : 0.0f), c == 2 ? size : 0.0f, out * sinf(round)},
                    .color = {0.5f, 0.5f, 0.5f}, .shares = {1.0f},
                };
            g_points[i * 3 + c] = point;
            g_indices[i * 3 + c] = (uint16_t)(i * 3 + c);
        }
    }
    const WSModModelShape thin = {
            .points = g_points, .indices = g_indices, .point_count = 750, .index_count = 750, .part_count = 1,
            .parts = {{.count = 750}}, .high = 0.1f, .wide = 26.0f,
        };
    CHECK(!wsmod_simple_shape_make(&thin, g_textures, SIDE, 1, &g_simple));
    CHECK(!wsmod_simple_shape_can(&thin, 1));
    CHECK(wsmod_simple_shape_can(&thin, WSMOD_FINE_PARTS)); // there is room for all pieces
    WSModModelShape ball = make_ball();
    CHECK(wsmod_simple_shape_can(&ball, 1));
    ball.parts[0].layers[0].holes = true;
    CHECK(!wsmod_simple_shape_make(&ball, g_textures, SIDE, 1, &g_simple));
    CHECK(!wsmod_simple_shape_can(&ball, 1));
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    for (size_t i = 0; i < SIDE * SIDE; i++) {
        g_red[i * 4] = 255;
        g_blue[i * 4 + 2] = 255;
    }
    test_ball(false);
    test_ball(true);
    test_fine();
    test_two_sides();
    test_simple_already();
    test_outline();
    test_refused();
    return check_report();
}
