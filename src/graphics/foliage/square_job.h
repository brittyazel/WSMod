// square_job - the game's job that grows the plants of one square of ground, and what each part of the feature does as
// it starts, has placed its plants, and ends
//
// Build 16042. The main thread starts the job (FUN_140381300), which runs on a worker thread (FUN_140381970), and looks
// each frame whether it is done. In the job, the plants are placed first; then it makes room for all their points
// (FUN_140389e30, which only this job calls) and writes them. The main thread ends the job, or stops it before it is
// done (FUN_140383760). This has the hooks on all three:
//   start    kept_sets lowers densities for the call, placed_plants sets flags, wall_guard notes the solid things
//   placed   placed_plants turns plants and tips grass up, then wall_guard takes out what comes out of a wall
//   end      wall_guard lets go of the solid things
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_SQUARE_JOB_H
#define WSMOD_FOLIAGE_SQUARE_JOB_H

/// Call once at start-up: hooks the job.
///
/// @return False if the game's code is not the build this knows or cannot be hooked (logged): the density must then
///         stay the game's.
[[nodiscard]] bool wsmod_square_job_start();

#endif
