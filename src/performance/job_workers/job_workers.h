// job_workers - fewer worker threads for the game's job system
//
// The game's job system starts one worker thread per logical CPU that GetSystemInfo reports (at most 32), and every
// worker, and the main thread handing out jobs, takes the same spin lock to reach the job queue. With many CPUs
// they spend much of each frame spinning on it, more so at long view distances; on an 8-core, 16-thread CPU under
// Wine that was about a fifth of the main thread's time in the game's code. This makes the game start fewer
// workers, one per physical core by default. It also has the main thread take part in the game's level-by-level object
// update instead of waiting idle for the workers (level_dispatch), run the queued jobs it waits for (main_help), and
// sort the land's squares itself, without jobs (square_sorts).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_JOB_WORKERS_H
#define WSMOD_JOB_WORKERS_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. Its four parts (the worker count, level_dispatch, main_help, and
/// square_sorts) stand alone: one whose code is not the build it knows, or whose hook cannot be
/// installed, logs that and is left out.
extern const WSModFeature wsmod_job_workers_feature;

#endif
