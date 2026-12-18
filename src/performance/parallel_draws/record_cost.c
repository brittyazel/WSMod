// record_cost.c - adding up and logging what recording costs (see record_cost.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "record_cost.h"

#include "game_locks.h"
#include "state_maps.h"

#include "../../platform/log.h"

#include <windows.h>

#include <stdio.h>

/// Adds `more` to `sum`.
static void add_lock_cost(WSModLockCost* sum, const WSModLockCost* more) {
    sum->taken += more->taken;
    sum->shared += more->shared;
    sum->waited += more->waited;
    sum->wait_ticks += more->wait_ticks;
}

/// Logs `cost`'s sums over `elapsed_ms`, then starts it again.
static void log_and_restart(WSModRecordCost* cost, const uint64_t now, const uint64_t elapsed_ms) {
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    const double loops = (double)cost->loops;
    const double ms = 1000.0 / (double)frequency.QuadPart / loops;
    wsmod_log("parallel_draws: %.0f %s/s, %.0f %s each on %.1f threads; each: state %.3f ms, recording %.3f ms "
              "(threads awake after %.3f ms, the main thread's share %.3f ms, the slowest done after %.3f ms), "
              "playing back %.3f ms; constants not handed out: %llu",
              loops * 1000.0 / (double)elapsed_ms, cost->forks, (double)cost->call_count / loops, cost->calls,
              (double)cost->recorders / loops, (double)cost->state_ticks * ms, (double)cost->record_ticks * ms,
              (double)cost->wake_ticks * ms, (double)cost->main_ticks * ms, (double)cost->slowest_ticks * ms,
              (double)cost->play_ticks * ms, (unsigned long long)cost->failures);
    wsmod_log("parallel_draws: %s, each: the fastest thread done after %.3f ms; state-object maps' lock taken shared "
              "%.1f times, exclusive %.1f times, waited for %.1f times, %.3f ms waiting; game_locks' lock taken %.1f "
              "times, waited for %.1f times, %.3f ms waiting",
              cost->forks, (double)cost->fastest_ticks * ms, (double)cost->maps.shared / loops,
              (double)cost->maps.taken / loops, (double)cost->maps.waited / loops,
              (double)cost->maps.wait_ticks * ms, (double)cost->game.taken / loops, (double)cost->game.waited / loops,
              (double)cost->game.wait_ticks * ms);
    char shares[512] = "";
    size_t used = 0;
    for (size_t i = 0; i < WSMOD_MAX_RECORDERS && used < sizeof shares; i++) {
        if (cost->share_calls[i] == 0 && cost->share_ticks[i] == 0) {
            continue; // not used (slot 0 records calls, or draws beside the recording)
        }
        const int n = snprintf(shares + used, sizeof shares - used, "%s%.1f/%.0f/%.3f", used ? ", " : "",
                               (double)cost->share_calls[i] / loops, (double)cost->share_weight[i] / loops,
                               (double)cost->share_ticks[i] * ms);
        used += n > 0 ? (size_t)n : sizeof shares;
    }
    wsmod_log("parallel_draws: %s, each thread's share (calls/weight/ms, the main thread's first): %s", cost->forks,
              shares);
    const WSModRecordCost kept = {.forks = cost->forks, .calls = cost->calls, .on = cost->on, .since_ms = now};
    *cost = kept;
}

void wsmod_record_cost_add(WSModRecordCost* cost, const WSModForkReport* report) {
    if (!cost->on) {
        return;
    }
    cost->loops++;
    cost->call_count += report->calls;
    cost->recorders += report->recorders;
    cost->failures += report->failures;
    cost->state_ticks += report->forked - report->start;
    cost->record_ticks += report->recorded - report->forked;
    cost->play_ticks += report->end - report->recorded;
    int64_t first_awake = report->recorders > 1 ? INT64_MAX : report->forked;
    int64_t last_done = report->forked;
    int64_t first_done = INT64_MAX;
    for (size_t i = 0; i < report->recorders; i++) {
        if (i > 0 && report->began[i] < first_awake) {
            first_awake = report->began[i];
        }
        if (report->ended[i] > last_done) {
            last_done = report->ended[i];
        }
        if (report->ended[i] < first_done) {
            first_done = report->ended[i];
        }
        cost->share_calls[i] += report->shares[i].end - report->shares[i].first;
        cost->share_weight[i] += report->shares[i].weight;
        cost->share_ticks[i] += report->ended[i] - report->began[i];
    }
    cost->wake_ticks += first_awake - report->forked;
    cost->main_ticks += report->ended[0] - report->began[0];
    cost->slowest_ticks += last_done - report->forked;
    cost->fastest_ticks += first_done - report->forked;
    WSModLockCost lock;
    wsmod_state_maps_take_cost(&lock);
    add_lock_cost(&cost->maps, &lock);
    wsmod_game_locks_take_cost(&lock);
    add_lock_cost(&cost->game, &lock);

    const uint64_t now = GetTickCount64();
    if (cost->since_ms == 0) {
        cost->since_ms = now;
    }
    if (now - cost->since_ms >= 10000) {
        log_and_restart(cost, now, now - cost->since_ms);
    }
}
