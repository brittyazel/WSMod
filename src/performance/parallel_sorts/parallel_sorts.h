// parallel_sorts - two of the scene's per-frame list sorts, done without the game's job system
//
// Every frame the game sorts two of the scene's lists (FUN_140370f00, FUN_140371550) with its job-based list sort: a
// list of more than 64 items is cut into pieces sorted as jobs and merged as jobs, and every job takes the job system's
// one global lock several times (to be made, started, finished and freed, its waiters woken while the lock is held),
// so every thread of the game queues behind them: ~2,800 jobs a second in a busy city spot (counted 2026-12-19). Their
// comparisons are a few fields, so the jobs cost more than the sorting: scene_sort sorts each list whole on the calling
// thread with the game's own list sort, as the game does for a list of 64 items or fewer, in the same order. Measured
// in the busy city spot (ten 30 s windows on and off): 56.9 against 55.1 FPS (+3.3%).
//
// It also sorted the render queue's lists (queue_sort, FUN_1407c2470) until 2026-12-20: that sort's comparisons are
// costly (models' materials and textures through virtual calls, ~35,000 a frame in a city), and once job_signals and
// texture_jobs had quietened the job lock, the game's own sort, spread over its workers, did better. Measured that day:
// 55.6 against 56.4 FPS with the game sorting, and the main thread on the CPU 80.7% against 74.4% (queue_sort and the
// game's comparison it called were ~73 ms of every second of it). Removed; the render queue is the game's again.
//
// Off by default: experimental. The file wsmod\parallel_sorts_off leaves the sorts to the game while it is there,
// looked for once a second by the feature's own thread, which also logs the counts (debug_log_counts).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_SORTS_H
#define WSMOD_PARALLEL_SORTS_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_parallel_sorts_feature;

#endif
