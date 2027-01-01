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
static uint8_t* g_no_glows[1][WSMOD_MODEL_LAYERS];
static WSModSimpleShape g_simple;
static WSModSimpleShape g_fine[WSMOD_FINE_PARTS];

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
        const float* first = g_simple.corners[i * 3].place;
        const float* second = g_simple.corners[i * 3 + 1].place;
        if (memcmp(first, second, 3 * sizeof *first) != 0) {
            count++;
        }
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

/// The ball stays one: about as large, closed, facing out, and with its colors where they were. One whose surfaces
/// face in, as a cave's do, stays like that too: the game does not show it from outside.
///
/// @param facing_in  The model's surfaces do.
static void test_ball(const bool facing_in) {
    const WSModModelShape ball = make_ball();
    const float out = facing_in ? -1.0f : 1.0f;
    if (facing_in) {
        turn_over(&ball);
    }
    CHECK(wsmod_simple_shape_make(&ball, g_textures, g_no_glows, SIDE, 1, &g_simple));
    const uint32_t left = triangles_left();
    CHECK(left > 80 && left <= WSMOD_SIMPLE_TRIANGLES);
    double inside = 0.0;
    for (size_t i = 0; i < left * 3; i++) {
        const WSModSimpleCorner* corner = &g_simple.corners[i];
        const float* place = corner->place;
        const float* normal = corner->normal;
        const float away = sqrtf(place[0] * place[0] + place[1] * place[1] + place[2] * place[2]);
        CHECK(away > 9.0f && away < 11.5f);
        CHECK(near(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2], 1.0f, 0.001f));
        CHECK(out * (place[0] * normal[0] + place[1] * normal[1] + place[2] * normal[2]) / away > 0.9f &&
            corner->two_sided == 0.0f);
        CHECK(place[1] < 5.0f || (corner->color[0] > 0.9f && corner->color[2] < 0.1f));
        CHECK(place[1] > -5.0f || (corner->color[2] > 0.9f && corner->color[0] < 0.1f));
        if (i % 3 == 2) {
            const float* first = g_simple.corners[i - 2].place;
            const float* second = g_simple.corners[i - 1].place;
            inside += (double)(first[0] * (second[1] * place[2] - second[2] * place[1]) +
                first[1] * (second[2] * place[0] - second[0] * place[2]) +
                first[2] * (second[0] * place[1] - second[1] * place[0])) / 6.0;
        }
    }
    inside *= (double)out;
    CHECK(inside > 3600.0 && inside < 4300.0); // the ball has 4,189; below 0 it would go around the wrong way
}

/// A fine shape goes over all its parts, has as many triangles as they can, and is nearer to the ball.
static void test_fine() {
    const WSModModelShape ball = make_ball();
    static WSModSimpleShape fine[4];
    CHECK(wsmod_simple_shape_make(&ball, g_textures, g_no_glows, SIDE, 4, fine));
    size_t left = 0;
    for (size_t i = 0; i < 4 * WSMOD_SIMPLE_TRIANGLES * 3; i++) {
        const float* place = fine[i / (WSMOD_SIMPLE_TRIANGLES * 3)].corners[i % (WSMOD_SIMPLE_TRIANGLES * 3)].place;
        const float away = sqrtf(place[0] * place[0] + place[1] * place[1] + place[2] * place[2]);
        if (away > 0.0f) {
            left++;
        }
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
    CHECK(wsmod_simple_shape_make(&ball, g_textures, g_no_glows, SIDE, 1, &one_sided));
    ball.indices = both;
    ball.index_count *= 2;
    ball.parts[0].count = ball.index_count;
    CHECK(wsmod_simple_shape_make(&ball, g_textures, g_no_glows, SIDE, 1, &g_simple));
    for (size_t i = 0; i < WSMOD_SIMPLE_TRIANGLES * 3; i++) {
        CHECK(g_simple.corners[i].two_sided == 1.0f || i >= triangles_left() * 3);
        g_simple.corners[i].two_sided = 0.0f;
    }
    CHECK(memcmp(&g_simple, &one_sided, sizeof g_simple) == 0);
}

/// A shape that is simple already stays as it is; without a texture it is gray.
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
    CHECK(wsmod_simple_shape_make(&shape, g_textures, g_no_glows, SIDE, 1, &g_simple));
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
    CHECK(wsmod_simple_shape_make(&shape, g_textures, g_no_glows, SIDE, 1, &g_simple));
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
        const float* first = g_simple.corners[i * 3].place;
        const float* second = g_simple.corners[i * 3 + 1].place;
        const float* third = g_simple.corners[i * 3 + 2].place;
        const float surface = ((second[0] - first[0]) * (third[2] - first[2]) -
            (second[2] - first[2]) * (third[0] - first[0])) / 2.0f;
        if (surface < 0.0f) {
            over++;
        }
        covered += surface;
    }
    CHECK(over == 0 && covered > 0.9f * 32.0f * 24.0f);
}

/// What cannot be made simple without losing its size is refused: many thin pieces. So is what is all holes.
static void test_refused() {
    for (uint32_t i = 0; i < 250; i++) {
        for (uint32_t corner = 0; corner < 3; corner++) {
            const float round = (float)i * 2.4f;
            const float out = 1.0f + (float)i * 0.1f;
            const float size = 0.1f - (float)i * 0.0003f; // the outer ones are smaller, and go first
            const WSModModelPoint point = {
                    .place = {
                        out * cosf(round) + (corner == 1 ? size : 0.0f), corner == 2 ? size : 0.0f,
                        out * sinf(round)
                    },
                    .color = {0.5f, 0.5f, 0.5f}, .shares = {1.0f},
                };
            g_points[i * 3 + corner] = point;
            g_indices[i * 3 + corner] = (uint16_t)(i * 3 + corner);
        }
    }
    const WSModModelShape thin = {
            .points = g_points, .indices = g_indices, .point_count = 750, .index_count = 750, .part_count = 1,
            .parts = {{.count = 750}}, .high = 0.1f, .wide = 26.0f,
        };
    CHECK(!wsmod_simple_shape_make(&thin, g_textures, g_no_glows, SIDE, 1, &g_simple));
    CHECK(wsmod_simple_shape_fewest(&thin, 1, WSMOD_FINE_PARTS) == WSMOD_FINE_PARTS); // there is room for all pieces
    CHECK(wsmod_simple_shape_fewest(&thin, 1, 2) == 0);
    WSModModelShape ball = make_ball();
    CHECK(wsmod_simple_shape_fewest(&ball, 1, WSMOD_FINE_PARTS) == 1);
    ball.parts[0].layers[0].holes = true;
    CHECK(!wsmod_simple_shape_make(&ball, g_textures, g_no_glows, SIDE, 1, &g_simple));
    CHECK(wsmod_simple_shape_fewest(&ball, 1, WSMOD_FINE_PARTS) == 0);
}

/// Adds a triangle on the ground, of one color and with points of its own.
///
/// @param number  Which it is.
/// @param blue    Its color: blue, else red.
/// @param at      Its corners, east and south.
static void put_triangle(const uint32_t number, const bool blue, const float at[3][2]) {
    for (uint32_t corner = 0; corner < 3; corner++) {
        const WSModModelPoint point = {
                .place = {at[corner][0], 0.0f, at[corner][1]}, .color = {blue ? 0.0f : 1.0f, 0.0f, blue ? 1.0f : 0.0f},
                .shares = {1.0f},
            };
        g_points[number * 3 + corner] = point;
        g_indices[number * 3 + corner] = (uint16_t)(number * 3 + corner);
    }
}

/// Of a ball whose upper half alone is there twice, the inner side first, that shows both sides and the rest does not;
/// and all of it is lit from outside: a rock was full of holes where only the first was kept.
static void test_some_two_sides() {
    static uint16_t some[2 * ROWS * COLUMNS * 6];
    WSModModelShape ball = make_ball();
    uint32_t count = 0;
    for (uint32_t i = 0; i < ball.index_count; i += 3) {
        const uint16_t* one = &g_indices[i];
        const bool upper = g_points[one[0]].place[1] + g_points[one[1]].place[1] + g_points[one[2]].place[1] > 0.0f;
        const uint16_t two[6] = {one[2], one[1], one[0], one[0], one[1], one[2]};
        memcpy(&some[count], upper ? two : one, (upper ? 6 : 3) * sizeof *one);
        count += upper ? 6 : 3;
    }
    ball.indices = some;
    ball.index_count = count;
    ball.parts[0].count = count;
    CHECK(wsmod_simple_shape_make(&ball, g_textures, g_no_glows, SIDE, WSMOD_FINE_PARTS, g_fine));
    size_t shows = 0;
    for (size_t i = 0; i < WSMOD_FINE_PARTS * WSMOD_SIMPLE_TRIANGLES; i++) {
        const WSModSimpleCorner* corners = &g_fine[i / WSMOD_SIMPLE_TRIANGLES].corners[i % WSMOD_SIMPLE_TRIANGLES * 3];
        const float* first = corners[0].place;
        const float* second = corners[1].place;
        const float* third = corners[2].place;
        const float volume = first[0] * (second[1] * third[2] - second[2] * third[1]) +
            first[1] * (second[2] * third[0] - second[0] * third[2]) +
            first[2] * (second[0] * third[1] - second[1] * third[0]);
        if (volume == 0.0f) {
            continue; // left over
        }
        const float height = first[1] + second[1] + third[1];
        CHECK(volume > 0.0f || corners[0].two_sided == 1.0f); // else there is a hole
        CHECK(height > -3.0f || corners[0].two_sided == 0.0f);
        // seen from outside it is lit by the way it faces there
        const float* normal = corners[0].normal;
        const float out = (normal[0] * first[0] + normal[1] * first[1] + normal[2] * first[2]) *
            (volume > 0.0f ? 1.0f : -1.0f);
        CHECK(out > 0.0f);
        shows++;
    }
    CHECK(shows > 300);
}

/// Many small blue triangles around a point and a red one that is as large as all of them together: the point is as
/// much of one as of the other, though the small ones are looked at in fewer places.
static void test_small_triangles() {
    constexpr uint32_t small = 60;
    static uint8_t* const none[WSMOD_MODEL_LAYERS] = {};
    for (uint32_t i = 0; i < small; i++) {
        const float from = (float)i * 0.05f;
        const float to = from + 0.05f;
        const float at[3][2] = {{0.0f, 0.0f}, {cosf(from), sinf(from)}, {cosf(to), sinf(to)}};
        put_triangle(i, true, at);
    }
    const float all = (float)small * sinf(0.05f); // twice their surface
    const float red[3][2] = {{0.0f, 0.0f}, {-all, -1.0f}, {0.0f, -1.0f}};
    const float large[3][2] = {{100.0f, 0.0f}, {112.0f, 0.0f}, {100.0f, 12.0f}};
    put_triangle(small, false, red);
    put_triangle(small + 1, false, large);
    const WSModModelShape shape = {
            .points = g_points, .indices = g_indices, .point_count = (small + 2) * 3,
            .index_count = (small + 2) * 3, .part_count = 1, .parts = {{.count = (small + 2) * 3}}, .wide = 112.0f,
        };
    CHECK(wsmod_simple_shape_make(&shape, &none, g_no_glows, SIDE, 1, &g_simple));
    size_t found = 0;
    for (size_t i = 0; i < (small + 2) * 3; i++) {
        const WSModSimpleCorner* corner = &g_simple.corners[i];
        if (corner->place[0] == 0.0f && corner->place[2] == 0.0f) {
            CHECK(near(corner->color[0], 0.5f, 0.02f) && near(corner->color[2], 0.5f, 0.02f));
            found++;
        }
    }
    CHECK(found == small + 1);
}

/// Takes what a corner glows apart, as lod.hlsl does.
///
/// @param corner  The corner.
/// @param glow    Receives it.
static void glow_of(const WSModSimpleCorner* corner, float glow[3]) {
    uint32_t packed = (uint32_t)corner->glow;
    for (size_t i = 3; i-- > 0;) {
        const float root = (float)(packed & 255) / 255.0f;
        glow[i] = root * root * 4.0f;
        packed >>= 8;
    }
}

/// The ball's lower half glows as far as each thing that can say so does: its share of the blue is not lit any more, and
/// shines in the layer's glow color. The red half stays as it was.
static void test_glow() {
    static uint8_t second[SIDE * SIDE * 4];
    static uint8_t* const glows[1][WSMOD_MODEL_LAYERS] = {{nullptr, second}};
    for (size_t i = 0; i < SIDE * SIDE; i++) {
        second[i * 4] = 255; // red: all of it
        second[i * 4 + 2] = 51; // blue: a fifth
        g_blue[i * 4 + 3] = 102; // the texture's own last channel: two fifths
    }
    const struct {
        WSModGlowFrom from;
        float strength;
        float share;
    } cases[] = {
            {WSMOD_GLOW_EVEN, 0.5f, 0.5f}, {WSMOD_GLOW_ALPHA, 1.0f, 0.4f}, {WSMOD_GLOW_NOT_ALPHA, 1.0f, 0.6f},
            {WSMOD_GLOW_BLUE, 1.0f, 0.2f}, {WSMOD_GLOW_NOT_BLUE, 0.5f, 0.4f}, {WSMOD_GLOW_RED, 1.0f, 1.0f},
            {WSMOD_GLOW_NOT_RED, 1.0f, 0.0f}, {WSMOD_GLOW_RED, 3.0f, 1.0f}, {WSMOD_GLOW_RED, 0.0f, 0.0f},
        };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        WSModModelShape ball = make_ball();
        WSModModelLayer* blue = &ball.parts[0].layers[1];
        blue->glow_from = cases[i].from;
        blue->glow = cases[i].strength;
        blue->glow_color[0] = 9.0f; // there is no red in it
        blue->glow_color[2] = 2.0f;
        CHECK(wsmod_simple_shape_make(&ball, g_textures, glows, SIDE, 1, &g_simple));
        size_t low = 0;
        for (size_t k = 0; k < WSMOD_SIMPLE_TRIANGLES * 3; k++) {
            const WSModSimpleCorner* corner = &g_simple.corners[k];
            float glow[3];
            glow_of(corner, glow);
            if (corner->place[1] < -5.0f) {
                CHECK(near(corner->color[2], 1.0f - cases[i].share, 0.01f));
                CHECK(near(glow[2], 2.0f * cases[i].share, 0.03f) && glow[0] == 0.0f);
                low++;
            }
            else if (corner->place[1] > 5.0f) {
                CHECK(corner->glow == 0.0f && near(corner->color[0], 1.0f, 0.01f));
            }
        }
        CHECK(low > 20);
    }
}

/// A flight of boards that hang together by their ends: with few triangles most of them are gone, though it is as long
/// and as high as before. It is better made of more.
static void test_boards() {
    constexpr uint32_t boards = 200;
    for (uint32_t i = 0; i < boards; i++) {
        for (uint32_t corner = 0; corner < 4; corner++) {
            const float along = (float)i + (corner < 2 ? 0.0f : 0.8f);
            const float across = corner % 2 == 0 ? 0.0f : 2.0f;
            const WSModModelPoint point = {
                    .place = {along, i % 2 == 0 ? 0.0f : 0.5f, across}, .color = {0.5f, 0.5f, 0.5f}, .shares = {1.0f},
                };
            g_points[i * 4 + corner] = point;
        }
        const uint16_t first = (uint16_t)(i * 4);
        const uint16_t corners[6] = {
                first, (uint16_t)(first + 1), (uint16_t)(first + 2), (uint16_t)(first + 2), (uint16_t)(first + 1),
                (uint16_t)(first + 3),
            };
        memcpy(&g_indices[i * 6], corners, sizeof corners);
    }
    const WSModModelShape flight = {
            .points = g_points, .indices = g_indices, .point_count = boards * 4, .index_count = boards * 6,
            .part_count = 1, .parts = {{.count = boards * 6}}, .high = 0.5f, .wide = 199.8f,
        };
    CHECK(wsmod_simple_shape_make(&flight, g_textures, g_no_glows, SIDE, 1, &g_simple)); // it can be
    CHECK(wsmod_simple_shape_fewest(&flight, 1, WSMOD_FINE_PARTS) == WSMOD_FINE_PARTS);
    CHECK(wsmod_simple_shape_fewest(&flight, 1, 1) == 1); // if there is nothing better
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
    test_some_two_sides();
    test_small_triangles();
    test_boards();
    test_glow();
    return check_report();
}
