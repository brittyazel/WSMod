// loader_jobs - the hooks that hand the texture loader light jobs, and the off switch
//
// Hooks (build 16042, each checked against the bytes it has), in as one:
//   FUN_1402aee80   the loader's header read (slot 3): marks the thread as in the texture loader while it runs
//   FUN_14019e010   makes an object job: light for a texture's making (work class C_140b61fd8), and for a file read
//                   (work class C_140b5ff20) made in the texture loader
//   FUN_14019dca0   makes a function job: light for the header and decode jobs when what they depend on is light
//   FUN_14019e200   reports a job's result: a light job's goes to it
// Which of them are light is job_choice's.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TEXTURE_JOBS_LOADER_JOBS_H
#define WSMOD_TEXTURE_JOBS_LOADER_JOBS_H

#include <stdint.h>

/// What was made since the last look (debug_log_counts).
typedef struct {
    uint32_t reads; ///< Reads of the header and of the data.
    uint32_t headers; ///< Header jobs.
    uint32_t decodes; ///< Decode jobs.
    uint32_t makings; ///< Textures' makings.
    uint32_t refused; ///< Jobs that would have depended on a light job but could not be light.
} WSModLoaderJobCounts;

/// Call first to check the game's functions. Changes nothing.
///
/// @return Whether they are the build this knows.
[[nodiscard]] bool wsmod_loader_jobs_known();

/// Call once, after wsmod_job_pool_start, to look at the off switch and put the hooks in.
///
/// @param counting  Whether to count for wsmod_loader_jobs_take_counts.
/// @return False if a hook cannot be made: then none is, and the jobs stay the game's.
[[nodiscard]] bool wsmod_loader_jobs_install(bool counting);

/// Call to learn whether the off switch is on: the file wsmod\texture_jobs_off is there.
///
/// @return It.
[[nodiscard]] bool wsmod_loader_jobs_off();

/// Call to read the counts and take them back to 0.
///
/// @return What was made since the last call.
[[nodiscard]] WSModLoaderJobCounts wsmod_loader_jobs_take_counts();

#endif
