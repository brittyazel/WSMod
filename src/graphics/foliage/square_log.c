// square_log.c - the hook on the job that grows a square's plants (see square_log.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "square_log.h"

#include "square_limits.h"

#include "../../platform/clock.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <stdatomic.h>
#include <stddef.h>

static constexpr uint32_t GROW_SQUARE_RVA = 0x381970;
#define GROW_SQUARE_START "40 55 53 57 41 56 41 57 48 8D AC 24 10 FD FF FF 48 81 EC F0 03 00 00"

/// Where a square keeps the pointer to what its job made, and where the numbers of indices and vertices are there.
static constexpr size_t SQUARE_RESULT = 0x370;
static constexpr size_t RESULT_INDEX_COUNT = 0x08;
static constexpr size_t RESULT_VERTEX_COUNT = 0x18;
/// The size of one vertex and one index in the game's buffers, in bytes.
static constexpr uint64_t VERTEX_SIZE = 0x38;
static constexpr uint64_t INDEX_SIZE = 2;

/// How often the counts are logged, in milliseconds.
static constexpr uint64_t LOG_INTERVAL_MS = 10000;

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
static atomic_ullong g_vertices, g_indices; ///< Of all of them together.
static atomic_ullong g_ticks; ///< How long all of them took together (wsmod_clock_ticks).

static uint64_t g_next_log_ms; ///< Main thread.

/// Replacement for FUN_140381970 (see GrowSquare): times the game's and counts what it made.
///
/// @param square  The square of ground, passed through.
/// @return What the game's returned.
static uint64_t grow_square_detour(uint8_t* square) {
    const int64_t start = wsmod_clock_ticks();
    const uint64_t returned = g_real_grow_square(square);
    const int64_t took = wsmod_clock_ticks() - start;
    const uint8_t* result = *(uint8_t* const*)(square + SQUARE_RESULT);
    const uint64_t vertices = *(const uint64_t*)(result + RESULT_VERTEX_COUNT);
    const uint64_t indices = *(const uint64_t*)(result + RESULT_INDEX_COUNT);
    if (vertices == 0) {
        return returned;
    }
    atomic_fetch_add(&g_grown, 1);
    if (vertices > WSMOD_SQUARE_GAME_VERTICES || indices > WSMOD_SQUARE_GAME_INDICES) {
        atomic_fetch_add(&g_beyond, 1);
    }
    atomic_fetch_add(&g_vertices, vertices);
    atomic_fetch_add(&g_indices, indices);
    atomic_fetch_add(&g_ticks, (uint64_t)took);
    return returned;
}

/// Checks the bytes, then hooks it.
void wsmod_square_log_start() {
    if (!wsmod_game_image_matches_pattern(GROW_SQUARE_RVA, GROW_SQUARE_START)) {
        wsmod_log("foliage: debug_log_squares: the job is not the build this knows, nothing is counted");
        return;
    }
    if (!wsmod_hook_install(GROW_SQUARE_RVA, (void*)grow_square_detour, (void**)&g_real_grow_square)) {
        wsmod_log("foliage: debug_log_squares: hook failed, nothing is counted");
    }
}

/// Takes the counts and starts them again from 0.
void wsmod_square_log_frame(const uint64_t now_ms) {
    if (now_ms < g_next_log_ms) {
        return;
    }
    g_next_log_ms = now_ms + LOG_INTERVAL_MS;
    const unsigned grown = atomic_exchange(&g_grown, 0);
    if (grown == 0) {
        return;
    }
    const unsigned beyond = atomic_exchange(&g_beyond, 0);
    const uint64_t vertices = atomic_exchange(&g_vertices, 0);
    const uint64_t indices = atomic_exchange(&g_indices, 0);
    const double took_ms = wsmod_clock_ms((int64_t)atomic_exchange(&g_ticks, 0));
    const double megabytes = (double)(vertices * VERTEX_SIZE + indices * INDEX_SIZE) / (1024.0 * 1024.0);
    wsmod_log("foliage: in 10 s, %u squares grown, %u of them beyond the game's limits; a square on average: %llu "
              "vertices, %llu indices, %.2f ms on a worker; all together %.1f MB",
              grown, beyond, (unsigned long long)(vertices / grown), (unsigned long long)(indices / grown),
              took_ms / grown, megabytes);
}
