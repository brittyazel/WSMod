// square_job.c - the hooks on the job (see square_job.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "square_job.h"

#include "kept_sets.h"
#include "placed_plants.h"
#include "plant_layout.h"
#include "square_limits.h"
#include "square_log.h"
#include "wall_guard.h"

#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../utils/fields.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

static constexpr uint32_t START_SQUARE_RVA = 0x381300;
#define START_SQUARE_START "40 56 57 48 81 EC C8 00 00 00 48 8B 01 48 8B F9 F7 80 E8 00 00 00 00 40 00 00 75 0F"
static constexpr uint32_t RESIZE_POINTS_RVA = 0x389e30;
#define RESIZE_POINTS_START \
        "48 89 5C 24 10 57 48 83 EC 20 48 8B FA 48 8B D9 48 39 51 08 0F 87 F5 00 00 00 48 8B 09 41 B8 38 00 00 00"
static constexpr uint32_t STOP_SQUARE_RVA = 0x383760;
#define STOP_SQUARE_START "48 89 74 24 10 57 48 83 EC 30 48 8B F9 48 8B 89 60 03 00 00 33 F6 48 85 C9 74 34"

/// Where a square keeps its scene and its running job.
static constexpr size_t SQUARE_SCENE = 0;
static constexpr size_t SQUARE_JOB = 0x360;
/// A scene's list of results that no job uses: a few in all, and a square cannot start without one.
static constexpr size_t SCENE_FREE_RESULTS = 0x9f8;
/// Where the job's result keeps its list of points (a pointer and a count).
static constexpr size_t RESULT_POINTS = 0x10;

/// FUN_140381300: starts the job that grows a square's plants, or, when it runs already, looks whether it is done and
/// makes the buffers (main thread, each frame until it is).
///
/// @param square  The square of ground.
/// @return 1 when the square is done, 0 when not yet.
typedef uint64_t StartSquare(uint8_t* square);

/// FUN_140389e30: makes a list of points longer or shorter (a worker thread; the job calls it as it starts, with 0, and
/// when it has placed its plants).
///
/// @param list   The list, in the job's result.
/// @param count  How many points it is to have.
typedef void ResizePoints(uint8_t* list, uint64_t count);

/// FUN_140383760: stops a square's job, or ends it: waits for it and gives its result back (main thread).
///
/// @param square  The square.
typedef void StopSquare(uint8_t* square);

static StartSquare start_square_detour;
static ResizePoints resize_points_detour;
static StopSquare stop_square_detour;
static StartSquare* g_real_start_square;
static ResizePoints* g_real_resize_points;
static StopSquare* g_real_stop_square;

/// Whether the plants are changed, or are to be the game's own. Written by the main thread before a job starts, read by
/// the workers.
static atomic_bool g_ours;

/// Whether a square has a job.
///
/// @param square  The square of ground.
/// @return True if so, running or done.
static bool has_job(const uint8_t* square) {
    return wsmod_pointer_at(square + SQUARE_JOB) != nullptr;
}

/// Whether a square's job can start now. A square that waits comes by every frame.
///
/// @param square  The square of ground.
/// @return False if it runs already, or all results are in use.
static bool can_start(const uint8_t* square) {
    const uint8_t* scene = wsmod_pointer_at(square + SQUARE_SCENE);
    return !has_job(square) && wsmod_pointer_at(scene + SCENE_FREE_RESULTS) != nullptr;
}

/// Replacement for FUN_140381300 (see StartSquare): prepares what the job needs if it is to start.
///
/// @param square  The square of ground, passed through.
/// @return What the game's returned.
static uint64_t start_square_detour(uint8_t* square) {
    const int64_t since = wsmod_square_log_look();
    if (!can_start(square)) {
        const bool had_job = has_job(square);
        const uint64_t looked_after = g_real_start_square(square);
        wsmod_square_log_looked_after(since, false, had_job && (uint32_t)looked_after != 0);
        return looked_after;
    }
    const bool ours = wsmod_square_limits_raised();
    atomic_store(&g_ours, ours);
    wsmod_placed_plants_starting(square, ours);
    if (ours) {
        wsmod_wall_guard_starting(square);
    }
    WSModLoweredDensity lowered[WSMOD_SQUARE_SETS];
    const size_t count = wsmod_kept_sets_lower(square, wsmod_square_limits_sixteenths(), lowered);
    const uint64_t returned = g_real_start_square(square);
    wsmod_kept_sets_put_back(lowered, count);
    const bool started = has_job(square);
    if (!started) {
        wsmod_wall_guard_stopped(square); // it waits
    }
    wsmod_square_log_looked_after(since, started, false);
    return returned;
}

/// Replacement for FUN_140389e30 (see ResizePoints): when the plants are placed, they are changed before their points
/// are written.
///
/// @param list   The list, passed through.
/// @param count  Its new length, passed through.
static void resize_points_detour(uint8_t* list, const uint64_t count) {
    if (count > 0 && atomic_load(&g_ours)) {
        uint8_t* result = list - RESULT_POINTS;
        wsmod_placed_plants_change(result);
        wsmod_wall_guard_placed(result);
    }
    g_real_resize_points(list, count);
}

/// Replacement for FUN_140383760 (see StopSquare): what the job needed is let go once it is over.
///
/// @param square  The square, passed through.
static void stop_square_detour(uint8_t* square) {
    g_real_stop_square(square);
    wsmod_wall_guard_stopped(square);
}

/// Checks the bytes, then hooks it: the start last, as the other two do nothing until a job was started through it.
bool wsmod_square_job_start() {
    if (!wsmod_game_image_matches_pattern(START_SQUARE_RVA, START_SQUARE_START) ||
        !wsmod_game_image_matches_pattern(RESIZE_POINTS_RVA, RESIZE_POINTS_START) ||
        !wsmod_game_image_matches_pattern(STOP_SQUARE_RVA, STOP_SQUARE_START) ||
        !wsmod_hook_install(STOP_SQUARE_RVA, (void*)stop_square_detour, (void**)&g_real_stop_square) ||
        !wsmod_hook_install(RESIZE_POINTS_RVA, (void*)resize_points_detour, (void**)&g_real_resize_points) ||
        !wsmod_hook_install(START_SQUARE_RVA, (void*)start_square_detour, (void**)&g_real_start_square)) {
        wsmod_log("foliage: the job that grows a square's plants cannot be hooked: the density stays the game's, and "
                  "so does how the plants stand");
        return false;
    }
    return true;
}
