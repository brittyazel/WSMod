// test_ground_shape.c - host unit tests of `game/ground_shape`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/game/ground_shape.h"
#include "platform/game/image.h"
#include "platform/game/map_sizes.h"
#include "utils/fields.h"

#include <math.h>
#include <string.h>

static const uint8_t g_ask[1]; ///< Stands for the game's function that tells the height at a place.

/// The numbers of a square with the row more on each side.
static constexpr size_t STORED = WSMOD_GROUND_CORNERS + 2;
static uint16_t g_numbers[STORED][STORED];
static int g_held;
static uint8_t g_like[0x30];

/// A square, its ground, and the ground's layer: each with a table of functions first.
static uint8_t g_square[0x40];
static void* g_ground_table[25];
static void** g_ground = g_ground_table;
static void* g_layer_table[4];
static void** g_layer = g_layer_table;

/// It is the build this knows.
bool wsmod_game_image_matches_pattern([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const char* pattern) {
    return true;
}

/// Any address will do.
void* wsmod_game_image_rva_to_ptr([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const size_t length) {
    return (void*)g_ask;
}

/// Hands out the heights.
///
/// @param ground  The ground.
/// @param layer   0.
/// @param out     Receives the layer.
/// @param one     1.
/// @return 0.
static int32_t get_layer(const uint8_t* ground, const int32_t layer, uint8_t** out, const int32_t one) {
    CHECK(ground == (const uint8_t*)&g_ground && layer == 0 && one == 1);
    g_held++;
    *out = (uint8_t*)&g_layer;
    return 0;
}

/// Counts it.
///
/// @param layer  The layer.
/// @return How often it is held.
static uint32_t let_go([[maybe_unused]] const uint8_t* layer) {
    g_held--;
    return (uint32_t)g_held;
}

/// How it is laid out.
///
/// @param layer  Not used.
/// @return It.
static uint8_t* like([[maybe_unused]] const uint8_t* layer) {
    return g_like;
}

/// The number of the square's own corner.
///
/// @param layer  Not used.
/// @return Where it is.
static uint8_t* numbers([[maybe_unused]] const uint8_t* layer) {
    return (uint8_t*)&g_numbers[1][1];
}

/// What the game stores for a height.
///
/// @param height  In meters.
/// @return Its number.
static uint16_t stored(const float height) {
    return (uint16_t)lroundf((height + 2048.0f) / 4096.0f * 32767.0f);
}

/// Sets a square up whose ground rises to the east, with a hole.
static void set_up() {
    for (size_t z = 0; z < STORED; z++) {
        for (size_t x = 0; x < STORED; x++) {
            g_numbers[z][x] = stored(-840.0f + (float)x - 1.0f);
        }
    }
    g_numbers[1 + 3][1 + 5] |= 0x8000;
    const int32_t step_and_row[2] = {2, (int32_t)(STORED * 2)};
    memcpy(g_like + 0x28, step_and_row, sizeof step_and_row);
    g_ground_table[9] = (void*)get_layer;
    g_ground_table[24] = (void*)g_ask;
    g_layer_table[1] = (void*)let_go;
    g_layer_table[2] = (void*)like;
    g_layer_table[3] = (void*)numbers;
    const int32_t place[2] = {WSMOD_GROUND_MIDDLE + 139, WSMOD_GROUND_MIDDLE - 68};
    memcpy(g_square + 0x08, place, sizeof place);
    wsmod_set_pointer_at(g_square + 0x10, (const uint8_t*)&g_ground);
    const uint32_t loaded = 0x10;
    memcpy(g_square + 0x24, &loaded, sizeof loaded);
}

/// The heights, the hole, and where in the world they are.
static void test_read() {
    WSModGroundShape shape;
    CHECK(wsmod_ground_shape_read(g_square, &shape) && g_held == 0);
    CHECK(shape.x == 4448.0f && shape.z == -2176.0f);
    CHECK(near(shape.heights[0][0], -840.0f, 0.07f) && near(shape.heights[16][16], -824.0f, 0.07f));
    CHECK(near(shape.heights[3][5], -835.0f, 0.07f) && shape.holes[3][5]);
    CHECK(!shape.holes[5][3] && !shape.holes[0][0]);
}

/// One that is not loaded, of another kind, or laid out otherwise is not read, and nothing stays held.
static void test_not_read() {
    WSModGroundShape shape;
    const uint32_t not_loaded = 0;
    memcpy(g_square + 0x24, &not_loaded, sizeof not_loaded);
    CHECK(!wsmod_ground_shape_read(g_square, &shape));
    set_up();
    g_ground_table[24] = nullptr;
    CHECK(!wsmod_ground_shape_read(g_square, &shape));
    set_up();
    const int32_t floats = 4;
    memcpy(g_like + 0x28, &floats, sizeof floats);
    CHECK(!wsmod_ground_shape_read(g_square, &shape) && g_held == 0);
    set_up();
}

/// The area of all triangles seen from above, and how many there are.
typedef struct {
    float area;
    int count;
} Sum;

/// Adds one, and checks that it is on the slope.
///
/// @param context  A Sum.
/// @param points   The triangle.
static void add(void* context, const float points[3][3]) {
    Sum* sum = context;
    const float x1 = points[1][0] - points[0][0];
    const float z1 = points[1][2] - points[0][2];
    const float x2 = points[2][0] - points[0][0];
    const float z2 = points[2][2] - points[0][2];
    sum->area += fabsf(x1 * z2 - x2 * z1) / 2.0f;
    sum->count++;
    for (size_t i = 0; i < 3; i++) {
        CHECK(near(points[i][1], -840.0f + (points[i][0] - 4448.0f) / 2.0f, 0.1f));
    }
}

/// They cover the square but for the hole, and lie on the ground.
static void test_triangles() {
    WSModGroundShape shape;
    CHECK(wsmod_ground_shape_read(g_square, &shape));
    Sum sum = {};
    wsmod_ground_shape_triangles(&shape, add, &sum);
    CHECK(sum.count == 255 * 4 && near(sum.area, 32.0f * 32.0f - 4.0f, 0.1f));
}

/// Runs all of them.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    set_up();
    WSModGroundShape shape;
    CHECK(!wsmod_ground_shape_read(g_square, &shape)); // before the code is known
    CHECK(wsmod_ground_shape_start());
    test_read();
    test_not_read();
    test_triangles();
    return check_report();
}
