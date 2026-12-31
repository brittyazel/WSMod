// ground_shape.c - see ground_shape.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "ground_shape.h"

#include "image.h"
#include "map_sizes.h"
#include "square_layout.h"
#include "../log.h"
#include "../../utils/fields.h"

#include <string.h>

/// What tells the ground's height at a place of a square: not called, but its place in an object's table tells that the
/// object is a square's ground. And in what that calls, how it gets the heights.
static constexpr uint32_t ASK_RVA = 0x2e6790;
static constexpr size_t ASK_SLOT = 24;
static constexpr uint32_t READ_RVA = 0x2da6dd;
#define READ "FF 50 48 48 8B 4C 24 20 48 8B 01 FF 50 10 48 8B 4C 24 20 8B 58 2C 4C 8B E8 8B 40 28 0F AF C6 0F AF DF 03 D8 " \
        "48 8B 01 FF 50 18"

/// A square: its flags (0x10: all of it is loaded, and its props are listed), and its ground.
static constexpr size_t SQUARE_FLAGS = 0x24;
static constexpr uint32_t FLAG_PROPS_LISTED = 0x10;
static constexpr size_t SQUARE_GROUND = 0x10;

/// Gets one of the layers of a square's ground.
///
/// @param ground  The ground.
/// @param layer   Which.
/// @param out     Receives it, held once.
/// @param one     1.
/// @return Below 0 if it cannot.
typedef int32_t GetLayer(uint8_t* ground, int32_t layer, uint8_t** out, int32_t one);
static constexpr size_t GET_LAYER_SLOT = 9;
static constexpr int32_t HEIGHTS_LAYER = 0;

/// Tells what a layer is like, or where its first number is: that of the square's own corner, though there is a row
/// more on each side.
///
/// @param layer  The layer.
/// @return The one or the other.
typedef uint8_t* AskLayer(uint8_t* layer);
static constexpr size_t LET_GO_SLOT = 1;
static constexpr size_t LIKE_SLOT = 2;
static constexpr size_t NUMBERS_SLOT = 3;
/// How many bytes from one number to the next along x, and along z (two int32_t).
static constexpr size_t LIKE_STEP = 0x28;
static constexpr size_t LIKE_ROW = 0x2c;

/// Lets go of a layer.
///
/// @param layer  The layer.
/// @return How often it is still held.
typedef uint32_t LetGo(uint8_t* layer);

/// A height is the low 15 bits, in eighths of a meter from here; the highest bit marks a hole.
static constexpr float LOWEST_M = -2048.0f;
static constexpr float STEP_M = 4096.0f / 32767.0f;
static constexpr uint16_t HEIGHT_BITS = 0x7fff;
static constexpr uint16_t HOLE_BIT = 0x8000;

static const void* g_ask; ///< nullptr if the game's code is not known.

/// Gets a function out of an object's table.
///
/// @param object  The object.
/// @param place   Its place in the table.
/// @return It.
static void* function_of(const uint8_t* object, const size_t place) {
    return wsmod_pointer_at(wsmod_pointer_at(object) + place * sizeof(void*));
}

/// Checks the bytes.
bool wsmod_ground_shape_start() {
    if (!wsmod_game_image_matches_pattern(READ_RVA, READ)) {
        wsmod_log("ground_shape: the code of the ground's heights is not the build this knows");
        return false;
    }
    g_ask = wsmod_game_image_rva_to_ptr(ASK_RVA, 1);
    return g_ask != nullptr;
}

/// Copies the heights out of their layer.
///
/// @param layer  The layer.
/// @param shape  Receives them.
/// @return False if it is not laid out as this knows.
static bool copy_heights(uint8_t* layer, WSModGroundShape* shape) {
    AskLayer* like_of = (AskLayer*)function_of(layer, LIKE_SLOT);
    AskLayer* numbers_of = (AskLayer*)function_of(layer, NUMBERS_SLOT);
    const uint8_t* like = like_of(layer);
    const uint8_t* numbers = numbers_of(layer);
    if (!like || !numbers) {
        return false;
    }
    const int32_t step = (int32_t)wsmod_number_at(like, LIKE_STEP);
    const int32_t row = (int32_t)wsmod_number_at(like, LIKE_ROW);
    if (step != (int32_t)sizeof(uint16_t) || row < (int32_t)(WSMOD_GROUND_CORNERS * sizeof(uint16_t))) {
        return false;
    }
    for (size_t z = 0; z < WSMOD_GROUND_CORNERS; z++) {
        uint16_t line[WSMOD_GROUND_CORNERS];
        memcpy(line, numbers + z * (size_t)row, sizeof line);
        for (size_t x = 0; x < WSMOD_GROUND_CORNERS; x++) {
            shape->heights[z][x] = (float)(line[x] & HEIGHT_BITS) * STEP_M + LOWEST_M;
            if (z < WSMOD_GROUND_PATCHES && x < WSMOD_GROUND_PATCHES) {
                shape->holes[z][x] = (line[x] & HOLE_BIT) != 0;
            }
        }
    }
    return true;
}

/// Only of a square that is all there: asking for a layer of another would wait for it.
bool wsmod_ground_shape_read(const uint8_t* square, WSModGroundShape* shape) {
    if (!g_ask || (wsmod_number_at(square, SQUARE_FLAGS) & FLAG_PROPS_LISTED) == 0) {
        return false;
    }
    uint8_t* ground = wsmod_pointer_at(square + SQUARE_GROUND);
    if (!ground || function_of(ground, ASK_SLOT) != g_ask) {
        return false;
    }
    uint8_t* layer = nullptr;
    GetLayer* get_layer = (GetLayer*)function_of(ground, GET_LAYER_SLOT);
    if (get_layer(ground, HEIGHTS_LAYER, &layer, 1) < 0 || !layer) {
        return false;
    }
    constexpr float square_m = (float)WSMOD_GROUND_PATCHES * WSMOD_GROUND_PATCH_M;
    const int32_t column = (int32_t)wsmod_number_at(square, WSMOD_SQUARE_COLUMN);
    const int32_t row = (int32_t)wsmod_number_at(square, WSMOD_SQUARE_ROW);
    shape->x = (float)(column - WSMOD_GROUND_MIDDLE) * square_m;
    shape->z = (float)(row - WSMOD_GROUND_MIDDLE) * square_m;
    const bool copied = copy_heights(layer, shape);
    LetGo* let_go = (LetGo*)function_of(layer, LET_GO_SLOT);
    (void)let_go(layer);
    return copied;
}

/// The height of a patch's middle, as the game works it out: nearer to the diagonal that is more level.
///
/// @param corners  The patch's: north west, north east, south west, and south east.
/// @return It.
static float middle_of(const float corners[4]) {
    const float one_way = corners[1] - corners[2];
    const float other_way = corners[0] - corners[3];
    const float one_share = 1.0f / (one_way * one_way + 1.0f);
    const float other_share = 1.0f / (other_way * other_way + 1.0f);
    const float sum = (corners[1] + corners[2]) * one_share + (corners[0] + corners[3]) * other_share;
    return sum * 0.5f / (one_share + other_share);
}

/// Goes around each patch.
void wsmod_ground_shape_triangles(const WSModGroundShape* shape, WSModGroundTriangle* triangle, void* context) {
    static constexpr size_t AROUND[5] = {0, 1, 3, 2, 0}; // the corners in turn
    for (size_t row = 0; row < WSMOD_GROUND_PATCHES; row++) {
        for (size_t column = 0; column < WSMOD_GROUND_PATCHES; column++) {
            if (shape->holes[row][column]) {
                continue;
            }
            float heights[4];
            float points[4][3];
            for (size_t i = 0; i < 4; i++) {
                const size_t x = column + i % 2;
                const size_t z = row + i / 2;
                heights[i] = shape->heights[z][x];
                points[i][0] = shape->x + (float)x * WSMOD_GROUND_PATCH_M;
                points[i][1] = heights[i];
                points[i][2] = shape->z + (float)z * WSMOD_GROUND_PATCH_M;
            }
            const float middle[3] = {
                    points[0][0] + WSMOD_GROUND_PATCH_M / 2.0f, middle_of(heights),
                    points[0][2] + WSMOD_GROUND_PATCH_M / 2.0f,
                };
            for (size_t i = 0; i < 4; i++) {
                float corners[3][3];
                memcpy(corners[0], points[AROUND[i]], sizeof corners[0]);
                memcpy(corners[1], points[AROUND[i + 1]], sizeof corners[1]);
                memcpy(corners[2], middle, sizeof corners[2]);
                triangle(context, corners);
            }
        }
    }
}
