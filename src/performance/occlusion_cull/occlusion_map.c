// occlusion_map.c - building the map from a grid read back, and testing boxes against it (see occlusion_map.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "occlusion_map.h"

#include "../../utils/numbers.h"

#include <emmintrin.h>
#include <float.h>
#include <math.h>
#include <string.h>

/// A point or corner nearer the camera than this (meters) counts as at the camera: its projection is not trusted.
static constexpr float NEAR_METERS = 0.1f;
/// A box is hidden only if its nearest corner is farther than what hides it by this share of that distance...
static constexpr float HIDDEN_MARGIN_SHARE = 0.02f;
/// ...plus this many meters.
static constexpr float HIDDEN_MARGIN_METERS = 0.5f;
/// How far a perspective camera's numbers may be from what they should be: its w from meters (a share), and how much
/// its depth may change to the side (in depth-buffer units, for each meter of the way ahead).
static constexpr double PERSPECTIVE_TOLERANCE = 1e-3;
static constexpr double SIDEWAYS_TOLERANCE = 1e-4;

/// Inverts a matrix with cofactors, in double precision.
///
/// @param matrix  The matrix.
/// @param out     Receives the inverse, row by row (16 numbers).
/// @return False if it has none (or nearly none).
static bool invert_double(const WSModOcclusionMatrix* matrix, double out[16]) {
    double from[16];
    for (int i = 0; i < 16; i++) {
        from[i] = matrix->rows[i / 4][i % 4];
    }
    double inverse[16];
    inverse[0] = from[5] * from[10] * from[15] - from[5] * from[11] * from[14] - from[9] * from[6] * from[15] +
        from[9] * from[7] * from[14] + from[13] * from[6] * from[11] - from[13] * from[7] * from[10];
    inverse[4] = -from[4] * from[10] * from[15] + from[4] * from[11] * from[14] + from[8] * from[6] * from[15] -
        from[8] * from[7] * from[14] - from[12] * from[6] * from[11] + from[12] * from[7] * from[10];
    inverse[8] = from[4] * from[9] * from[15] - from[4] * from[11] * from[13] - from[8] * from[5] * from[15] +
        from[8] * from[7] * from[13] + from[12] * from[5] * from[11] - from[12] * from[7] * from[9];
    inverse[12] = -from[4] * from[9] * from[14] + from[4] * from[10] * from[13] + from[8] * from[5] * from[14] -
        from[8] * from[6] * from[13] - from[12] * from[5] * from[10] + from[12] * from[6] * from[9];
    inverse[1] = -from[1] * from[10] * from[15] + from[1] * from[11] * from[14] + from[9] * from[2] * from[15] -
        from[9] * from[3] * from[14] - from[13] * from[2] * from[11] + from[13] * from[3] * from[10];
    inverse[5] = from[0] * from[10] * from[15] - from[0] * from[11] * from[14] - from[8] * from[2] * from[15] +
        from[8] * from[3] * from[14] + from[12] * from[2] * from[11] - from[12] * from[3] * from[10];
    inverse[9] = -from[0] * from[9] * from[15] + from[0] * from[11] * from[13] + from[8] * from[1] * from[15] -
        from[8] * from[3] * from[13] - from[12] * from[1] * from[11] + from[12] * from[3] * from[9];
    inverse[13] = from[0] * from[9] * from[14] - from[0] * from[10] * from[13] - from[8] * from[1] * from[14] +
        from[8] * from[2] * from[13] + from[12] * from[1] * from[10] - from[12] * from[2] * from[9];
    inverse[2] = from[1] * from[6] * from[15] - from[1] * from[7] * from[14] - from[5] * from[2] * from[15] +
        from[5] * from[3] * from[14] + from[13] * from[2] * from[7] - from[13] * from[3] * from[6];
    inverse[6] = -from[0] * from[6] * from[15] + from[0] * from[7] * from[14] + from[4] * from[2] * from[15] -
        from[4] * from[3] * from[14] - from[12] * from[2] * from[7] + from[12] * from[3] * from[6];
    inverse[10] = from[0] * from[5] * from[15] - from[0] * from[7] * from[13] - from[4] * from[1] * from[15] +
        from[4] * from[3] * from[13] + from[12] * from[1] * from[7] - from[12] * from[3] * from[5];
    inverse[14] = -from[0] * from[5] * from[14] + from[0] * from[6] * from[13] + from[4] * from[1] * from[14] -
        from[4] * from[2] * from[13] - from[12] * from[1] * from[6] + from[12] * from[2] * from[5];
    inverse[3] = -from[1] * from[6] * from[11] + from[1] * from[7] * from[10] + from[5] * from[2] * from[11] -
        from[5] * from[3] * from[10] - from[9] * from[2] * from[7] + from[9] * from[3] * from[6];
    inverse[7] = from[0] * from[6] * from[11] - from[0] * from[7] * from[10] - from[4] * from[2] * from[11] +
        from[4] * from[3] * from[10] + from[8] * from[2] * from[7] - from[8] * from[3] * from[6];
    inverse[11] = -from[0] * from[5] * from[11] + from[0] * from[7] * from[9] + from[4] * from[1] * from[11] -
        from[4] * from[3] * from[9] - from[8] * from[1] * from[7] + from[8] * from[3] * from[5];
    inverse[15] = from[0] * from[5] * from[10] - from[0] * from[6] * from[9] - from[4] * from[1] * from[10] +
        from[4] * from[2] * from[9] + from[8] * from[1] * from[6] - from[8] * from[2] * from[5];
    const double determinant = from[0] * inverse[0] + from[1] * inverse[4] + from[2] * inverse[8] +
        from[3] * inverse[12];
    if (!isfinite(determinant) || fabs(determinant) < 1e-30) {
        return false;
    }
    for (int i = 0; i < 16; i++) {
        out[i] = inverse[i] / determinant;
    }
    return true;
}

/// A point's depth is z / w, both sums over the point's coordinates. In a perspective camera w is the distance ahead,
/// and z is that times `at_infinity`, plus `per_meter`: so z's column of the matrix is w's times the first, but for the
/// second in its last number.
bool wsmod_occlusion_depth_scale(const WSModOcclusionMatrix* view_projection, WSModOcclusionDepthScale* out) {
    const float (*matrix)[4] = view_projection->rows;
    double ahead_squared = 0.0; // of w's column: how much w grows for a meter ahead
    double shared = 0.0;
    for (int axis = 0; axis < 3; axis++) {
        const double z = matrix[axis][2];
        const double w = matrix[axis][3];
        ahead_squared += w * w;
        shared += z * w;
    }
    if (!(fabs(sqrt(ahead_squared) - 1.0) < PERSPECTIVE_TOLERANCE)) {
        return false;
    }
    const double at_infinity = shared / ahead_squared;
    const double per_meter = (double)matrix[3][2] - at_infinity * (double)matrix[3][3];
    for (int axis = 0; axis < 3; axis++) {
        if (!(fabs((double)matrix[axis][2] - at_infinity * (double)matrix[axis][3]) < SIDEWAYS_TOLERANCE)) {
            return false;
        }
    }
    if (!isfinite(per_meter) || fabs(per_meter) < 1e-12) {
        return false;
    }
    out->at_infinity = at_infinity;
    out->per_meter = per_meter;
    // the far plane: the farther of the two ends of the buffer's range (with an infinite far plane, one end is
    // infinitely far)
    const double far_meters = fmax(per_meter / (0.0 - at_infinity), per_meter / (1.0 - at_infinity));
    out->far_meters = isfinite(far_meters) && far_meters < FLT_MAX ? (float)far_meters : FLT_MAX;
    return far_meters > 0.0;
}

/// Marks the map empty (no levels): it hides nothing.
void wsmod_occlusion_map_clear(WSModOcclusionMap* map) {
    map->levels = 0;
    map->cells_hit = 0;
}

/// How a cell of the grid goes to the new camera's clip space. A point t meters ahead of the old camera, seen by it at
/// (x, y) on the screen (-1 to 1), is at t * (x * across + y * up + ahead) + moved there: the numbers are x, y, and w
/// (how far ahead of the new camera it is).
typedef struct {
    float across[3];
    float up[3];
    float ahead[3];
    float moved[3];
} Move;

/// Works that out once, in double precision: through the world, whose coordinates run to thousands of meters while the
/// near plane is at 0.1 m, floats put a third of the points in the wrong cell even with the camera standing still. What
/// comes out goes from one camera to the other, without the world's coordinates, and floats hold it.
///
/// @param grid  The grid, with the camera that drew it.
/// @param now   The camera now.
/// @param out   Receives it.
/// @return False if the grid's camera cannot be inverted.
static bool work_out_move(const WSModOcclusionGrid* grid, const WSModOcclusionMatrix* now, Move* out) {
    double inverse[16];
    if (!invert_double(&grid->view_projection, inverse)) {
        return false;
    }
    static constexpr int COMPONENTS[3] = {0, 1, 3}; // x, y, w
    for (int i = 0; i < 3; i++) {
        double column[4]; // of the inverse times the new camera: what x, y, the depth, and 1 each add
        for (int row = 0; row < 4; row++) {
            column[row] = 0.0;
            for (int k = 0; k < 4; k++) {
                column[row] += inverse[row * 4 + k] * now->rows[k][COMPONENTS[i]];
            }
        }
        // the depth is a + b / t, and the whole is to be multiplied by t
        out->across[i] = (float)column[0];
        out->up[i] = (float)column[1];
        out->ahead[i] = (float)(column[3] + grid->scale.at_infinity * column[2]);
        out->moved[i] = (float)(grid->scale.per_meter * column[2]);
    }
    return true;
}

/// The middle of the part of a column (or row) that is in the picture, in cells from its left (or top): the last one
/// may reach past the picture's edge.
///
/// @param index    The column or row.
/// @param picture  The picture's width or height, in cells.
/// @return The middle.
static float middle_of(const uint32_t index, const float picture) {
    const float first = (float)index;
    const float end = wsmod_smaller(first + 1.0f, picture);
    return (first + end) * 0.5f;
}

/// Puts a row of the grid on the map, four cells at a time: each one's farthest point is put back in front of the
/// camera that drew it, and taken to the new camera's screen; the map's cell there keeps the farthest that lands in it.
/// Cells with the sky in them, or that land behind the camera or off the screen, land nowhere.
///
/// @param grid     The grid, at least four cells wide.
/// @param move     Where its cells go.
/// @param middles  Each column's middle on the screen, -1 to 1.
/// @param row      The row.
/// @param placed   The map's cells: 0 where nothing landed.
static void land_row(const WSModOcclusionGrid* grid, const Move* move, const float* middles, const uint32_t row,
                     float* placed) {
    const uint32_t width = grid->width;
    const float* pairs = grid->cells + (size_t)row * width * 2;
    // meters = b / (depth - a); a is taken off in two parts, as far away the depth is close to it
    const float camera_depth = (float)grid->scale.at_infinity;
    const __m128 camera = _mm_set1_ps(camera_depth);
    const __m128 camera_rest = _mm_set1_ps((float)(grid->scale.at_infinity - (double)camera_depth));
    const __m128 scale = _mm_set1_ps((float)grid->scale.per_meter);
    const __m128 sky = _mm_set1_ps(grid->scale.far_meters * 0.999f);
    const bool farther_is_larger = grid->scale.per_meter < 0.0;
    // the parts of x, y, and w that are the same along the row
    const float screen_y = 1.0f - middle_of(row, grid->picture_height) / grid->picture_height * 2.0f;
    __m128 across[3];
    __m128 along_row[3];
    __m128 moved[3];
    for (int i = 0; i < 3; i++) {
        across[i] = _mm_set1_ps(move->across[i]);
        along_row[i] = _mm_set1_ps(screen_y * move->up[i] + move->ahead[i]);
        moved[i] = _mm_set1_ps(move->moved[i]);
    }
    const __m128 picture_width = _mm_set1_ps(grid->picture_width);
    const __m128 picture_height = _mm_set1_ps(grid->picture_height);
    const __m128 near_limit = _mm_set1_ps(NEAR_METERS);
    const __m128 half = _mm_set1_ps(0.5f);
    const __m128 zero = _mm_setzero_ps();
    for (uint32_t next = 0; next < width; next += 4) {
        const uint32_t column = next + 4 <= width ? next : width - 4; // (one landed twice changes nothing)
        const __m128 first_two = _mm_loadu_ps(pairs + (size_t)column * 2);
        const __m128 last_two = _mm_loadu_ps(pairs + (size_t)column * 2 + 4);
        const __m128 depth = farther_is_larger
                                 ? _mm_shuffle_ps(first_two, last_two, _MM_SHUFFLE(3, 1, 3, 1))
                                 : _mm_shuffle_ps(first_two, last_two, _MM_SHUFFLE(2, 0, 2, 0));
        const __m128 meters = _mm_div_ps(scale, _mm_sub_ps(_mm_sub_ps(depth, camera), camera_rest));
        const __m128 screen_x = _mm_loadu_ps(middles + column);
        __m128 clip[3]; // x, y, w
        for (int i = 0; i < 3; i++) {
            const __m128 ray = _mm_add_ps(_mm_mul_ps(screen_x, across[i]), along_row[i]);
            clip[i] = _mm_add_ps(_mm_mul_ps(meters, ray), moved[i]);
        }
        const __m128 per_w = _mm_div_ps(half, clip[2]);
        const __m128 x = _mm_mul_ps(_mm_add_ps(half, _mm_mul_ps(clip[0], per_w)), picture_width);
        const __m128 y = _mm_mul_ps(_mm_sub_ps(half, _mm_mul_ps(clip[1], per_w)), picture_height);
        const __m128 is_something = _mm_and_ps(_mm_cmpgt_ps(meters, zero), _mm_cmplt_ps(meters, sky));
        const __m128 in_width = _mm_and_ps(_mm_cmpge_ps(x, zero), _mm_cmplt_ps(x, picture_width));
        const __m128 in_height = _mm_and_ps(_mm_cmpge_ps(y, zero), _mm_cmplt_ps(y, picture_height));
        const __m128 in_front = _mm_cmpgt_ps(clip[2], near_limit);
        const __m128 in_picture = _mm_and_ps(in_front, _mm_and_ps(in_width, in_height));
        const int lands = _mm_movemask_ps(_mm_and_ps(is_something, in_picture));
        if (lands == 0) {
            continue;
        }
        int32_t to_column[4];
        int32_t to_row[4];
        float ahead[4];
        _mm_storeu_si128((__m128i*)to_column, _mm_cvttps_epi32(x));
        _mm_storeu_si128((__m128i*)to_row, _mm_cvttps_epi32(y));
        _mm_storeu_ps(ahead, clip[2]);
        for (int lane = 0; lane < 4; lane++) {
            if ((lands >> lane & 1) != 0) {
                float* cell = &placed[(size_t)to_row[lane] * width + (size_t)to_column[lane]];
                *cell = wsmod_larger(*cell, ahead[lane]);
            }
        }
    }
}

/// Puts every cell of the grid on the map.
///
/// @param grid    The grid, at least four cells wide.
/// @param move    Where its cells go.
/// @param placed  The map's cells, all 0: where something lands, how far off it is.
static void land(const WSModOcclusionGrid* grid, const Move* move, float* placed) {
    float middles[WSMOD_OCCLUSION_MAX_WIDTH];
    for (uint32_t column = 0; column < grid->width; column++) {
        middles[column] = middle_of(column, grid->picture_width) / grid->picture_width * 2.0f - 1.0f;
    }
    for (uint32_t row = 0; row < grid->height; row++) {
        land_row(grid, move, middles, row, placed);
    }
}

/// Opens the cells nothing landed in: they, and everything beside them, hide nothing.
///
/// @param placed  The map's cells: 0 becomes INFINITY.
/// @param cells   How many, a multiple of 4.
/// @return How many something landed in.
static uint32_t open_empty(float* placed, const size_t cells) {
    static constexpr uint8_t BITS[16] = {0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4};
    const __m128 zero = _mm_setzero_ps();
    const __m128 open = _mm_set1_ps(INFINITY);
    size_t hit = 0;
    for (size_t i = 0; i < cells; i += 4) {
        const __m128 four = _mm_loadu_ps(placed + i);
        const __m128 empty = _mm_cmpeq_ps(four, zero);
        _mm_storeu_ps(placed + i, _mm_or_ps(four, _mm_and_ps(empty, open)));
        hit += 4u - BITS[_mm_movemask_ps(empty)];
    }
    return (uint32_t)hit;
}

/// Each number the largest of three, place by place.
///
/// @param first   The first numbers.
/// @param second  The second...
/// @param third   ...and third.
/// @param count   How many of each.
/// @param out     Receives them; none of the three.
static void largest_of_three(const float* first, const float* second, const float* third, const uint32_t count,
                             float* out) {
    uint32_t i = 0;
    for (; i + 4 <= count; i += 4) {
        const __m128 two = _mm_max_ps(_mm_loadu_ps(first + i), _mm_loadu_ps(second + i));
        _mm_storeu_ps(out + i, _mm_max_ps(two, _mm_loadu_ps(third + i)));
    }
    for (; i < count; i++) {
        out[i] = wsmod_larger(wsmod_larger(first[i], second[i]), third[i]);
    }
}

/// Fills the first level: each cell the farthest of the 3x3 cells around it (cells off the grid are left out), so
/// INFINITY if nothing landed in one of them. Across the rows, then down.
///
/// @param placed  The cells as they landed; changed.
/// @param width   Their width, at least 4.
/// @param height  Their height.
/// @param out     Receives the level.
static void spread_farthest(float* placed, const uint32_t width, const uint32_t height, float* out) {
    for (uint32_t row = 0; row < height; row++) {
        const float* in = placed + (size_t)row * width;
        float* across = out + (size_t)row * width;
        across[0] = wsmod_larger(in[0], in[1]);
        largest_of_three(in, in + 1, in + 2, width - 2, across + 1);
        across[width - 1] = wsmod_larger(in[width - 2], in[width - 1]);
    }
    for (uint32_t row = 0; row < height; row++) {
        const float* middle = out + (size_t)row * width;
        const float* above = row > 0 ? middle - width : middle;
        const float* below = row + 1 < height ? middle + width : middle;
        largest_of_three(above, middle, below, width, placed + (size_t)row * width);
    }
    memcpy(out, placed, (size_t)width * height * sizeof *out);
}

/// Fills a level from the one before: each cell the farthest of the (up to) 2x2 cells it covers.
///
/// @param from         The level before.
/// @param from_width   Its width.
/// @param from_height  Its height.
/// @param out          Receives the level, half as large (rounded up).
static void halve(const float* from, const uint32_t from_width, const uint32_t from_height, float* out) {
    const uint32_t width = (from_width + 1) / 2;
    const uint32_t height = (from_height + 1) / 2;
    for (uint32_t row = 0; row < height; row++) {
        const float* upper = from + (size_t)row * 2 * from_width;
        const float* lower = row * 2 + 1 < from_height ? upper + from_width : upper;
        float* to = out + (size_t)row * width;
        uint32_t column = 0;
        for (; column * 2 + 8 <= from_width; column += 4) {
            const float* above = upper + (size_t)column * 2;
            const float* below = lower + (size_t)column * 2;
            const __m128 left = _mm_max_ps(_mm_loadu_ps(above), _mm_loadu_ps(below));
            const __m128 right = _mm_max_ps(_mm_loadu_ps(above + 4), _mm_loadu_ps(below + 4));
            const __m128 even = _mm_shuffle_ps(left, right, _MM_SHUFFLE(2, 0, 2, 0));
            const __m128 odd = _mm_shuffle_ps(left, right, _MM_SHUFFLE(3, 1, 3, 1));
            _mm_storeu_ps(to + column, _mm_max_ps(even, odd));
        }
        for (; column < width; column++) {
            const uint32_t first = column * 2;
            const uint32_t second = first + 1 < from_width ? first + 1 : first;
            to[column] = wsmod_larger(wsmod_larger(upper[first], upper[second]),
                                      wsmod_larger(lower[first], lower[second]));
        }
    }
}

/// Makes the levels, from the start of the map's storage.
///
/// @param map     The map.
/// @param placed  The cells as they landed, in the end of its storage; changed.
/// @param width   Their width.
/// @param height  Their height.
static void make_levels(WSModOcclusionMap* map, float* placed, const uint32_t width, const uint32_t height) {
    float* next = map->storage;
    uint32_t level_width = width;
    uint32_t level_height = height;
    uint32_t levels = 0;
    while (levels < WSMOD_OCCLUSION_MAX_LEVELS) {
        map->level[levels] = next;
        map->width[levels] = level_width;
        map->height[levels] = level_height;
        if (levels == 0) {
            spread_farthest(placed, width, height, next);
        }
        else {
            halve(map->level[levels - 1], map->width[levels - 1], map->height[levels - 1], next);
        }
        next += (size_t)level_width * level_height;
        levels++;
        if (level_width == 1 && level_height == 1) {
            break;
        }
        level_width = (level_width + 1) / 2;
        level_height = (level_height + 1) / 2;
    }
    map->levels = levels;
}

/// Lands the grid's cells, opens the ones left empty, then makes the levels.
bool wsmod_occlusion_map_build(WSModOcclusionMap* map, const WSModOcclusionGrid* grid,
                               const WSModOcclusionMatrix* view_projection) {
    wsmod_occlusion_map_clear(map);
    const uint32_t width = grid->width;
    const uint32_t height = grid->height;
    if (width < 4 || height == 0 || width > WSMOD_OCCLUSION_MAX_WIDTH || height > WSMOD_OCCLUSION_MAX_HEIGHT) {
        return false;
    }
    // the picture ends in the last column and row
    if (!(grid->picture_width > (float)(width - 1) && grid->picture_width <= (float)width &&
        grid->picture_height > (float)(height - 1) && grid->picture_height <= (float)height)) {
        return false;
    }
    Move move;
    if (!work_out_move(grid, view_projection, &move)) {
        return false;
    }
    map->picture_width = grid->picture_width;
    map->picture_height = grid->picture_height;
    map->view_projection = *view_projection;
    const size_t cells = ((size_t)width * height + 3) / 4 * 4; // whole fours: what is over stays empty
    const size_t room = sizeof map->storage / sizeof map->storage[0];
    float* placed = map->storage + room - cells;
    memset(placed, 0, cells * sizeof *placed);
    land(grid, &move, placed);
    map->cells_hit = open_empty(placed, cells);
    make_levels(map, placed, width, height);
    return true;
}

/// The second half of a box's test: finds the cells the box's screen extent covers in the first level, climbs levels
/// until it covers at most 2x2, and compares its nearest corner with the farthest of those cells.
///
/// @param map      The map (with levels).
/// @param nearest  The box's nearest corner's distance in front of the camera (every corner is in front).
/// @param left     Its extent on the screen (-1..1 where on it): the smallest x...
/// @param right    ...the largest x...
/// @param bottom   ...the smallest y...
/// @param top      ...and the largest y.
/// @return What was found.
static WSModOcclusionResult judge(const WSModOcclusionMap* map, const float nearest, const float left,
                                  const float right, const float bottom, const float top) {
    if (right < -1.0f || left > 1.0f || top < -1.0f || bottom > 1.0f) {
        return WSMOD_OCCLUSION_OFF_SCREEN;
    }
    const uint32_t width = map->width[0];
    const uint32_t height = map->height[0];
    const float column_left = wsmod_larger((wsmod_larger(left, -1.0f) * 0.5f + 0.5f) * map->picture_width, 0.0f);
    const float column_right = wsmod_larger((wsmod_smaller(right, 1.0f) * 0.5f + 0.5f) * map->picture_width, 0.0f);
    const float row_top = wsmod_larger((0.5f - wsmod_smaller(top, 1.0f) * 0.5f) * map->picture_height, 0.0f);
    const float row_bottom = wsmod_larger((0.5f - wsmod_larger(bottom, -1.0f) * 0.5f) * map->picture_height, 0.0f);
    uint32_t x0 = (uint32_t)column_left;
    uint32_t x1 = (uint32_t)column_right;
    uint32_t y0 = (uint32_t)row_top;
    uint32_t y1 = (uint32_t)row_bottom;
    x0 = x0 < width ? x0 : width - 1;
    x1 = x1 < width ? x1 : width - 1;
    y0 = y0 < height ? y0 : height - 1;
    y1 = y1 < height ? y1 : height - 1;
    uint32_t level = 0;
    while (level + 1 < map->levels && ((x1 >> level) - (x0 >> level) > 1 || (y1 >> level) - (y0 >> level) > 1)) {
        level++;
    }
    const uint32_t level_width = map->width[level];
    const float* cells = map->level[level];
    float farthest = 0.0f;
    for (uint32_t y = y0 >> level; y <= y1 >> level; y++) {
        for (uint32_t x = x0 >> level; x <= x1 >> level; x++) {
            const float value = cells[(size_t)y * level_width + x];
            if (value > farthest) {
                farthest = value;
            }
        }
    }
    const float hidden_beyond = farthest * (1.0f + HIDDEN_MARGIN_SHARE) + HIDDEN_MARGIN_METERS;
    return nearest > hidden_beyond ? WSMOD_OCCLUSION_HIDDEN : WSMOD_OCCLUSION_SEEN;
}

/// The smallest of four lanes.
///
/// @param lanes  The lanes.
/// @return The smallest.
static float smallest_lane(const __m128 lanes) {
    const __m128 pairs = _mm_min_ps(lanes, _mm_movehl_ps(lanes, lanes));
    return _mm_cvtss_f32(_mm_min_ss(pairs, _mm_shuffle_ps(pairs, pairs, 1)));
}

/// The largest of four lanes.
///
/// @param lanes  The lanes.
/// @return The largest.
static float largest_lane(const __m128 lanes) {
    const __m128 pairs = _mm_max_ps(lanes, _mm_movehl_ps(lanes, lanes));
    return _mm_cvtss_f32(_mm_max_ss(pairs, _mm_shuffle_ps(pairs, pairs, 1)));
}

/// Projects the eight corners four at a time (SSE): the min corner's clip position plus none, either, or both of the x
/// and y extents in the four lanes, without and then with the z extent; then judges the box.
WSModOcclusionResult wsmod_occlusion_map_test(const WSModOcclusionMap* map, const float min[3], const float max[3]) {
    if (map->levels == 0) {
        return WSMOD_OCCLUSION_SEEN;
    }
    const float (*matrix)[4] = map->view_projection.rows;
    const float extent_x = max[0] - min[0];
    const float extent_y = max[1] - min[1];
    const float extent_z = max[2] - min[2];
    // per clip component (x, y, w): the min corner's value, and what each axis's extent adds
    float base[4];
    float along_x[4];
    float along_y[4];
    float along_z[4];
    for (int j = 0; j < 4; j++) {
        base[j] = min[0] * matrix[0][j] + min[1] * matrix[1][j] + min[2] * matrix[2][j] + matrix[3][j];
        along_x[j] = extent_x * matrix[0][j];
        along_y[j] = extent_y * matrix[1][j];
        along_z[j] = extent_z * matrix[2][j];
    }
    // the four lanes: the min corner, +x, +y, +x+y
    const __m128 lane_x = _mm_setr_ps(0.0f, 1.0f, 0.0f, 1.0f);
    const __m128 lane_y = _mm_setr_ps(0.0f, 0.0f, 1.0f, 1.0f);
    const __m128 near_limit = _mm_set1_ps(NEAR_METERS);
    __m128 at_camera = _mm_setzero_ps();
    __m128 nearest = _mm_set1_ps(INFINITY);
    __m128 left = _mm_set1_ps(INFINITY);
    __m128 right = _mm_set1_ps(-INFINITY);
    __m128 bottom = _mm_set1_ps(INFINITY);
    __m128 top = _mm_set1_ps(-INFINITY);
    for (int far_z = 0; far_z < 2; far_z++) {
        __m128 clip[3];
        const int components[3] = {0, 1, 3}; // x, y, w
        for (int k = 0; k < 3; k++) {
            const int j = components[k];
            const float start = far_z ? base[j] + along_z[j] : base[j];
            clip[k] = _mm_add_ps(_mm_set1_ps(start), _mm_add_ps(_mm_mul_ps(lane_x, _mm_set1_ps(along_x[j])),
                                                                _mm_mul_ps(lane_y, _mm_set1_ps(along_y[j]))));
        }
        // not in front by NEAR_METERS (or not a number): at the camera
        at_camera = _mm_or_ps(at_camera, _mm_cmpngt_ps(clip[2], near_limit));
        const __m128 screen_x = _mm_div_ps(clip[0], clip[2]);
        const __m128 screen_y = _mm_div_ps(clip[1], clip[2]);
        nearest = _mm_min_ps(nearest, clip[2]);
        left = _mm_min_ps(left, screen_x);
        right = _mm_max_ps(right, screen_x);
        bottom = _mm_min_ps(bottom, screen_y);
        top = _mm_max_ps(top, screen_y);
    }
    if (_mm_movemask_ps(at_camera) != 0) {
        return WSMOD_OCCLUSION_NEAR;
    }
    return judge(map, smallest_lane(nearest), smallest_lane(left), largest_lane(right), smallest_lane(bottom),
                 largest_lane(top));
}
