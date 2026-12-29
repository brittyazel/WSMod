// test_occlusion_map.c - host unit tests of `occlusion_cull`'s `occlusion_map`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/occlusion_cull/occlusion_map.h"

#include <math.h>
#include <string.h>

// the game's own: 0.1 m and 3,072 m
static constexpr float NEAR_PLANE = 0.1f;
static constexpr float FAR_PLANE = 3072.0f;
static constexpr uint32_t GRID_WIDTH = 64;
static constexpr uint32_t GRID_HEIGHT = 32;

static WSModOcclusionMap g_map;
static float g_cells[GRID_WIDTH * GRID_HEIGHT * 2];

/// A camera at `eye` looking along +z (the world's y up), as Direct3D's LookAtLH makes it.
///
/// @param eye  Where the camera is.
/// @param out  Receives the view matrix.
static void view_from(const float eye[3], WSModOcclusionMatrix* out) {
    memset(out, 0, sizeof *out);
    out->rows[0][0] = 1.0f;
    out->rows[1][1] = 1.0f;
    out->rows[2][2] = 1.0f;
    out->rows[3][0] = -eye[0];
    out->rows[3][1] = -eye[1];
    out->rows[3][2] = -eye[2];
    out->rows[3][3] = 1.0f;
}

/// A perspective projection as Direct3D's PerspectiveFovLH makes it (90 degrees up and down, 2:1 wide), or with its
/// depth the other way around (1 near, 0 far).
///
/// @param reversed  True for the reversed depth.
/// @param out       Receives the matrix.
static void projection(const bool reversed, WSModOcclusionMatrix* out) {
    memset(out, 0, sizeof *out);
    out->rows[0][0] = 0.5f;
    out->rows[1][1] = 1.0f;
    if (reversed) {
        out->rows[2][2] = NEAR_PLANE / (NEAR_PLANE - FAR_PLANE);
        out->rows[3][2] = -FAR_PLANE * NEAR_PLANE / (NEAR_PLANE - FAR_PLANE);
    }
    else {
        out->rows[2][2] = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
        out->rows[3][2] = -NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
    }
    out->rows[2][3] = 1.0f;
}

/// A point taken through `first`, then `second`.
///
/// @param first   The first matrix.
/// @param second  The second.
/// @param out     Receives first * second.
static void multiply(const WSModOcclusionMatrix* first, const WSModOcclusionMatrix* second,
                     WSModOcclusionMatrix* out) {
    for (int row = 0; row < 4; row++) {
        for (int column = 0; column < 4; column++) {
            float sum = 0.0f;
            for (int k = 0; k < 4; k++) {
                sum += first->rows[row][k] * second->rows[k][column];
            }
            out->rows[row][column] = sum;
        }
    }
}

/// The camera at `eye`, its view times projection.
///
/// @param eye       Where the camera is.
/// @param reversed  Depth the other way around.
/// @param out       Receives the matrix.
static void camera_at(const float eye[3], const bool reversed, WSModOcclusionMatrix* out) {
    WSModOcclusionMatrix view;
    WSModOcclusionMatrix project;
    view_from(eye, &view);
    projection(reversed, &project);
    multiply(&view, &project, out);
}

/// The depth-buffer value of a point `meters` in front of the camera.
///
/// @param reversed  Depth the other way around.
/// @param meters    The distance.
/// @return The value.
static float depth_at(const bool reversed, const float meters) {
    WSModOcclusionMatrix project;
    projection(reversed, &project);
    return (meters * project.rows[2][2] + project.rows[3][2]) / meters;
}

/// A grid seen from `eye`: a wall `meters` ahead over the columns from `first_column` on, the sky elsewhere.
///
/// @param eye           Where the camera that drew it is.
/// @param reversed      Depth the other way around.
/// @param meters        How far ahead the wall is.
/// @param first_column  The first column it covers.
/// @param out           Receives the grid (pointing at g_cells).
/// @return False if the camera's matrices are unusable.
static bool wall_grid(const float eye[3], const bool reversed, const float meters, const uint32_t first_column,
                      WSModOcclusionGrid* out) {
    const float sky = reversed ? 0.0f : 1.0f;
    const float wall = depth_at(reversed, meters);
    for (uint32_t row = 0; row < GRID_HEIGHT; row++) {
        for (uint32_t column = 0; column < GRID_WIDTH; column++) {
            float* pair = &g_cells[(row * GRID_WIDTH + column) * 2];
            const float value = column >= first_column ? wall : sky;
            pair[0] = value;
            pair[1] = value;
        }
    }
    out->cells = g_cells;
    out->width = GRID_WIDTH;
    out->height = GRID_HEIGHT;
    out->picture_width = (float)GRID_WIDTH;
    out->picture_height = (float)GRID_HEIGHT;
    camera_at(eye, reversed, &out->view_projection);
    return wsmod_occlusion_depth_scale(&out->view_projection, &out->scale);
}

/// A camera turned about the world's y.
///
/// @param eye  Where the camera is.
/// @param yaw  How far it is turned, in radians.
/// @param out  Receives its view times projection.
static void turned_camera(const float eye[3], const float yaw, WSModOcclusionMatrix* out) {
    const float right[3] = {cosf(yaw), 0.0f, -sinf(yaw)};
    const float ahead[3] = {sinf(yaw), 0.0f, cosf(yaw)};
    WSModOcclusionMatrix view;
    view_from(eye, &view);
    view.rows[3][0] = 0.0f;
    view.rows[3][2] = 0.0f;
    for (int axis = 0; axis < 3; axis++) {
        view.rows[axis][0] = right[axis];
        view.rows[axis][2] = ahead[axis];
        view.rows[3][0] -= eye[axis] * right[axis];
        view.rows[3][2] -= eye[axis] * ahead[axis];
    }
    WSModOcclusionMatrix project;
    projection(false, &project);
    multiply(&view, &project, out);
}

/// Turns a depth-buffer value back into meters by a scale.
///
/// @param scale  The scale.
/// @param depth  The value.
/// @return The meters.
static float meters_of(const WSModOcclusionDepthScale* scale, const float depth) {
    return (float)(scale->per_meter / ((double)depth - scale->at_infinity));
}

/// The depth scale turns depth-buffer values back into meters, either way around.
static void test_depth_scale() {
    const float eye[3] = {10.0f, 5.0f, 40.0f};
    for (int reversed = 0; reversed < 2; reversed++) {
        WSModOcclusionMatrix camera;
        camera_at(eye, reversed, &camera);
        WSModOcclusionDepthScale scale;
        CHECK(wsmod_occlusion_depth_scale(&camera, &scale));
        CHECK(near(meters_of(&scale, depth_at(reversed, 50.0f)), 50.0f, 0.05f));
        CHECK(near(meters_of(&scale, depth_at(reversed, 3.0f)), 3.0f, 0.01f));
        CHECK(near(scale.far_meters, FAR_PLANE, 1.0f));
    }
    // turned, and far from the origin, where floats hold the camera's place to half a millimeter: still within 1%
    const float far_eye[3] = {4095.07f, -796.19f, -2386.05f};
    WSModOcclusionMatrix turned;
    turned_camera(far_eye, 0.7f, &turned);
    WSModOcclusionDepthScale scale;
    CHECK(wsmod_occlusion_depth_scale(&turned, &scale));
    CHECK(near(meters_of(&scale, depth_at(false, 50.0f)), 50.0f, 0.5f));
    WSModOcclusionMatrix skewed = turned; // depth that changes to the side is no perspective's
    skewed.rows[1][2] += 0.01f;
    CHECK(!wsmod_occlusion_depth_scale(&skewed, &scale));
    WSModOcclusionMatrix view; // nor has a view without a projection a scale
    view_from(eye, &view);
    CHECK(!wsmod_occlusion_depth_scale(&view, &scale));
    turned.rows[3][2] = NAN;
    CHECK(!wsmod_occlusion_depth_scale(&turned, &scale));
}

/// Tests a box `size` across, centered `ahead` meters in front of `eye` and `across` to the right.
///
/// @param eye     Where the camera is.
/// @param across  How far to the right of the camera's center line.
/// @param ahead   How far in front.
/// @param size    The box's width, height, and depth.
/// @return What the map says.
static WSModOcclusionResult box(const float eye[3], const float across, const float ahead, const float size) {
    const float min[3] = {eye[0] + across - size / 2, eye[1] - size / 2, eye[2] + ahead - size / 2};
    const float max[3] = {eye[0] + across + size / 2, eye[1] + size / 2, eye[2] + ahead + size / 2};
    return wsmod_occlusion_map_test(&g_map, min, max);
}

/// A wall over the whole screen hides what is behind it, not what is in front; a box at the camera, or off the
/// screen, is never hidden; the same with depth the other way around.
static void test_wall() {
    const float eye[3] = {500.0f, 30.0f, -200.0f};
    for (int reversed = 0; reversed < 2; reversed++) {
        WSModOcclusionGrid grid;
        CHECK(wall_grid(eye, reversed, 20.0f, 0, &grid));
        CHECK(wsmod_occlusion_map_build(&g_map, &grid, &grid.view_projection));
        CHECK(g_map.levels > 1);
        CHECK(g_map.cells_hit == GRID_WIDTH * GRID_HEIGHT);
        CHECK(box(eye, 0.0f, 50.0f, 4.0f) == WSMOD_OCCLUSION_HIDDEN);
        CHECK(box(eye, 0.0f, 60.0f, 30.0f) == WSMOD_OCCLUSION_HIDDEN); // large: checked on a smaller level
        CHECK(box(eye, 0.0f, 10.0f, 4.0f) == WSMOD_OCCLUSION_SEEN);
        CHECK(box(eye, 0.0f, 21.0f, 4.0f) == WSMOD_OCCLUSION_SEEN); // reaches in front of the wall
        CHECK(box(eye, 0.0f, 0.0f, 4.0f) == WSMOD_OCCLUSION_NEAR);
        CHECK(box(eye, 500.0f, 50.0f, 4.0f) == WSMOD_OCCLUSION_OFF_SCREEN);
    }
}

/// A wall over the right half only hides what is behind that half; a box behind both halves is seen.
static void test_half_wall() {
    const float eye[3] = {0.0f, 0.0f, 0.0f};
    WSModOcclusionGrid grid;
    CHECK(wall_grid(eye, false, 20.0f, GRID_WIDTH / 2, &grid));
    CHECK(wsmod_occlusion_map_build(&g_map, &grid, &grid.view_projection));
    CHECK(g_map.cells_hit == GRID_WIDTH * GRID_HEIGHT / 2);
    // the screen is 2:1 with 90 degrees up and down: at 100 m it spans x -200..200, the right half 0..200
    CHECK(box(eye, 100.0f, 100.0f, 4.0f) == WSMOD_OCCLUSION_HIDDEN);
    CHECK(box(eye, -100.0f, 100.0f, 4.0f) == WSMOD_OCCLUSION_SEEN);
    CHECK(box(eye, 0.0f, 100.0f, 10.0f) == WSMOD_OCCLUSION_SEEN); // over the edge
}

/// The wall's grid, used for a camera that has moved: past the wall nothing is hidden; turned away, the holes left
/// hide nothing; moved sideways a little, it still hides what is behind it.
static void test_moved_camera() {
    const float eye[3] = {0.0f, 0.0f, 0.0f};
    WSModOcclusionGrid grid;
    CHECK(wall_grid(eye, false, 20.0f, 0, &grid));
    const float past[3] = {0.0f, 0.0f, 30.0f};
    WSModOcclusionMatrix camera;
    camera_at(past, false, &camera);
    CHECK(wsmod_occlusion_map_build(&g_map, &grid, &camera));
    CHECK(g_map.cells_hit == 0);
    CHECK(box(past, 0.0f, 50.0f, 4.0f) == WSMOD_OCCLUSION_SEEN);
    const float aside[3] = {2.0f, 0.0f, 0.0f};
    camera_at(aside, false, &camera);
    CHECK(wsmod_occlusion_map_build(&g_map, &grid, &camera));
    CHECK(box(aside, 0.0f, 50.0f, 4.0f) == WSMOD_OCCLUSION_HIDDEN);
    // far to the side: the right of the screen sees past the wall's old right edge, and hides nothing there
    const float far_aside[3] = {30.0f, 0.0f, 0.0f};
    camera_at(far_aside, false, &camera);
    CHECK(wsmod_occlusion_map_build(&g_map, &grid, &camera));
    CHECK(box(far_aside, 150.0f, 100.0f, 4.0f) == WSMOD_OCCLUSION_SEEN);
}

/// Far from the world's origin, with the game's near plane, a wall 1.5 m ahead lands in every cell for the camera
/// that drew it, and hides what is behind it. (In floats a third of the points landed in the wrong cell, and the
/// holes they left opened most of the map.)
static void test_far_from_origin() {
    const float eye[3] = {4095.07f, -796.19f, -2386.05f};
    WSModOcclusionGrid grid;
    CHECK(wall_grid(eye, false, 1.5f, 0, &grid));
    CHECK(wsmod_occlusion_map_build(&g_map, &grid, &grid.view_projection));
    CHECK(g_map.cells_hit == GRID_WIDTH * GRID_HEIGHT);
    uint32_t open = 0;
    for (uint32_t i = 0; i < GRID_WIDTH * GRID_HEIGHT; i++) {
        open += isfinite(g_map.level[0][i]) ? 0 : 1;
    }
    CHECK(open == 0);
    CHECK(box(eye, 0.0f, 50.0f, 4.0f) == WSMOD_OCCLUSION_HIDDEN);
    CHECK(box(eye, 0.0f, 1.0f, 0.5f) == WSMOD_OCCLUSION_SEEN);
}

/// A small, fixed pseudo-random number generator, so the test sees the same boxes every run.
///
/// @param state  Its state, updated.
/// @return A number from 0 to 1.
static float random_share(uint32_t* state) {
    *state = *state * 1664525u + 1013904223u;
    return (float)(*state >> 8) / 16777216.0f;
}

/// What the map should say of a box, worked out the plain way: each corner by itself, and every cell of the first level
/// that the box covers. The levels only save time: they may call a hidden box seen, as they look at more cells.
///
/// @param map  The map.
/// @param min  The box's smallest corner.
/// @param max  Its largest corner.
/// @return The answer.
static WSModOcclusionResult plain_answer(const WSModOcclusionMap* map, const float min[3], const float max[3]) {
    const float (*matrix)[4] = map->view_projection.rows;
    float nearest = INFINITY;
    float left = INFINITY;
    float right = -INFINITY;
    float bottom = INFINITY;
    float top = -INFINITY;
    for (int corner = 0; corner < 8; corner++) {
        const float x = (corner & 1) ? max[0] : min[0];
        const float y = (corner & 2) ? max[1] : min[1];
        const float z = (corner & 4) ? max[2] : min[2];
        const float w = x * matrix[0][3] + y * matrix[1][3] + z * matrix[2][3] + matrix[3][3];
        if (!(w > 0.1f)) {
            return WSMOD_OCCLUSION_NEAR;
        }
        const float screen_x = (x * matrix[0][0] + y * matrix[1][0] + z * matrix[2][0] + matrix[3][0]) / w;
        const float screen_y = (x * matrix[0][1] + y * matrix[1][1] + z * matrix[2][1] + matrix[3][1]) / w;
        nearest = fminf(nearest, w);
        left = fminf(left, screen_x);
        right = fmaxf(right, screen_x);
        bottom = fminf(bottom, screen_y);
        top = fmaxf(top, screen_y);
    }
    if (right < -1.0f || left > 1.0f || top < -1.0f || bottom > 1.0f) {
        return WSMOD_OCCLUSION_OFF_SCREEN;
    }
    float farthest = 0.0f;
    for (uint32_t row = 0; row < map->height[0]; row++) {
        const float cell_top = 1.0f - (float)row / map->picture_height * 2.0f;
        const float cell_bottom = 1.0f - (float)(row + 1) / map->picture_height * 2.0f;
        if (!(cell_top > bottom && cell_bottom <= top)) {
            continue;
        }
        for (uint32_t column = 0; column < map->width[0]; column++) {
            const float cell_left = (float)column / map->picture_width * 2.0f - 1.0f;
            const float cell_right = (float)(column + 1) / map->picture_width * 2.0f - 1.0f;
            if (cell_right > left && cell_left <= right) {
                farthest = fmaxf(farthest, map->level[0][row * map->width[0] + column]);
            }
        }
    }
    return nearest > farthest * 1.02f + 0.5f ? WSMOD_OCCLUSION_HIDDEN : WSMOD_OCCLUSION_SEEN;
}

/// The fast test (four corners at a time) never hides a box the plain one does not, and else differs only in calling
/// some hidden ones seen (it looks at more cells than they cover), over 20,000 boxes of all sizes all
/// around a camera far from the origin (in front, behind, across the camera, off the screen) against a map of walls
/// at every distance.
static void test_fast_matches_plain() {
    const float eye[3] = {4095.07f, -796.19f, -2386.05f};
    WSModOcclusionGrid grid;
    CHECK(wall_grid(eye, false, 20.0f, 0, &grid));
    uint32_t state = 12345;
    for (uint32_t i = 0; i < GRID_WIDTH * GRID_HEIGHT; i++) {
        const float depth = depth_at(false, 2.0f + 300.0f * random_share(&state));
        g_cells[i * 2] = depth;
        g_cells[i * 2 + 1] = depth;
    }
    CHECK(wsmod_occlusion_map_build(&g_map, &grid, &grid.view_projection));
    uint32_t results[4] = {0, 0, 0, 0};
    uint32_t differing = 0;
    uint32_t missed = 0;
    for (int i = 0; i < 20000; i++) {
        float min[3];
        float max[3];
        for (int k = 0; k < 3; k++) {
            const float center = eye[k] + (random_share(&state) - 0.5f) * 600.0f;
            const float half = 0.1f + random_share(&state) * (random_share(&state) < 0.1f ? 80.0f : 8.0f);
            min[k] = center - half;
            max[k] = center + half;
        }
        const WSModOcclusionResult plain = plain_answer(&g_map, min, max);
        const WSModOcclusionResult fast = wsmod_occlusion_map_test(&g_map, min, max);
        const bool careful = plain == WSMOD_OCCLUSION_HIDDEN && fast == WSMOD_OCCLUSION_SEEN;
        missed += careful ? 1 : 0;
        differing += fast != plain && !careful ? 1 : 0;
        results[plain]++;
    }
    CHECK(differing == 0);
    CHECK(missed * 8 < results[WSMOD_OCCLUSION_HIDDEN]);
    // every kind of answer was met
    CHECK(results[WSMOD_OCCLUSION_SEEN] > 100 && results[WSMOD_OCCLUSION_HIDDEN] > 100 &&
        results[WSMOD_OCCLUSION_NEAR] > 100 && results[WSMOD_OCCLUSION_OFF_SCREEN] > 100);
    if (differing != 0) {
        printf("fast and plain differ on %u boxes\n", differing);
    }
}

/// A camera at the origin turned by `yaw` about the world's y, for a picture of 3440x1440.
///
/// @param yaw  The angle, in radians.
/// @param out  Receives its view times projection.
static void wide_camera(const float yaw, WSModOcclusionMatrix* out) {
    const float origin[3] = {0.0f, 0.0f, 0.0f};
    WSModOcclusionMatrix view;
    view_from(origin, &view);
    view.rows[0][0] = cosf(yaw);
    view.rows[2][0] = -sinf(yaw);
    view.rows[0][2] = sinf(yaw);
    view.rows[2][2] = cosf(yaw);
    WSModOcclusionMatrix project;
    projection(false, &project);
    project.rows[1][1] = 1.5f;
    project.rows[0][0] = 1.5f * 1440.0f / 3440.0f;
    multiply(&view, &project, out);
}

/// At 3440x1440 the grid's 192 columns of 18 pixels reach 16 pixels past the picture. A small thing seen through a gap
/// in a wall, anywhere on the right of the screen and with the camera turning a little either way, is never hidden; and
/// the wall still hides what is behind it right up to the picture's edge.
static void test_partial_cells() {
    static float cells[192 * 80 * 2];
    constexpr uint32_t CELL = 18;
    constexpr uint32_t PICTURE = 3440;
    constexpr uint32_t GAP = 6; // pixels
    WSModOcclusionGrid grid = {
            .cells = cells, .width = 192, .height = 80, .picture_width = (float)PICTURE / CELL, .picture_height = 80.0f,
        };
    wide_camera(0.0f, &grid.view_projection);
    CHECK(wsmod_occlusion_depth_scale(&grid.view_projection, &grid.scale));
    const float wall = (float)(grid.scale.at_infinity + grid.scale.per_meter / 5.0);
    const float beyond = (float)(grid.scale.at_infinity + grid.scale.per_meter / 100.0);
    uint32_t hidden = 0;
    uint32_t wall_open = 0;
    for (uint32_t gap = PICTURE * 3 / 4; gap < PICTURE - 60; gap += 7) {
        for (uint32_t i = 0; i < grid.width * grid.height; i++) {
            const uint32_t left = i % grid.width * CELL;
            const uint32_t right = left + CELL < PICTURE ? left + CELL : PICTURE;
            cells[i * 2] = left < gap || right > gap + GAP ? wall : beyond;
            cells[i * 2 + 1] = left < gap + GAP && right > gap ? beyond : wall;
        }
        // 50 m away in the middle of the gap, and 4 cells left of it behind the wall
        const float meters_per_pixel = 2.0f * 50.0f / (1.5f * 1440.0f);
        const float x = ((float)gap + GAP * 0.5f - PICTURE * 0.5f) * meters_per_pixel;
        const float gap_min[3] = {x - 0.02f, -0.02f, 50.0f};
        const float gap_max[3] = {x + 0.02f, 0.02f, 50.04f};
        const float wall_x = x - 4.0f * CELL * meters_per_pixel;
        const float wall_min[3] = {wall_x - 0.02f, -0.02f, 50.0f};
        const float wall_max[3] = {wall_x + 0.02f, 0.02f, 50.04f};
        for (int step = -40; step <= 40; step++) {
            WSModOcclusionMatrix now;
            wide_camera((float)step * 0.0003f, &now);
            CHECK(wsmod_occlusion_map_build(&g_map, &grid, &now));
            hidden += wsmod_occlusion_map_test(&g_map, gap_min, gap_max) == WSMOD_OCCLUSION_HIDDEN ? 1 : 0;
            wall_open += step == 0 && wsmod_occlusion_map_test(&g_map, wall_min, wall_max) != WSMOD_OCCLUSION_HIDDEN
                             ? 1
                             : 0;
        }
    }
    CHECK(hidden == 0);
    CHECK(wall_open == 0);
    if (hidden != 0 || wall_open != 0) {
        printf("%u times hidden though seen through the gap, %u times seen through the wall\n", hidden, wall_open);
    }
}

/// Where a cell of a grid lands on the map, worked out the plain way: drawn from the origin looking along +z, and seen
/// by a camera that is moved and looks the same way.
///
/// @param grid    The grid, drawn from the origin.
/// @param column  The cell's column...
/// @param row     ...and row.
/// @param meters  How far ahead its farthest point is.
/// @param moved   Where the camera is now.
/// @param cell    Receives the map's cell.
/// @param ahead   Receives how far ahead of the camera now it is.
/// @return False if it lands nowhere.
static bool plain_landing(const WSModOcclusionGrid* grid, const uint32_t column, const uint32_t row,
                          const double meters, const double moved[3], uint32_t* cell, double* ahead) {
    const double across = grid->view_projection.rows[0][0];
    const double up = grid->view_projection.rows[1][1];
    const double width = grid->picture_width;
    const double height = grid->picture_height;
    const double x = (column + fmin(column + 1.0, width)) / width - 1.0;
    const double y = 1.0 - (row + fmin(row + 1.0, height)) / height;
    *ahead = meters - moved[2];
    const double now_x = ((x / across * meters - moved[0]) * across / *ahead + 1.0) * 0.5 * width;
    const double now_y = (1.0 - (y / up * meters - moved[1]) * up / *ahead) * 0.5 * height;
    if (!(*ahead > 0.1) || !(now_x >= 0.0 && now_x < width && now_y >= 0.0 && now_y < height)) {
        return false;
    }
    *cell = (uint32_t)now_y * grid->width + (uint32_t)now_x;
    return true;
}

/// At 2560x1440 (183 by 103 cells of 14 pixels, neither a multiple of four, the last ones reaching past the picture)
/// the map is what the plain way makes of the grid: each cell of the first level the farthest of what landed in the 3x3
/// around it, open if nothing landed in one of them, and each cell of the next levels the farthest of the ones it
/// covers. With things near and far side by side, the sky here and there, depth either way around, and the camera still
/// and moved.
static void test_matches_plain_map() {
    enum { WIDTH = 183, HEIGHT = 103 };
    static float cells[WIDTH * HEIGHT * 2];
    static double plain[WIDTH * HEIGHT];
    static const double MOVED[2][3] = {{0.0, 0.0, 0.0}, {0.31, -0.12, 0.43}};
    uint32_t state = 4711;
    for (int kind = 0; kind < 4; kind++) {
        const bool reversed = kind % 2 != 0;
        const double* moved = MOVED[kind / 2];
        WSModOcclusionGrid grid = {
                .cells = cells, .width = WIDTH, .height = HEIGHT, .picture_width = 2560.0f / 14.0f,
                .picture_height = 1440.0f / 14.0f,
            };
        const float origin[3] = {0.0f, 0.0f, 0.0f};
        const float eye[3] = {(float)moved[0], (float)moved[1], (float)moved[2]};
        WSModOcclusionMatrix now;
        camera_at(origin, reversed, &grid.view_projection);
        camera_at(eye, reversed, &now);
        CHECK(wsmod_occlusion_depth_scale(&grid.view_projection, &grid.scale));
        for (uint32_t i = 0; i < WIDTH * HEIGHT; i++) {
            plain[i] = 0.0;
        }
        for (uint32_t i = 0; i < WIDTH * HEIGHT; i++) {
            const bool sky = random_share(&state) < 0.03f;
            const float meters = 2.0f + 40.0f * random_share(&state);
            float far_end = depth_at(reversed, meters);
            if (sky) {
                far_end = reversed ? 0.0f : 1.0f;
            }
            const float near_end = depth_at(reversed, meters * 0.7f);
            cells[i * 2] = fminf(near_end, far_end);
            cells[i * 2 + 1] = fmaxf(near_end, far_end);
            uint32_t cell;
            double ahead;
            if (!sky && plain_landing(&grid, i % WIDTH, i / WIDTH, meters, moved, &cell, &ahead)) {
                plain[cell] = fmax(plain[cell], ahead);
            }
        }
        CHECK(wsmod_occlusion_map_build(&g_map, &grid, &now));
        uint32_t wrong = 0;
        for (int row = 0; row < HEIGHT; row++) {
            for (int column = 0; column < WIDTH; column++) {
                double farthest = 0.0;
                for (int y = row > 0 ? row - 1 : 0; y <= row + 1 && y < HEIGHT; y++) {
                    for (int x = column > 0 ? column - 1 : 0; x <= column + 1 && x < WIDTH; x++) {
                        const double value = plain[y * WIDTH + x];
                        farthest = fmax(farthest, value == 0.0 ? INFINITY : value);
                    }
                }
                const float is = g_map.level[0][row * WIDTH + column];
                const bool same = isinf(farthest) ? isinf(is) : fabs(is - farthest) < farthest * 1e-3;
                wrong += same ? 0 : 1;
            }
        }
        // (a point right between two cells may land in either)
        CHECK(wrong < WIDTH * HEIGHT / 500);
        uint32_t wrong_above = 0;
        for (uint32_t level = 1; level < g_map.levels; level++) {
            for (uint32_t i = 0; i < g_map.width[level] * g_map.height[level]; i++) {
                const uint32_t below = g_map.width[level - 1];
                const uint32_t x = i % g_map.width[level] * 2;
                const uint32_t y = i / g_map.width[level] * 2;
                float farthest = 0.0f;
                for (uint32_t k = 0; k < 4; k++) {
                    if (x + k % 2 < below && y + k / 2 < g_map.height[level - 1]) {
                        farthest = fmaxf(farthest, g_map.level[level - 1][(y + k / 2) * below + x + k % 2]);
                    }
                }
                wrong_above += g_map.level[level][i] == farthest ? 0 : 1;
            }
        }
        CHECK(wrong_above == 0 && g_map.width[g_map.levels - 1] == 1 && g_map.height[g_map.levels - 1] == 1);
    }
}

/// An empty map, or a grid of the wrong size, or whose picture does not end in its last column, hides nothing.
static void test_empty() {
    wsmod_occlusion_map_clear(&g_map);
    const float eye[3] = {0.0f, 0.0f, 0.0f};
    CHECK(box(eye, 0.0f, 50.0f, 4.0f) == WSMOD_OCCLUSION_SEEN);
    WSModOcclusionGrid grid;
    CHECK(wall_grid(eye, false, 20.0f, 0, &grid));
    grid.picture_width = (float)(GRID_WIDTH - 1);
    CHECK(!wsmod_occlusion_map_build(&g_map, &grid, &grid.view_projection));
    grid.picture_width = (float)GRID_WIDTH;
    grid.width = 3; // narrower than the four cells landed at once
    grid.picture_width = 3.0f;
    CHECK(!wsmod_occlusion_map_build(&g_map, &grid, &grid.view_projection));
    grid.picture_width = (float)GRID_WIDTH;
    grid.width = WSMOD_OCCLUSION_MAX_WIDTH + 1;
    CHECK(!wsmod_occlusion_map_build(&g_map, &grid, &grid.view_projection));
    CHECK(box(eye, 0.0f, 50.0f, 4.0f) == WSMOD_OCCLUSION_SEEN);
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed.
int main() {
    test_depth_scale();
    test_wall();
    test_half_wall();
    test_moved_camera();
    test_far_from_origin();
    test_fast_matches_plain();
    test_partial_cells();
    test_matches_plain_map();
    test_empty();
    return check_report();
}
