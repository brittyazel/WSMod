// occlusion_map.c - building the map from a grid read back, and testing boxes against it (see occlusion_map.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "occlusion_map.h"

#include <float.h>
#include <xmmintrin.h>
#include <math.h>
#include <string.h>

/// A point or corner nearer the camera than this (metres) counts as at the camera: its projection is not trusted.
static constexpr float NEAR_METRES = 0.1f;
/// A box is hidden only if its nearest corner is farther than what hides it by this share of that distance...
static constexpr float HIDDEN_MARGIN_SHARE = 0.02f;
/// ...plus this many metres.
static constexpr float HIDDEN_MARGIN_METRES = 0.5f;
/// Two plane normals are the same if their dot product is at least this (about 2.5 degrees apart).
static constexpr double SAME_NORMAL = 0.999;
/// Two planes with the same normal are the same if their distances differ by at most this many metres...
static constexpr double SAME_DISTANCE_METRES = 0.5;
/// ...plus this share of the distance (the world's coordinates run to several thousand metres).
static constexpr double SAME_DISTANCE_SHARE = 0.001;
/// How far apart (in depth-buffer units) the depth scale may put a point it was not worked out from.
static constexpr double DEPTH_SCALE_TOLERANCE = 1e-4;

/// Row by column, in float.
void wsmod_occlusion_multiply(const WSModOcclusionMatrix* first, const WSModOcclusionMatrix* second,
                              WSModOcclusionMatrix* out) {
    for (int row = 0; row < 4; row++) {
        for (int column = 0; column < 4; column++) {
            float sum = 0.0f;
            for (int k = 0; k < 4; k++) {
                sum += first->m[row][k] * second->m[k][column];
            }
            out->m[row][column] = sum;
        }
    }
}

/// Swaps rows and columns.
void wsmod_occlusion_transpose(const WSModOcclusionMatrix* matrix, WSModOcclusionMatrix* out) {
    for (int row = 0; row < 4; row++) {
        for (int column = 0; column < 4; column++) {
            out->m[row][column] = matrix->m[column][row];
        }
    }
}

/// Inverts a matrix with cofactors, in double precision.
///
/// @param matrix  The matrix.
/// @param out     Receives the inverse, row by row (16 numbers).
/// @return False if it has none (or nearly none).
static bool invert_double(const WSModOcclusionMatrix* matrix, double out[16]) {
    double a[16];
    for (int i = 0; i < 16; i++) {
        a[i] = matrix->m[i / 4][i % 4];
    }
    double inverse[16];
    inverse[0] = a[5] * a[10] * a[15] - a[5] * a[11] * a[14] - a[9] * a[6] * a[15] + a[9] * a[7] * a[14] +
        a[13] * a[6] * a[11] - a[13] * a[7] * a[10];
    inverse[4] = -a[4] * a[10] * a[15] + a[4] * a[11] * a[14] + a[8] * a[6] * a[15] - a[8] * a[7] * a[14] -
        a[12] * a[6] * a[11] + a[12] * a[7] * a[10];
    inverse[8] = a[4] * a[9] * a[15] - a[4] * a[11] * a[13] - a[8] * a[5] * a[15] + a[8] * a[7] * a[13] +
        a[12] * a[5] * a[11] - a[12] * a[7] * a[9];
    inverse[12] = -a[4] * a[9] * a[14] + a[4] * a[10] * a[13] + a[8] * a[5] * a[14] - a[8] * a[6] * a[13] -
        a[12] * a[5] * a[10] + a[12] * a[6] * a[9];
    inverse[1] = -a[1] * a[10] * a[15] + a[1] * a[11] * a[14] + a[9] * a[2] * a[15] - a[9] * a[3] * a[14] -
        a[13] * a[2] * a[11] + a[13] * a[3] * a[10];
    inverse[5] = a[0] * a[10] * a[15] - a[0] * a[11] * a[14] - a[8] * a[2] * a[15] + a[8] * a[3] * a[14] +
        a[12] * a[2] * a[11] - a[12] * a[3] * a[10];
    inverse[9] = -a[0] * a[9] * a[15] + a[0] * a[11] * a[13] + a[8] * a[1] * a[15] - a[8] * a[3] * a[13] -
        a[12] * a[1] * a[11] + a[12] * a[3] * a[9];
    inverse[13] = a[0] * a[9] * a[14] - a[0] * a[10] * a[13] - a[8] * a[1] * a[14] + a[8] * a[2] * a[13] +
        a[12] * a[1] * a[10] - a[12] * a[2] * a[9];
    inverse[2] = a[1] * a[6] * a[15] - a[1] * a[7] * a[14] - a[5] * a[2] * a[15] + a[5] * a[3] * a[14] +
        a[13] * a[2] * a[7] - a[13] * a[3] * a[6];
    inverse[6] = -a[0] * a[6] * a[15] + a[0] * a[7] * a[14] + a[4] * a[2] * a[15] - a[4] * a[3] * a[14] -
        a[12] * a[2] * a[7] + a[12] * a[3] * a[6];
    inverse[10] = a[0] * a[5] * a[15] - a[0] * a[7] * a[13] - a[4] * a[1] * a[15] + a[4] * a[3] * a[13] +
        a[12] * a[1] * a[7] - a[12] * a[3] * a[5];
    inverse[14] = -a[0] * a[5] * a[14] + a[0] * a[6] * a[13] + a[4] * a[1] * a[14] - a[4] * a[2] * a[13] -
        a[12] * a[1] * a[6] + a[12] * a[2] * a[5];
    inverse[3] = -a[1] * a[6] * a[11] + a[1] * a[7] * a[10] + a[5] * a[2] * a[11] - a[5] * a[3] * a[10] -
        a[9] * a[2] * a[7] + a[9] * a[3] * a[6];
    inverse[7] = a[0] * a[6] * a[11] - a[0] * a[7] * a[10] - a[4] * a[2] * a[11] + a[4] * a[3] * a[10] +
        a[8] * a[2] * a[7] - a[8] * a[3] * a[6];
    inverse[11] = -a[0] * a[5] * a[11] + a[0] * a[7] * a[9] + a[4] * a[1] * a[11] - a[4] * a[3] * a[9] -
        a[8] * a[1] * a[7] + a[8] * a[3] * a[5];
    inverse[15] = a[0] * a[5] * a[10] - a[0] * a[6] * a[9] - a[4] * a[1] * a[10] + a[4] * a[2] * a[9] +
        a[8] * a[1] * a[6] - a[8] * a[2] * a[5];
    const double determinant = a[0] * inverse[0] + a[1] * inverse[4] + a[2] * inverse[8] + a[3] * inverse[12];
    if (!isfinite(determinant) || fabs(determinant) < 1e-30) {
        return false;
    }
    for (int i = 0; i < 16; i++) {
        out[i] = inverse[i] / determinant;
    }
    return true;
}

/// Inverts in double precision, then rounds to floats.
bool wsmod_occlusion_invert(const WSModOcclusionMatrix* matrix, WSModOcclusionMatrix* out) {
    double inverse[16];
    if (!invert_double(matrix, inverse)) {
        return false;
    }
    for (int i = 0; i < 16; i++) {
        out->m[i / 4][i % 4] = (float)inverse[i];
    }
    return true;
}

/// One of the matrix's columns: what a point's x, y, z or w comes from (point . column).
///
/// @param matrix  The matrix.
/// @param column  Which (0 x, 1 y, 2 z, 3 w).
/// @param out     Receives its four numbers.
static void column_of(const WSModOcclusionMatrix* matrix, const int column, double out[4]) {
    for (int row = 0; row < 4; row++) {
        out[row] = matrix->m[row][column];
    }
}

/// Scales a plane so that its normal is one long.
///
/// @param plane  The plane (normal, then distance), changed.
/// @return False if its normal is (nearly) nothing.
static bool normalise_plane(double plane[4]) {
    const double length = sqrt(plane[0] * plane[0] + plane[1] * plane[1] + plane[2] * plane[2]);
    if (!(length > 1e-12)) {
        return false;
    }
    for (int i = 0; i < 4; i++) {
        plane[i] /= length;
    }
    return true;
}

/// Whether two planes, each with a normal one long, are the same plane, facing either way.
///
/// @param a  One plane.
/// @param b  The other.
/// @return True if they are.
static bool same_plane(const double a[4], const double b[4]) {
    const double facing = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    if (fabs(facing) < SAME_NORMAL) {
        return false;
    }
    const double b_distance = facing > 0.0 ? b[3] : -b[3];
    return fabs(a[3] - b_distance) <= SAME_DISTANCE_METRES + SAME_DISTANCE_SHARE * fabs(a[3]);
}

/// Works out the six planes of the matrix's frustum and compares them with each of the game's.
uint32_t wsmod_occlusion_planes_matched(const WSModOcclusionMatrix* view_projection, const float planes[6][4]) {
    double x[4];
    double y[4];
    double z[4];
    double w[4];
    column_of(view_projection, 0, x);
    column_of(view_projection, 1, y);
    column_of(view_projection, 2, z);
    column_of(view_projection, 3, w);
    // inside: -w <= x <= w, -w <= y <= w, 0 <= z <= w
    double own[6][4];
    for (int i = 0; i < 4; i++) {
        own[0][i] = w[i] + x[i];
        own[1][i] = w[i] - x[i];
        own[2][i] = w[i] + y[i];
        own[3][i] = w[i] - y[i];
        own[4][i] = z[i];
        own[5][i] = w[i] - z[i];
    }
    bool usable[6];
    for (int i = 0; i < 6; i++) {
        usable[i] = normalise_plane(own[i]);
    }
    uint32_t matched = 0;
    for (int g = 0; g < 6; g++) {
        double game[4] = {planes[g][0], planes[g][1], planes[g][2], planes[g][3]};
        if (!normalise_plane(game)) {
            continue;
        }
        for (int i = 0; i < 6; i++) {
            if (usable[i] && same_plane(game, own[i])) {
                matched++;
                break;
            }
        }
    }
    return matched;
}

/// The depth-buffer value and the distance in front of the camera of a point.
///
/// @param view_projection  The camera.
/// @param point            The point (x, y, z).
/// @param depth            Receives z / w.
/// @return w: metres in front of the camera.
static double depth_of(const WSModOcclusionMatrix* view_projection, const double point[3], double* depth) {
    double z = view_projection->m[3][2];
    double w = view_projection->m[3][3];
    for (int i = 0; i < 3; i++) {
        z += point[i] * view_projection->m[i][2];
        w += point[i] * view_projection->m[i][3];
    }
    *depth = z / w;
    return w;
}

/// Takes two points straight ahead of the camera, 10 and 100 m out, solves depth = a + b / metres from them, and
/// checks it on two more: one 1,000 m ahead and one off to the side.
bool wsmod_occlusion_depth_scale(const WSModOcclusionMatrix* view_projection, WSModOcclusionDepthScale* out) {
    double ahead[4];
    column_of(view_projection, 3, ahead); // w grows fastest along its xyz
    const double length = sqrt(ahead[0] * ahead[0] + ahead[1] * ahead[1] + ahead[2] * ahead[2]);
    if (!(length > 1e-12)) {
        return false;
    }
    const double metres[3] = {10.0, 100.0, 1000.0};
    double depths[3];
    for (int i = 0; i < 3; i++) {
        const double along = (metres[i] - ahead[3]) / length;
        const double point[3] = {ahead[0] / length * along, ahead[1] / length * along, ahead[2] / length * along};
        const double w = depth_of(view_projection, point, &depths[i]);
        if (!(fabs(w - metres[i]) < 1e-3 * metres[i])) {
            return false;
        }
    }
    const double b = (depths[0] - depths[1]) / (1.0 / metres[0] - 1.0 / metres[1]);
    const double a = depths[0] - b / metres[0];
    if (!isfinite(a) || !isfinite(b) || fabs(b) < 1e-12) {
        return false;
    }
    if (fabs(a + b / metres[2] - depths[2]) > DEPTH_SCALE_TOLERANCE) {
        return false;
    }
    // off to the side: any direction across the view, 30 m over at 100 m out
    const double across_raw[3] = {ahead[1] - ahead[2], ahead[2] - ahead[0], ahead[0] - ahead[1]};
    const double across_length = sqrt(across_raw[0] * across_raw[0] + across_raw[1] * across_raw[1] +
        across_raw[2] * across_raw[2]);
    if (across_length > 1e-12) {
        const double along = (metres[1] - ahead[3]) / length;
        double point[3];
        for (int i = 0; i < 3; i++) {
            point[i] = ahead[i] / length * along + across_raw[i] / across_length * 30.0;
        }
        double depth = 0.0;
        const double w = depth_of(view_projection, point, &depth);
        if (!(w > 0.0) || fabs(a + b / w - depth) > DEPTH_SCALE_TOLERANCE) {
            return false;
        }
    }
    out->a = a;
    out->b = b;
    // the far plane: the farther of the two ends of the buffer's range (with an infinite far plane, one end is
    // infinitely far)
    const double at_zero = b / (0.0 - a);
    const double at_one = b / (1.0 - a);
    double far_metres = 0.0;
    if (at_zero > far_metres) {
        far_metres = at_zero;
    }
    if (at_one > far_metres) {
        far_metres = at_one;
    }
    out->far_metres = isfinite(far_metres) && far_metres < FLT_MAX ? (float)far_metres : FLT_MAX;
    return far_metres > 0.0;
}

/// Turns the depth back into metres with the scale's two numbers; -1 for the far plane (the sky) or nonsense.
float wsmod_occlusion_metres(const WSModOcclusionDepthScale* scale, const float depth) {
    const double metres = scale->b / ((double)depth - scale->a);
    if (!(metres > 0.0) || !isfinite(metres) || metres >= (double)scale->far_metres * 0.999) {
        return -1.0f;
    }
    return (float)metres;
}

/// Marks the map empty (no levels): it hides nothing.
void wsmod_occlusion_map_clear(WSModOcclusionMap* map) {
    map->levels = 0;
    map->cells_hit = 0;
}

/// Works out, once, how a cell of the grid goes to the new camera's clip space: the inverse of the old camera times
/// the new one, in double precision (going through the world in floats lost the points near the camera: world
/// coordinates run to thousands of metres and the near plane is 0.1 m, and with the camera standing still a third of
/// them landed in the wrong cell), and which depth values hold something.
bool wsmod_occlusion_map_begin(WSModOcclusionMap* map, const WSModOcclusionGrid* grid,
                               const WSModOcclusionMatrix* view_projection) {
    wsmod_occlusion_map_clear(map);
    map->grid = nullptr;
    const uint32_t width = grid->width;
    const uint32_t height = grid->height;
    if (width == 0 || height == 0 || width > WSMOD_OCCLUSION_MAX_WIDTH || height > WSMOD_OCCLUSION_MAX_HEIGHT) {
        return false;
    }
    // the picture ends in the last column and row
    if (!(grid->picture_width > (float)(width - 1) && grid->picture_width <= (float)width &&
          grid->picture_height > (float)(height - 1) && grid->picture_height <= (float)height)) {
        return false;
    }
    map->picture_width = grid->picture_width;
    map->picture_height = grid->picture_height;
    if (!invert_double(&grid->view_projection, map->inverse)) {
        return false;
    }
    for (int row = 0; row < 4; row++) {
        for (int column = 0; column < 4; column++) {
            double sum = 0.0;
            for (int k = 0; k < 4; k++) {
                sum += map->inverse[row * 4 + k] * view_projection->m[k][column];
            }
            map->to_clip[row][column] = sum;
        }
    }
    // which depths hold something: between the camera and the far plane (the sky). Distance grows with depth when b
    // is negative (depth 0 near, 1 far) and shrinks with it otherwise; this decides per cell without a division
    const double a = grid->scale.a;
    const double b = grid->scale.b;
    map->farther_is_larger = b < 0.0;
    const double sky_depth = a + b / ((double)grid->scale.far_metres * 0.999);
    map->lowest_depth = (float)(map->farther_is_larger ? -INFINITY : sky_depth);
    map->highest_depth = (float)(map->farther_is_larger ? sky_depth : INFINITY);
    map->camera_depth = (float)a; // where the distance would be 0 (or infinite): never a real depth
    map->view_projection = *view_projection;
    map->grid = grid;
    return true;
}

/// The middle of the part of a column (or row) that is in the picture, in cells from its left (or top): the last one
/// may reach past the picture's edge.
///
/// @param index    The column or row.
/// @param picture  The picture's width or height, in cells.
/// @return The middle.
static double middle_of(const uint32_t index, const double picture) {
    const double first = index;
    const double end = first + 1.0 < picture ? first + 1.0 : picture;
    return (first + end) * 0.5;
}

/// For each cell of the rows: its farthest point, put back into the world with the camera that drew it and taken to
/// the new camera's screen. Cells with the sky in them, or that land behind the camera or off the screen, land
/// nowhere.
void wsmod_occlusion_map_land_rows(WSModOcclusionMap* map, const uint32_t first, const uint32_t end) {
    const WSModOcclusionGrid* grid = map->grid;
    const uint32_t width = grid->width;
    const uint32_t height = grid->height;
    const double picture_width = grid->picture_width;
    const double picture_height = grid->picture_height;
    const double* inverse = map->inverse;
    const double (*to_clip)[4] = map->to_clip;
    const bool farther_is_larger = map->farther_is_larger;
    const float lowest = map->lowest_depth;
    const float highest = map->highest_depth;
    const float camera_depth = map->camera_depth;
    for (uint32_t row = first; row < end && row < height; row++) {
        const double ndc_y = 1.0 - middle_of(row, picture_height) / picture_height * 2.0;
        // the parts of the sums that are the same along the row
        double row_clip[4];
        for (int i = 0; i < 4; i++) {
            row_clip[i] = ndc_y * to_clip[1][i] + to_clip[3][i];
        }
        const double row_w = ndc_y * inverse[7] + inverse[15];
        const float* pair = grid->cells + (size_t)row * width * 2;
        WSModOcclusionLanded* landed = map->landed + (size_t)row * width;
        for (uint32_t column = 0; column < width; column++, pair += 2) {
            landed[column].cell = UINT32_MAX;
            const float near_end = pair[0];
            const float far_end = pair[1];
            // the sky or something unreadable anywhere in the cell: it hides nothing
            if (!(near_end > lowest && near_end < highest && far_end > lowest && far_end < highest)) {
                continue;
            }
            if (farther_is_larger ? far_end >= camera_depth : near_end <= camera_depth) {
                continue;
            }
            // the cell's farthest point
            const double depth = farther_is_larger ? far_end : near_end;
            const double ndc_x = middle_of(column, picture_width) / picture_width * 2.0 - 1.0;
            // [ndc_x ndc_y depth 1] * inverse gives the world point times its w; the same times to_clip, its clip
            // position times that w
            const double world_w = ndc_x * inverse[3] + depth * inverse[11] + row_w;
            const double clip_x = ndc_x * to_clip[0][0] + depth * to_clip[2][0] + row_clip[0];
            const double clip_y = ndc_x * to_clip[0][1] + depth * to_clip[2][1] + row_clip[1];
            const double clip_h = ndc_x * to_clip[0][3] + depth * to_clip[2][3] + row_clip[3];
            const double clip_w = clip_h / world_w;
            if (!(clip_w > NEAR_METRES)) {
                continue;
            }
            const double per_h = 1.0 / clip_h;
            const double screen_x = (clip_x * per_h * 0.5 + 0.5) * picture_width;
            const double screen_y = (0.5 - clip_y * per_h * 0.5) * picture_height;
            if (!(screen_x >= 0.0 && screen_x < picture_width && screen_y >= 0.0 && screen_y < picture_height)) {
                continue;
            }
            landed[column].cell = (uint32_t)screen_y * width + (uint32_t)screen_x;
            landed[column].metres = (float)clip_w;
        }
    }
}

/// Puts the landed cells on the map's first level (each map cell keeping the farthest that landed in it, NAN where
/// nothing did).
///
/// @param map     The map, every row landed.
/// @param out     Receives the cells: width * height.
/// @return How many map cells something landed in.
static uint32_t place_landed(const WSModOcclusionMap* map, float* out) {
    const size_t cells = (size_t)map->grid->width * map->grid->height;
    for (size_t i = 0; i < cells; i++) {
        out[i] = NAN;
    }
    uint32_t hit = 0;
    for (size_t i = 0; i < cells; i++) {
        const WSModOcclusionLanded* landed = &map->landed[i];
        if (landed->cell == UINT32_MAX) {
            continue;
        }
        float* cell = &out[landed->cell];
        if (isnan(*cell)) {
            *cell = landed->metres;
            hit++;
        }
        else if (landed->metres > *cell) {
            *cell = landed->metres;
        }
    }
    return hit;
}

/// Fills the first level: each cell the farthest of the 3x3 cells around it in `landed` (cells off the grid are left
/// out), INFINITY if any of them had nothing land in it. In two passes, across then down; `landed` is changed.
///
/// @param landed  What place_landed made: across the rows on the way, so it is changed.
/// @param width   Its width.
/// @param height  Its height.
/// @param out     Receives the level.
static void spread_farthest(float* landed, const uint32_t width, const uint32_t height, float* out) {
    const size_t cells = (size_t)width * height;
    for (size_t i = 0; i < cells; i++) {
        if (isnan(landed[i])) {
            landed[i] = INFINITY; // nothing landed: open, and everything beside it too
        }
    }
    // across: each cell the farthest of itself and its left and right neighbours, into out
    for (uint32_t row = 0; row < height; row++) {
        const float* in = landed + (size_t)row * width;
        float* across = out + (size_t)row * width;
        for (uint32_t column = 0; column < width; column++) {
            float farthest = in[column];
            if (column > 0 && in[column - 1] > farthest) {
                farthest = in[column - 1];
            }
            if (column + 1 < width && in[column + 1] > farthest) {
                farthest = in[column + 1];
            }
            across[column] = farthest;
        }
    }
    // down: the farthest of the cell above, itself and the one below, from out back into landed, then copied out
    for (uint32_t row = 0; row < height; row++) {
        const float* middle = out + (size_t)row * width;
        const float* above = row > 0 ? middle - width : middle;
        const float* below = row + 1 < height ? middle + width : middle;
        float* down = landed + (size_t)row * width;
        for (uint32_t column = 0; column < width; column++) {
            float farthest = middle[column];
            if (above[column] > farthest) {
                farthest = above[column];
            }
            if (below[column] > farthest) {
                farthest = below[column];
            }
            down[column] = farthest;
        }
    }
    memcpy(out, landed, cells * sizeof *out);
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
        for (uint32_t column = 0; column < width; column++) {
            float farthest = 0.0f;
            for (uint32_t y = row * 2; y < row * 2 + 2 && y < from_height; y++) {
                for (uint32_t x = column * 2; x < column * 2 + 2 && x < from_width; x++) {
                    const float value = from[(size_t)y * from_width + x];
                    if (value > farthest) {
                        farthest = value;
                    }
                }
            }
            out[(size_t)row * width + column] = farthest;
        }
    }
}

/// Places the landed cells, spreads each cell's farthest over its neighbours, then makes the smaller levels.
void wsmod_occlusion_map_finish(WSModOcclusionMap* map) {
    if (!map->grid) {
        return;
    }
    const uint32_t width = map->grid->width;
    const uint32_t height = map->grid->height;
    // the levels from the start of storage; the placed points after the largest the levels can take
    const size_t first_cells = (size_t)width * height;
    float* placed = map->storage + sizeof map->storage / sizeof map->storage[0] - first_cells;
    map->cells_hit = place_landed(map, placed);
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
    map->grid = nullptr;
}

/// Begins, lands every row, and finishes, on the calling thread.
bool wsmod_occlusion_map_build(WSModOcclusionMap* map, const WSModOcclusionGrid* grid,
                               const WSModOcclusionMatrix* view_projection) {
    if (!wsmod_occlusion_map_begin(map, grid, view_projection)) {
        return false;
    }
    wsmod_occlusion_map_land_rows(map, 0, grid->height);
    wsmod_occlusion_map_finish(map);
    return true;
}

/// The second half of a box's test, shared by the fast test and the explained one: finds the cells the box's screen
/// extent covers in the first level, climbs levels until it covers at most 2x2, and compares its nearest corner with
/// the farthest of those cells.
///
/// @param map      The map (with levels).
/// @param nearest  The box's nearest corner's distance in front of the camera (every corner is in front).
/// @param left     Its extent on the screen (-1..1 where on it): the smallest x...
/// @param right    ...the largest x...
/// @param bottom   ...the smallest y...
/// @param top      ...and the largest y.
/// @param out      Receives the reasons, or nullptr.
/// @return What was found.
static WSModOcclusionResult judge(const WSModOcclusionMap* map, const float nearest, const float left,
                                  const float right, const float bottom, const float top,
                                  WSModOcclusionExplained* out) {
    if (right < -1.0f || left > 1.0f || top < -1.0f || bottom > 1.0f) {
        return WSMOD_OCCLUSION_OFF_SCREEN;
    }
    const uint32_t width = map->width[0];
    const uint32_t height = map->height[0];
    const float column_left = fmaxf(0.0f, (fmaxf(left, -1.0f) * 0.5f + 0.5f) * map->picture_width);
    const float column_right = fmaxf(0.0f, (fminf(right, 1.0f) * 0.5f + 0.5f) * map->picture_width);
    const float row_top = fmaxf(0.0f, (0.5f - fminf(top, 1.0f) * 0.5f) * map->picture_height);
    const float row_bottom = fmaxf(0.0f, (0.5f - fmaxf(bottom, -1.0f) * 0.5f) * map->picture_height);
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
    if (out) {
        out->farthest_in_front = farthest;
        out->level = level;
        out->cells[0] = x0 >> level;
        out->cells[1] = x1 >> level;
        out->cells[2] = y0 >> level;
        out->cells[3] = y1 >> level;
    }
    const float hidden_beyond = farthest * (1.0f + HIDDEN_MARGIN_SHARE) + HIDDEN_MARGIN_METRES;
    return nearest > hidden_beyond ? WSMOD_OCCLUSION_HIDDEN : WSMOD_OCCLUSION_SEEN;
}

/// Projects the eight corners one by one, the plain way (the reference the fast test is checked against), then
/// judges the box.
void wsmod_occlusion_map_explain(const WSModOcclusionMap* map, const float min[3], const float max[3],
                                 WSModOcclusionExplained* out) {
    memset(out, 0, sizeof *out);
    out->result = WSMOD_OCCLUSION_SEEN;
    if (map->levels == 0) {
        return;
    }
    const float (*m)[4] = map->view_projection.m;
    float nearest = INFINITY;
    float left = INFINITY;
    float right = -INFINITY;
    float bottom = INFINITY;
    float top = -INFINITY;
    for (int corner = 0; corner < 8; corner++) {
        const float x = (corner & 1) ? max[0] : min[0];
        const float y = (corner & 2) ? max[1] : min[1];
        const float z = (corner & 4) ? max[2] : min[2];
        const float clip_w = x * m[0][3] + y * m[1][3] + z * m[2][3] + m[3][3];
        if (!(clip_w > NEAR_METRES)) {
            out->result = WSMOD_OCCLUSION_NEAR;
            out->nearest = clip_w;
            return;
        }
        const float screen_x = (x * m[0][0] + y * m[1][0] + z * m[2][0] + m[3][0]) / clip_w;
        const float screen_y = (x * m[0][1] + y * m[1][1] + z * m[2][1] + m[3][1]) / clip_w;
        nearest = fminf(nearest, clip_w);
        left = fminf(left, screen_x);
        right = fmaxf(right, screen_x);
        bottom = fminf(bottom, screen_y);
        top = fmaxf(top, screen_y);
    }
    out->nearest = nearest;
    out->screen[0] = left;
    out->screen[1] = right;
    out->screen[2] = bottom;
    out->screen[3] = top;
    out->result = judge(map, nearest, left, right, bottom, top, out);
}

/// The smallest of four lanes.
///
/// @param v  The lanes.
/// @return The smallest.
static float smallest_lane(const __m128 v) {
    const __m128 pairs = _mm_min_ps(v, _mm_movehl_ps(v, v));
    return _mm_cvtss_f32(_mm_min_ss(pairs, _mm_shuffle_ps(pairs, pairs, 1)));
}

/// The largest of four lanes.
///
/// @param v  The lanes.
/// @return The largest.
static float largest_lane(const __m128 v) {
    const __m128 pairs = _mm_max_ps(v, _mm_movehl_ps(v, v));
    return _mm_cvtss_f32(_mm_max_ss(pairs, _mm_shuffle_ps(pairs, pairs, 1)));
}

/// Projects the eight corners four at a time (SSE): the min corner's clip position plus none, either or both of the x
/// and y extents in the four lanes, without and then with the z extent; then judges the box as the explained test
/// does.
WSModOcclusionResult wsmod_occlusion_map_test(const WSModOcclusionMap* map, const float min[3], const float max[3]) {
    if (map->levels == 0) {
        return WSMOD_OCCLUSION_SEEN;
    }
    const float (*m)[4] = map->view_projection.m;
    const float extent_x = max[0] - min[0];
    const float extent_y = max[1] - min[1];
    const float extent_z = max[2] - min[2];
    // per clip component (x, y, w): the min corner's value, and what each axis's extent adds
    float base[4];
    float along_x[4];
    float along_y[4];
    float along_z[4];
    for (int j = 0; j < 4; j++) {
        base[j] = min[0] * m[0][j] + min[1] * m[1][j] + min[2] * m[2][j] + m[3][j];
        along_x[j] = extent_x * m[0][j];
        along_y[j] = extent_y * m[1][j];
        along_z[j] = extent_z * m[2][j];
    }
    // the four lanes: the min corner, +x, +y, +x+y
    const __m128 lane_x = _mm_setr_ps(0.0f, 1.0f, 0.0f, 1.0f);
    const __m128 lane_y = _mm_setr_ps(0.0f, 0.0f, 1.0f, 1.0f);
    const __m128 near_limit = _mm_set1_ps(NEAR_METRES);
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
        // not in front by NEAR_METRES (or not a number): at the camera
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
                 largest_lane(top), nullptr);
}
