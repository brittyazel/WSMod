// work_log.c - counting and logging the main thread's part in the game's jobs (see work_log.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "work_log.h"

#include "../../platform/clock.h"
#include "../../platform/log.h"
#include "../../utils/interval.h"

#include <windows.h>

#include <stdint.h>
#include <string.h>

/// A level is counted with the first of these it is smaller than, or with the last group.
static constexpr uint32_t BUCKETS_END[] = {2, 4, 8, 16, 64};

/// What is counted between two logs.
typedef struct {
    uint64_t levels; ///< Levels of the object update.
    uint64_t inline_runs; ///< Of those, run on the main thread alone.
    uint64_t objects; ///< Objects in all levels.
    uint64_t by_size[6]; ///< Levels of 1, 2-3, 4-7, 8-15, 16-63, 64 or more objects.
    int64_t inline_ticks; ///< Time the levels run on the main thread alone took.
    int64_t own_ticks; ///< Of the levels handed to the workers: the main thread's own share,
    int64_t wait_ticks; ///< and its wait for the workers to finish after it.
    uint64_t waits_helped; ///< Job waits in which it ran instances.
    uint64_t instances; ///< Instances it ran,
    uint64_t instances_awaited; ///< of them, the awaited job's own,
    int64_t instance_ticks; ///< and their time.
} WorkCounts;

static bool g_on;
static WorkCounts g_counts;
static WSModInterval g_interval;

/// Sets g_on.
void wsmod_work_log_start() {
    g_on = true;
}

/// Returns g_on.
bool wsmod_work_log_on() {
    return g_on;
}

/// Adds the level to the counts.
void wsmod_work_log_level(const uint64_t objects, const bool ran_here, const int64_t own, const int64_t wait) {
    g_counts.levels++;
    g_counts.objects += objects;
    g_counts.wait_ticks += wait;
    if (ran_here) {
        g_counts.inline_runs++;
        g_counts.inline_ticks += own;
    }
    else {
        g_counts.own_ticks += own;
    }
    size_t bucket = 0;
    while (bucket < sizeof BUCKETS_END / sizeof BUCKETS_END[0] && objects >= BUCKETS_END[bucket]) {
        bucket++;
    }
    g_counts.by_size[bucket]++;
}

/// Adds the instance to the counts.
void wsmod_work_log_instance(const bool awaited, const int64_t ticks) {
    g_counts.instances++;
    g_counts.instances_awaited += awaited;
    g_counts.instance_ticks += ticks;
}

/// Adds the wait to the counts.
void wsmod_work_log_helped_wait() {
    g_counts.waits_helped++;
}

/// Logs one line for the levels and one for the waits, each a second.
void wsmod_work_log_tick() {
    uint64_t elapsed_ms;
    if (!g_on || !wsmod_interval_due(&g_interval, GetTickCount64(), WSMOD_LOG_INTERVAL_MS, &elapsed_ms)) {
        return;
    }
    const WorkCounts* const counts = &g_counts;
    const double seconds = (double)elapsed_ms / 1000.0;
    const double level_objects = counts->levels ? (double)counts->objects / (double)counts->levels : 0.0;
    wsmod_log("job_workers: %.0f levels/s (%.0f on the main thread alone), %.1f objects a level; by size 1: %llu, "
              "2-3: %llu, 4-7: %llu, 8-15: %llu, 16-63: %llu, 64+: %llu; the main thread's time a second: %.1f ms on "
              "levels alone, %.1f ms on its share of the others, %.1f ms waiting for the workers after it",
              (double)counts->levels / seconds, (double)counts->inline_runs / seconds, level_objects,
              counts->by_size[0], counts->by_size[1], counts->by_size[2], counts->by_size[3], counts->by_size[4],
              counts->by_size[5], wsmod_clock_ms(counts->inline_ticks) / seconds,
              wsmod_clock_ms(counts->own_ticks) / seconds, wsmod_clock_ms(counts->wait_ticks) / seconds);
    wsmod_log("job_workers: the main thread helped in %.0f job waits/s: ran %.0f job instances/s (%.0f of the awaited "
              "jobs), %.1f ms a second", (double)counts->waits_helped / seconds, (double)counts->instances / seconds,
              (double)counts->instances_awaited / seconds, wsmod_clock_ms(counts->instance_ticks) / seconds);
    memset(&g_counts, 0, sizeof g_counts);
}
