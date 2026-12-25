// level_dispatch.c - the main thread's share of the level-by-level object update (see level_dispatch.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "level_dispatch.h"

#include "../../platform/clock.h"
#include "../../platform/game/image.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"
#include "../../utils/interval.h"

#include <windows.h>

#include <stdint.h>
#include <string.h>

/// The hand-off in FUN_140310730, build 16042: from `cmp [rdi + 0xa0], r12` (r12 = 1) to the instruction after the
/// inline call. rdi is the traversal object; the code after it reads rdi and the traversal's fields only.
static constexpr uint32_t HANDOFF_RVA = 0x3109ea;
static constexpr uint8_t HANDOFF_BYTES[] = {
        0x4c, 0x39, 0xa7, 0xa0, 0x00, 0x00, 0x00, // cmp [rdi + 0xa0], r12       (objects in this level)
        0x76, 0x1c, // jbe inline                   (one: run it here)
        0x48, 0x8b, 0x8f, 0x28, 0x02, 0x00, 0x00, // mov rcx, [rdi + 0x228]       (the job)
        0x48, 0x8b, 0x01, // mov rax, [rcx]
        0xff, 0x50, 0x58, // call [rax + 0x58]            (start it on the workers)
        0x48, 0x8b, 0x8f, 0x28, 0x02, 0x00, 0x00, // mov rcx, [rdi + 0x228]
        0x48, 0x8b, 0x01, // mov rax, [rcx]
        0xff, 0x50, 0x70, // call [rax + 0x70]            (wait for it, reset it)
        0xeb, 0x0a, // jmp after
        0x33, 0xd2, // inline: xor edx, edx
        0x48, 0x8b, 0xcf, // mov rcx, rdi
        0xe8, 0x57, 0x04, 0x00, 0x00, // call FUN_140310e70
    }; // after:
/// The update loop that each worker runs, FUN_140310e70.
static constexpr uint32_t UPDATE_LOOP_RVA = 0x310e70;

/// Offsets in the traversal object (FUN_140310730's rdi).
static constexpr size_t LEVEL_COUNT_OFFSET = 0xa0; // uint64_t: the objects in the current level
static constexpr size_t JOB_OFFSET = 0x228; // the job that runs the update loop on every worker

/// The job's methods, by their place in its vtable (C_140b5f830).
static constexpr size_t JOB_START_SLOT = 0x58 / 8; // FUN_1401c6f60
static constexpr size_t JOB_WAIT_SLOT = 0x70 / 8; // FUN_1401c73a0: waits until it is done, then resets it

/// FUN_140310e70: updates the current level's objects, taking them one at a time with an atomic counter until none
/// are left. Any number of threads may run it at once.
typedef void UpdateLoop(uint8_t* traversal);
/// A method of the job that takes only the job.
typedef void JobMethod(void* job);

static UpdateLoop* g_update_loop;
static bool g_log_levels;

/// Levels of up to this many objects run on the main thread alone, without waking the workers (the game's own
/// cutoff is 1). Updating 16 objects takes about as long as the two thread wake-ups a hand-off costs, and the
/// levels seen in play were either 15 objects or fewer or several hundred, so the big ones still go to the workers.
static constexpr uint64_t INLINE_ITEMS = 16;

/// What debug_log_levels counts between two log lines. Only the thread that runs the traversal writes it.
typedef struct {
    uint64_t levels; ///< Levels seen.
    uint64_t inline_runs; ///< Of those, run on the calling thread alone.
    uint64_t objects; ///< Objects in all levels.
    uint64_t by_size[6]; ///< Levels of 1, 2-3, 4-7, 8-15, 16-63, 64 or more objects.
    int64_t inline_ticks; ///< Time the levels run here alone took.
    int64_t own_ticks; ///< Of the levels handed to the workers: this thread's own share,
    int64_t wait_ticks; ///< and its wait for the workers to finish after it.
} LevelCounts;

static LevelCounts g_counts;
static WSModInterval g_counts_interval;

/// Counts one level, and logs and restarts the counts every 10 seconds.
///
/// @param objects   How many objects the level has.
/// @param ran_here  Whether it ran on the calling thread alone.
/// @param own       Ticks the calling thread spent running the level (alone, or its share of a handed-off one).
/// @param wait      Ticks it then waited for the workers; 0 for a level it ran alone.
static void count_level(const uint64_t objects, const bool ran_here, const int64_t own, const int64_t wait) {
    g_counts.levels++;
    *(ran_here ? &g_counts.inline_ticks : &g_counts.own_ticks) += own;
    g_counts.wait_ticks += wait;
    g_counts.inline_runs += ran_here ? 1 : 0;
    g_counts.objects += objects;
    const int bucket = objects < 2 ? 0 : objects < 4 ? 1 : objects < 8 ? 2 : objects < 16 ? 3 : objects < 64 ? 4 : 5;
    g_counts.by_size[bucket]++;
    uint64_t elapsed_ms;
    if (wsmod_interval_due(&g_counts_interval, GetTickCount64(), WSMOD_LOG_INTERVAL_MS, &elapsed_ms)) {
        const double seconds = (double)elapsed_ms / 1000.0;
        wsmod_log("job_workers: %.0f levels/s (%.0f on the main thread alone), %.1f objects a level; by size "
                  "1: %llu, 2-3: %llu, 4-7: %llu, 8-15: %llu, 16-63: %llu, 64+: %llu; the main thread's time a "
                  "second: %.1f ms on levels alone, %.1f ms on its share of the others, %.1f ms waiting for the "
                  "workers after it", (double)g_counts.levels / seconds, (double)g_counts.inline_runs / seconds,
                  (double)g_counts.objects / (double)g_counts.levels, g_counts.by_size[0], g_counts.by_size[1],
                  g_counts.by_size[2], g_counts.by_size[3], g_counts.by_size[4], g_counts.by_size[5],
                  wsmod_clock_ms(g_counts.inline_ticks) / seconds, wsmod_clock_ms(g_counts.own_ticks) / seconds,
                  wsmod_clock_ms(g_counts.wait_ticks) / seconds);
        memset(&g_counts, 0, sizeof g_counts);
    }
}

/// Runs one level in place of the game's hand-off: alone when it is small, otherwise on the workers with this
/// thread taking its share before it waits.
///
/// @param traversal  The traversal object (FUN_140310730's rdi).
static void run_level(uint8_t* traversal) {
    uint64_t objects;
    memcpy(&objects, traversal + LEVEL_COUNT_OFFSET, sizeof objects);
    const bool ran_here = objects <= INLINE_ITEMS;
    const int64_t start = g_log_levels ? wsmod_clock_ticks() : 0;
    int64_t own_done = start;
    if (ran_here) {
        g_update_loop(traversal);
    }
    else {
        void* job;
        memcpy(&job, traversal + JOB_OFFSET, sizeof job);
        JobMethod* const* methods = *(JobMethod* const* const*)job;
        methods[JOB_START_SLOT](job);
        g_update_loop(traversal); // this thread's share: the workers take what it has not
        own_done = g_log_levels ? wsmod_clock_ticks() : 0;
        methods[JOB_WAIT_SLOT](job);
    }
    if (g_log_levels) {
        const int64_t end = wsmod_clock_ticks();
        count_level(objects, ran_here, ran_here ? end - start : own_done - start, ran_here ? 0 : end - own_done);
    }
}

/// Writes the call to run_level over the hand-off.
bool wsmod_level_dispatch_install(const bool log_levels) {
    uint8_t* const handoff = wsmod_game_image_rva_to_ptr(HANDOFF_RVA, sizeof HANDOFF_BYTES);
    g_update_loop = (UpdateLoop*)wsmod_game_image_rva_to_ptr(UPDATE_LOOP_RVA, 1);
    if (!handoff || !g_update_loop || !wsmod_game_image_matches(HANDOFF_RVA, HANDOFF_BYTES, sizeof HANDOFF_BYTES)) {
        wsmod_log("job_workers: the object update's code is not the build this knows, its levels are left alone");
        return false;
    }
    g_log_levels = log_levels;

    // mov rcx, rdi; mov rax, run_level; call rax; jmp after; the rest is never reached
    uint8_t code[sizeof HANDOFF_BYTES];
    memset(code, 0xcc, sizeof code);
    const uint8_t head[] = {0x48, 0x89, 0xf9, 0x48, 0xb8};
    memcpy(code, head, sizeof head);
    const uint64_t target = (uint64_t)(uintptr_t)run_level;
    memcpy(code + sizeof head, &target, sizeof target);
    size_t at = sizeof head + sizeof target;
    code[at++] = 0xff; // call rax
    code[at++] = 0xd0;
    code[at++] = 0xeb; // jmp short to the byte after the hand-off
    code[at] = (uint8_t)(sizeof HANDOFF_BYTES - (at + 1));
    at++;
    static_assert(sizeof HANDOFF_BYTES - 17 <= 127, "the jump over the rest must be short");
    if (!wsmod_memory_write_code(handoff, code, sizeof code)) {
        wsmod_log("job_workers: could not write the object update's hand-off, its levels are left alone");
        return false;
    }
    wsmod_log("job_workers: object update: the main thread helps the workers, groups of up to %llu objects stay on it",
              (unsigned long long)INLINE_ITEMS);
    return true;
}
