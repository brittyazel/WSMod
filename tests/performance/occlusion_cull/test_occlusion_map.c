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
    out->m[0][0] = 1.0f;
    out->m[1][1] = 1.0f;
    out->m[2][2] = 1.0f;
    out->m[3][0] = -eye[0];
    out->m[3][1] = -eye[1];
    out->m[3][2] = -eye[2];
    out->m[3][3] = 1.0f;
}

/// A perspective projection as Direct3D's PerspectiveFovLH makes it (90 degrees up and down, 2:1 wide), or with its
/// depth the other way round (1 near, 0 far).
///
/// @param reversed  True for the reversed depth.
/// @param out       Receives the matrix.
static void projection(const bool reversed, WSModOcclusionMatrix* out) {
    memset(out, 0, sizeof *out);
    out->m[0][0] = 0.5f;
    out->m[1][1] = 1.0f;
    if (reversed) {
        out->m[2][2] = NEAR_PLANE / (NEAR_PLANE - FAR_PLANE);
        out->m[3][2] = -FAR_PLANE * NEAR_PLANE / (NEAR_PLANE - FAR_PLANE);
    }
    else {
        out->m[2][2] = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
        out->m[3][2] = -NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
    }
    out->m[2][3] = 1.0f;
}

/// The camera at `eye`, its view times projection.
///
/// @param eye       Where the camera is.
/// @param reversed  Depth the other way round.
/// @param out       Receives the matrix.
static void camera_at(const float eye[3], const bool reversed, WSModOcclusionMatrix* out) {
    WSModOcclusionMatrix view;
    WSModOcclusionMatrix project;
    view_from(eye, &view);
    projection(reversed, &project);
    wsmod_occlusion_multiply(&view, &project, out);
}

/// The depth-buffer value of a point `metres` in front of the camera.
///
/// @param reversed  Depth the other way round.
/// @param metres    The distance.
/// @return The value.
static float depth_at(const bool reversed, const float metres) {
    WSModOcclusionMatrix project;
    projection(reversed, &project);
    return (metres * project.m[2][2] + project.m[3][2]) / metres;
}

/// A grid seen from `eye`: a wall `metres` ahead over the columns from `first_column` on, the sky elsewhere.
///
/// @param eye           Where the camera that drew it is.
/// @param reversed      Depth the other way round.
/// @param metres        How far ahead the wall is.
/// @param first_column  The first column it covers.
/// @param out           Receives the grid (pointing at g_cells).
/// @return False if the camera's matrices are unusable.
static bool wall_grid(const float eye[3], const bool reversed, const float metres, const uint32_t first_column,
                      WSModOcclusionGrid* out) {
    const float sky = reversed ? 0.0f : 1.0f;
    const float wall = depth_at(reversed, metres);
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

/// A matrix times its inverse is the identity.
static void test_invert() {
    const float eye[3] = {10.0f, 2.0f, -30.0f}; // near the origin: the check multiplies in floats
    WSModOcclusionMatrix camera;
    camera_at(eye, false, &camera);
    WSModOcclusionMatrix inverse;
    CHECK(wsmod_occlusion_invert(&camera, &inverse));
    WSModOcclusionMatrix product;
    wsmod_occlusion_multiply(&camera, &inverse, &product);
    bool identity = true;
    for (int row = 0; row < 4; row++) {
        for (int column = 0; column < 4; column++) {
            const float expected = row == column ? 1.0f : 0.0f;
            if (!near(product.m[row][column], expected, 1e-3f)) {
                printf("product[%d][%d] = %g\n", row, column, (double)product.m[row][column]);
                identity = false;
            }
        }
    }
    CHECK(identity);
    WSModOcclusionMatrix zero;
    memset(&zero, 0, sizeof zero);
    CHECK(!wsmod_occlusion_invert(&zero, &inverse));
}

/// The depth scale turns depth-buffer values back into metres, either way round, and knows the sky.
static void test_depth_scale() {
    const float eye[3] = {10.0f, 5.0f, 40.0f};
    for (int reversed = 0; reversed < 2; reversed++) {
        WSModOcclusionMatrix camera;
        camera_at(eye, reversed, &camera);
        WSModOcclusionDepthScale scale;
        CHECK(wsmod_occlusion_depth_scale(&camera, &scale));
        CHECK(near(wsmod_occlusion_metres(&scale, depth_at(reversed, 50.0f)), 50.0f, 0.05f));
        CHECK(near(wsmod_occlusion_metres(&scale, depth_at(reversed, 3.0f)), 3.0f, 0.01f));
        CHECK(near(scale.far_metres, FAR_PLANE, 1.0f));
        CHECK(wsmod_occlusion_metres(&scale, reversed ? 0.0f : 1.0f) < 0.0f); // the sky
        CHECK(wsmod_occlusion_metres(&scale, NAN) < 0.0f);
    }
    WSModOcclusionMatrix view; // no perspective: no scale
    view_from(eye, &view);
    WSModOcclusionDepthScale scale;
    CHECK(!wsmod_occlusion_depth_scale(&view, &scale));
}

/// The game's planes (facing out) made from a camera match all six of its own; another camera's do not.
static void test_planes_matched() {
    const float eye[3] = {1000.0f, 50.0f, 2000.0f};
    WSModOcclusionMatrix camera;
    camera_at(eye, false, &camera);
    float planes[6][4];
    for (int i = 0; i < 4; i++) {
        const float x = camera.m[i][0];
        const float y = camera.m[i][1];
        const float z = camera.m[i][2];
        const float w = camera.m[i][3];
        planes[0][i] = -(w + x);
        planes[1][i] = -(w - x);
        planes[2][i] = -(w + y);
        planes[3][i] = -(w - y);
        planes[4][i] = -z;
        planes[5][i] = -(w - z);
    }
    CHECK(wsmod_occlusion_planes_matched(&camera, planes) == 6);
    WSModOcclusionMatrix transposed;
    wsmod_occlusion_transpose(&camera, &transposed);
    CHECK(wsmod_occlusion_planes_matched(&transposed, planes) < 4);
    const float elsewhere[3] = {1000.0f, 50.0f, 2100.0f};
    WSModOcclusionMatrix other;
    camera_at(elsewhere, false, &other);
    CHECK(wsmod_occlusion_planes_matched(&other, planes) < 6); // the sides move along with the camera
    WSModOcclusionMatrix view;
    view_from(eye, &view);
    CHECK(wsmod_occlusion_planes_matched(&view, planes) < 4);
}

/// Tests a box `size` across, centred `ahead` metres in front of `eye` and `across` to the right.
///
/// @param eye     Where the camera is.
/// @param across  How far to the right of the camera's centre line.
/// @param ahead   How far in front.
/// @param size    The box's width, height and depth.
/// @return What the map says.
static WSModOcclusionResult box(const float eye[3], const float across, const float ahead, const float size) {
    const float min[3] = {eye[0] + across - size / 2, eye[1] - size / 2, eye[2] + ahead - size / 2};
    const float max[3] = {eye[0] + across + size / 2, eye[1] + size / 2, eye[2] + ahead + size / 2};
    return wsmod_occlusion_map_test(&g_map, min, max);
}

/// A wall over the whole screen hides what is behind it, not what is in front; a box at the camera, or off the
/// screen, is never hidden; the same with depth the other way round.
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

static WSModOcclusionMap g_stepped;

/// Built in steps, its rows landed in bands out of order (as threads would), the map is the same as built in one go;
/// and a map begun but not finished hides nothing.
static void test_steps() {
    const float eye[3] = {4095.07f, -796.19f, -2386.05f};
    WSModOcclusionGrid grid;
    CHECK(wall_grid(eye, false, 20.0f, GRID_WIDTH / 3, &grid));
    const float moved[3] = {4096.0f, -796.0f, -2385.0f};
    WSModOcclusionMatrix camera;
    camera_at(moved, false, &camera);
    CHECK(wsmod_occlusion_map_build(&g_map, &grid, &camera));
    CHECK(wsmod_occlusion_map_begin(&g_stepped, &grid, &camera));
    const float behind_min[3] = {moved[0] - 2.0f, moved[1] - 2.0f, moved[2] + 48.0f};
    const float behind_max[3] = {moved[0] + 2.0f, moved[1] + 2.0f, moved[2] + 52.0f};
    CHECK(wsmod_occlusion_map_test(&g_stepped, behind_min, behind_max) == WSMOD_OCCLUSION_SEEN); // not finished
    wsmod_occlusion_map_land_rows(&g_stepped, 20, GRID_HEIGHT);
    wsmod_occlusion_map_land_rows(&g_stepped, 0, 7);
    wsmod_occlusion_map_land_rows(&g_stepped, 7, 20);
    wsmod_occlusion_map_finish(&g_stepped);
    CHECK(g_stepped.levels == g_map.levels && g_stepped.cells_hit == g_map.cells_hit);
    bool same = true;
    for (uint32_t level = 0; level < g_map.levels; level++) {
        const size_t cells = (size_t)g_map.width[level] * g_map.height[level];
        same = same && g_stepped.width[level] == g_map.width[level] &&
            memcmp(g_stepped.level[level], g_map.level[level], cells * sizeof(float)) == 0;
    }
    CHECK(same);
    CHECK(wsmod_occlusion_map_test(&g_stepped, behind_min, behind_max) == WSMOD_OCCLUSION_HIDDEN);
}

/// A small, fixed pseudo-random number generator, so the test sees the same boxes every run.
///
/// @param state  Its state, updated.
/// @return A number from 0 to 1.
static float random_share(uint32_t* state) {
    *state = *state * 1664525u + 1013904223u;
    return (float)(*state >> 8) / 16777216.0f;
}

/// The fast test (four corners at a time) gives exactly the plain one's answer, over 200,000 boxes of all sizes all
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
    for (int i = 0; i < 200000; i++) {
        float min[3];
        float max[3];
        for (int k = 0; k < 3; k++) {
            const float centre = eye[k] + (random_share(&state) - 0.5f) * 600.0f;
            const float half = 0.1f + random_share(&state) * (random_share(&state) < 0.1f ? 80.0f : 8.0f);
            min[k] = centre - half;
            max[k] = centre + half;
        }
        WSModOcclusionExplained plain;
        wsmod_occlusion_map_explain(&g_map, min, max, &plain);
        const WSModOcclusionResult fast = wsmod_occlusion_map_test(&g_map, min, max);
        differing += fast != plain.result ? 1 : 0;
        results[plain.result]++;
    }
    CHECK(differing == 0);
    // every kind of answer was met
    CHECK(results[WSMOD_OCCLUSION_SEEN] > 1000 && results[WSMOD_OCCLUSION_HIDDEN] > 1000 &&
        results[WSMOD_OCCLUSION_NEAR] > 1000 && results[WSMOD_OCCLUSION_OFF_SCREEN] > 1000);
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
    view.m[0][0] = cosf(yaw);
    view.m[2][0] = -sinf(yaw);
    view.m[0][2] = sinf(yaw);
    view.m[2][2] = cosf(yaw);
    WSModOcclusionMatrix project;
    projection(false, &project);
    project.m[1][1] = 1.5f;
    project.m[0][0] = 1.5f * 1440.0f / 3440.0f;
    wsmod_occlusion_multiply(&view, &project, out);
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
    const float wall = (float)(grid.scale.a + grid.scale.b / 5.0);
    const float beyond = (float)(grid.scale.a + grid.scale.b / 100.0);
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
        const float metres_per_pixel = 2.0f * 50.0f / (1.5f * 1440.0f);
        const float x = ((float)gap + GAP * 0.5f - PICTURE * 0.5f) * metres_per_pixel;
        const float gap_min[3] = {x - 0.02f, -0.02f, 50.0f};
        const float gap_max[3] = {x + 0.02f, 0.02f, 50.04f};
        const float wall_x = x - 4.0f * CELL * metres_per_pixel;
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
    grid.width = WSMOD_OCCLUSION_MAX_WIDTH + 1;
    CHECK(!wsmod_occlusion_map_build(&g_map, &grid, &grid.view_projection));
    CHECK(box(eye, 0.0f, 50.0f, 4.0f) == WSMOD_OCCLUSION_SEEN);
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed.
int main() {
    test_invert();
    test_depth_scale();
    test_planes_matched();
    test_wall();
    test_half_wall();
    test_moved_camera();
    test_far_from_origin();
    test_steps();
    test_fast_matches_plain();
    test_partial_cells();
    test_empty();
    return check_report();
}
