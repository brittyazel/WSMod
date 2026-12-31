// test_roofs.c - host unit tests of `weather`'s `roofs`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/weather/weather_effects/roofs.h"
#include "platform/clock.h"
#include "platform/game/ground_shape.h"
#include "platform/game/ground_squares.h"
#include "platform/game/solid_things.h"
#include "platform/worker_pool.h"

#include <math.h>
#include <string.h>

static const float SLANT[2] = {0.13f, -0.04f};
static const uint8_t g_scene_one[1];
static const uint8_t g_scene_two[1];

static bool g_known = true; ///< The game's solid things are.
static int g_held; ///< Squares noted and not let go.
static int g_noted;
static float g_roof_y; ///< How high the roof over the whole world is.
static WSModWorkerJob* g_job; ///< Started and not waited for.
static uint8_t g_square[1];
static WSModSolidShape g_shape;

/// Known or not.
bool wsmod_solid_things_start() {
    return g_known;
}

/// Known.
bool wsmod_ground_shape_start() {
    return true;
}

static float g_ground_y = -2000.0f; ///< How high the ground is.

/// It has some.
bool wsmod_ground_shape_read(const uint8_t* square, [[maybe_unused]] WSModGroundShape* shape) {
    CHECK(square == g_square && g_job == nullptr);
    return true;
}

/// Level ground all over the map.
void wsmod_ground_shape_triangles([[maybe_unused]] const WSModGroundShape* shape, WSModGroundTriangle* triangle,
                                  void* context) {
    const float points[3][3] = {{3000.0f, g_ground_y, -4000.0f}, {9000.0f, g_ground_y, -4000.0f}, {3000.0f, g_ground_y, 4000.0f}};
    triangle(context, points);
}

/// All squares but every third column are loaded.
const uint8_t* wsmod_ground_square([[maybe_unused]] const uint8_t* scene, const int32_t column,
                                   [[maybe_unused]] const int32_t row) {
    return column % 3 == 0 ? nullptr : g_square;
}

/// One shape in every square.
void wsmod_solid_things_note(const uint8_t* square, WSModSolidThings* things) {
    CHECK(square == g_square && g_held == 0 && things->shape_count == 0);
    g_held++;
    g_noted++;
    things->shapes = &g_shape;
    things->shape_count = 1;
}

/// Not while the thread may use them.
void wsmod_solid_things_let_go(WSModSolidThings* things) {
    CHECK(g_job == nullptr);
    g_held--;
    memset(things, 0, sizeof *things);
}

static int g_pieces = 1; ///< In how many pieces the roof is, along x.

/// A roof as wide as the box, in pieces of two triangles.
bool wsmod_solid_shape_triangles(const WSModSolidShape* shape, const float least[3], const float most[3],
                                 WSModSolidTriangle* triangle, void* context) {
    CHECK(shape == &g_shape);
    const float piece = (most[0] - least[0]) / (float)g_pieces;
    for (int i = 0; i < g_pieces; i++) {
        const float west = least[0] + piece * (float)i;
        const float east = west + piece;
        const float first[3][3] = {{west, g_roof_y, least[2]}, {east, g_roof_y, least[2]}, {west, g_roof_y, most[2]}};
        const float second[3][3] = {{east, g_roof_y, most[2]}, {east, g_roof_y, least[2]}, {west, g_roof_y, most[2]}};
        if (!triangle(context, first) || !triangle(context, second)) {
            return false;
        }
    }
    return true;
}

/// Any will do.
WSModWorkerPool* wsmod_worker_pool_create(const size_t threads, [[maybe_unused]] const char* name) {
    CHECK(threads == 1);
    return (WSModWorkerPool*)g_square;
}

/// Runs it only when it is waited for: the latest that a thread can.
size_t wsmod_worker_pool_start([[maybe_unused]] WSModWorkerPool* pool, [[maybe_unused]] const size_t threads,
                               WSModWorkerJob* job, void* context) {
    CHECK(g_job == nullptr && context == nullptr);
    g_job = job;
    return 1;
}

/// Runs what was started.
void wsmod_worker_pool_finish([[maybe_unused]] WSModWorkerPool* pool) {
    CHECK(g_job != nullptr);
    g_job(1, nullptr);
    g_job = nullptr;
}

/// No time passes.
int64_t wsmod_clock_ticks() {
    return 0;
}

/// None.
double wsmod_clock_ms([[maybe_unused]] const int64_t ticks) {
    return 0.0;
}

/// A frame, after which nothing of the game's may be held.
///
/// @param scene   The scene.
/// @param player  Where the player stands.
/// @param now_ms  The time.
static void frame(const uint8_t* scene, const float player[3], const uint64_t now_ms) {
    const int before = g_noted;
    wsmod_roofs_work(scene, player, SLANT, now_ms);
    CHECK(g_noted <= before + 1); // one square a frame
    wsmod_roofs_frame_end();
    CHECK(g_held == 0 && g_job == nullptr);
}

/// Frames until there is another map.
///
/// @param scene   The scene.
/// @param player  Where the player stands.
/// @param now_ms  The time.
/// @return How many it took; 100 if none came.
static int until_new(const uint8_t* scene, const float player[3], const uint64_t now_ms) {
    uint32_t last = 0;
    (void)wsmod_roofs_map(&last);
    for (int i = 1; i < 100; i++) {
        frame(scene, player, now_ms);
        uint32_t version = last;
        if (wsmod_roofs_map(&version) && version != last) {
            return i;
        }
    }
    return 100;
}

/// How high the map has it over a place.
///
/// @param at  The place.
/// @return From the world's 0; NAN without a map.
static float roof_over(const float at[3]) {
    const WSModRoofMap* map = wsmod_roofs_map(nullptr);
    return map ? map->middle[1] + wsmod_roof_map_height(map, at) : NAN;
}

/// A thing that takes many frames, as the thread is told to stop each time it has just begun: it is on the map whole,
/// once, and no frame does more than a few triangles of it.
static void test_large() {
    const float player[3] = {9450.0f, -840.0f, -2170.0f};
    g_pieces = 40;
    g_roof_y = -836.0f;
    const int took = until_new(g_scene_one, player, 20000);
    CHECK(took >= 10 && took < 40); // 80 triangles, 8 a frame, and the other squares
    for (float x = -31.0f; x < 31.0f; x += 0.4f) {
        const float at[3] = {player[0] + x, player[1], player[2] + 3.0f};
        CHECK(near(roof_over(at), -836.0f, 0.01f));
    }
    g_pieces = 1;
}

/// A map comes, stays while the player does, and is made anew as they move, after a while, and in another world.
static void test_maps() {
    float player[3] = {4450.0f, -840.0f, -2170.0f};
    g_roof_y = -835.0f;
    CHECK(wsmod_roofs_map(nullptr) == nullptr);
    const int took = until_new(g_scene_one, player, 1000);
    CHECK(took > 3 && took < 20);
    CHECK(near(roof_over(player), -835.0f, 0.01f));

    int noted = g_noted;
    for (int i = 0; i < 50; i++) {
        frame(g_scene_one, player, 1000);
    }
    CHECK(g_noted == noted); // nothing to do
    player[0] += 7.0f;
    g_roof_y = -834.0f;
    frame(g_scene_one, player, 1000);
    CHECK(near(roof_over(player), -835.0f, 0.01f)); // the old one, until the new one is whole
    CHECK(until_new(g_scene_one, player, 1000) < 20 && near(roof_over(player), -834.0f, 0.01f));

    g_ground_y = -833.0f; // a hill over the roof
    player[0] += 7.0f;
    CHECK(until_new(g_scene_one, player, 1000) < 20 && near(roof_over(player), -833.0f, 0.01f));
    g_ground_y = -2000.0f;

    noted = g_noted;
    frame(g_scene_one, player, 9000);
    CHECK(g_noted == noted + 1); // a door may have opened
    CHECK(until_new(g_scene_one, player, 9000) < 20);

    player[2] += 500.0f; // taken somewhere else: no map is better than a wrong one
    frame(g_scene_one, player, 9000);
    CHECK(wsmod_roofs_map(nullptr) == nullptr);
    CHECK(until_new(g_scene_one, player, 9000) < 20);
    frame(g_scene_two, player, 9000);
    CHECK(wsmod_roofs_map(nullptr) == nullptr && until_new(g_scene_two, player, 9000) < 20);
}

/// Without the game's solid things there is no map, and no call does anything.
static void test_unknown() {
    g_known = false;
    CHECK(!wsmod_roofs_start());
    const float player[3] = {0.0f, 0.0f, 0.0f};
    frame(g_scene_one, player, 0);
    CHECK(g_noted == 0 && wsmod_roofs_map(nullptr) == nullptr);
    g_known = true;
}

/// Runs both.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_unknown();
    CHECK(wsmod_roofs_start());
    test_maps();
    test_large();
    return check_report();
}
