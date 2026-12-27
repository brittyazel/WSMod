// square_log.c - the hook on the job that grows a square's plants (see square_log.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "square_log.h"

#include "plant_layout.h"
#include "square_limits.h"

#include "../../platform/clock.h"
#include "../../platform/game/image.h"
#include "../../platform/game/model_layout.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../utils/fields.h"
#include "../../utils/interval.h"

#include <stdatomic.h>
#include <stddef.h>
#include <string.h>

static constexpr uint32_t GROW_SQUARE_RVA = 0x381970;
#define GROW_SQUARE_START "40 55 53 57 41 56 41 57 48 8D AC 24 10 FD FF FF 48 81 EC F0 03 00 00"

/// Where what a square's job made has its numbers of indices and vertices.
static constexpr size_t RESULT_INDEX_COUNT = 0x08;
static constexpr size_t RESULT_VERTEX_COUNT = 0x18;
/// Where a model's geometry has how many indices there are.
static constexpr size_t GEOMETRY_INDEX_COUNT = 0x68;
/// The size of one vertex and one index in the game's buffers, in bytes.
static constexpr uint64_t VERTEX_SIZE = 0x38;
static constexpr uint64_t INDEX_SIZE = 2;

/// FUN_140381970: grows a square's plants into one mesh (a worker thread, as a job).
///
/// @param square  The square of ground.
/// @return Always 0.
typedef uint64_t GrowSquare(uint8_t* square);

static GrowSquare grow_square_detour;
static GrowSquare* g_real_grow_square;

// since the last log; written by the workers
static atomic_uint g_grown; ///< Squares that got plants.
static atomic_uint g_beyond; ///< Those bigger than the game's own limits.
static atomic_uint g_full; ///< Those that another of their plants would have taken past the limits they had.
static atomic_ullong g_vertices, g_indices; ///< Of all of them together.
static atomic_ullong g_ticks; ///< How long all of them took together (wsmod_clock_ticks).

// the main thread's
static uint64_t g_next_log_ms;
static bool g_timing;
static unsigned g_started;
static unsigned g_handed_over;
static int64_t g_start_ticks; ///< Of all that were started together, and of those handed over.
static int64_t g_hand_ticks;
static int64_t g_frame_ticks; ///< Of both in this frame,
static int64_t g_worst_ticks; ///< and in the worst since the last log.

/// Reads a 32-bit number out of one of the game's objects.
///
/// @param object  The object.
/// @param offset  Where.
/// @return It.
static uint32_t number_at(const uint8_t* object, const size_t offset) {
    uint32_t number;
    memcpy(&number, object + offset, sizeof number);
    return number;
}

/// Tells whether a square's job stopped at a limit: one more of its largest plant would have passed it.
///
/// @param result    What the job made.
/// @param vertices  How many vertices.
/// @param indices   And indices.
/// @return True if so, or if it ended by itself just before.
static bool is_full(const uint8_t* result, const uint64_t vertices, const uint64_t indices) {
    uint32_t most_vertices = 0;
    uint32_t most_indices = 0;
    for (size_t set = 0; set < WSMOD_SQUARE_LAYERS * WSMOD_SETS_PER_LAYER; set++) {
        const uint8_t* plants = result + WSMOD_RESULT_SET_PLANTS + set * WSMOD_RESULT_SET_SIZE;
        for (size_t i = 0; i < WSMOD_PLANTS_PER_SET; i++) {
            const uint8_t* plant = wsmod_pointer_at(plants + i * sizeof plant);
            const uint8_t* file = plant != nullptr ? wsmod_pointer_at(plant + WSMOD_PLANT_FILE) : nullptr;
            const uint8_t* geometry = file != nullptr ? wsmod_pointer_at(file + WSMOD_MODEL_DATA_GEOMETRY) : nullptr;
            if (geometry != nullptr) {
                const uint32_t its_vertices = number_at(geometry, WSMOD_MODEL_POINT_COUNT);
                const uint32_t its_indices = number_at(geometry, GEOMETRY_INDEX_COUNT);
                most_vertices = its_vertices > most_vertices ? its_vertices : most_vertices;
                most_indices = its_indices > most_indices ? its_indices : most_indices;
            }
        }
    }
    const bool raised = wsmod_square_limits_raised();
    return vertices + most_vertices > (raised ? WSMOD_SQUARE_RAISED_VERTICES : WSMOD_SQUARE_GAME_VERTICES) ||
        indices + most_indices > (raised ? WSMOD_SQUARE_RAISED_INDICES : WSMOD_SQUARE_GAME_INDICES);
}

/// Replacement for FUN_140381970 (see GrowSquare): times the game's and counts what it made.
///
/// @param square  The square of ground, passed through.
/// @return What the game's returned.
static uint64_t grow_square_detour(uint8_t* square) {
    const int64_t start = wsmod_clock_ticks();
    const uint64_t returned = g_real_grow_square(square);
    const int64_t took = wsmod_clock_ticks() - start;
    const uint8_t* result = *(uint8_t* const*)(square + WSMOD_SQUARE_RESULT);
    const uint64_t vertices = *(const uint64_t*)(result + RESULT_VERTEX_COUNT);
    const uint64_t indices = *(const uint64_t*)(result + RESULT_INDEX_COUNT);
    if (vertices == 0) {
        return returned;
    }
    atomic_fetch_add(&g_grown, 1);
    if (vertices > WSMOD_SQUARE_GAME_VERTICES || indices > WSMOD_SQUARE_GAME_INDICES) {
        atomic_fetch_add(&g_beyond, 1);
    }
    if (is_full(result, vertices, indices)) {
        atomic_fetch_add(&g_full, 1);
    }
    atomic_fetch_add(&g_vertices, vertices);
    atomic_fetch_add(&g_indices, indices);
    atomic_fetch_add(&g_ticks, (uint64_t)took);
    return returned;
}

/// Checks the bytes, then hooks it.
void wsmod_square_log_start() {
    g_timing = true;
    if (!wsmod_game_image_matches_pattern(GROW_SQUARE_RVA, GROW_SQUARE_START)) {
        wsmod_log("foliage: debug_log_squares: the job is not the build this knows, nothing is counted");
        return;
    }
    if (!wsmod_hook_install(GROW_SQUARE_RVA, (void*)grow_square_detour, (void**)&g_real_grow_square)) {
        wsmod_log("foliage: debug_log_squares: hook failed, nothing is counted");
    }
}

/// The time now.
int64_t wsmod_square_log_look() {
    return g_timing ? wsmod_clock_ticks() : 0;
}

/// To one of the two sums, and the frame's.
void wsmod_square_log_looked_after(const int64_t since, const bool started, const bool handed_over) {
    if (since == 0) {
        return;
    }
    const int64_t took = wsmod_clock_ticks() - since;
    g_frame_ticks += took;
    if (handed_over) {
        g_handed_over++;
        g_hand_ticks += took;
    }
    if (started) {
        g_started++;
        g_start_ticks += took;
    }
}

/// Logs what the main thread did, and starts that again from 0.
static void log_main_thread() {
    if (g_started > 0 || g_handed_over > 0) {
        wsmod_log("foliage: in 10 s on the main thread: %u squares started, %.3f ms each; %u handed over, %.3f ms "
                  "each; %.2f ms in the worst frame", g_started,
                  g_started > 0 ? wsmod_clock_ms(g_start_ticks) / g_started : 0.0, g_handed_over,
                  g_handed_over > 0 ? wsmod_clock_ms(g_hand_ticks) / g_handed_over : 0.0,
                  wsmod_clock_ms(g_worst_ticks));
    }
    g_started = 0;
    g_handed_over = 0;
    g_start_ticks = 0;
    g_hand_ticks = 0;
    g_worst_ticks = 0;
}

/// Takes the counts and starts them again from 0.
void wsmod_square_log_frame(const uint64_t now_ms) {
    g_worst_ticks = g_frame_ticks > g_worst_ticks ? g_frame_ticks : g_worst_ticks;
    g_frame_ticks = 0;
    if (now_ms < g_next_log_ms) {
        return;
    }
    g_next_log_ms = now_ms + WSMOD_LOG_INTERVAL_MS;
    log_main_thread();
    const unsigned grown = atomic_exchange(&g_grown, 0);
    if (grown == 0) {
        return;
    }
    const unsigned beyond = atomic_exchange(&g_beyond, 0);
    const unsigned full = atomic_exchange(&g_full, 0);
    const uint64_t vertices = atomic_exchange(&g_vertices, 0);
    const uint64_t indices = atomic_exchange(&g_indices, 0);
    const double took_ms = wsmod_clock_ms((int64_t)atomic_exchange(&g_ticks, 0));
    const double megabytes = (double)(vertices * VERTEX_SIZE + indices * INDEX_SIZE) / (1024.0 * 1024.0);
    wsmod_log("foliage: in 10 s, %u squares grown, %u of them beyond the game's limits and %u stopped by the limit; "
              "a square on average: %llu vertices, %llu indices, %.2f ms on a worker; all together %.1f MB",
              grown, beyond, full, (unsigned long long)(vertices / grown), (unsigned long long)(indices / grown),
              took_ms / grown, megabytes);
}
