// level_dispatch - the main thread's share of the game's level-by-level object update
//
// Each frame the game updates its scene objects in levels (an object's level is how deep it hangs in its parent
// chain: parents go first). For each level with more than one object, FUN_140310730 starts a job that runs the
// update loop (FUN_140310e70) once on every worker, and the main thread waits, idle, until they finish: two thread
// wake-ups (the workers', then its own) for every level, hundreds of times a second. That loop takes its objects
// one at a time with an atomic counter, so any number of threads can run it together; the game already runs it on
// the main thread alone for a level of one object. This replaces the hand-off so the main thread runs the loop as
// well (the workers find what it left), and runs it alone, without waking the workers, for levels of up to 16
// objects.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_JOB_WORKERS_LEVEL_DISPATCH_H
#define WSMOD_JOB_WORKERS_LEVEL_DISPATCH_H

/// Call once, from the feature's apply, to replace the hand-off in FUN_140310730. Checks the game's bytes first.
///
/// @param log_levels  Every 10 seconds, log how many levels there were, by size, and how they ran.
/// @return False if the game's code is not the build this knows or the write failed: nothing is changed then. Either
///         way it says so in the log.
[[nodiscard]] bool wsmod_level_dispatch_install(bool log_levels);

#endif
