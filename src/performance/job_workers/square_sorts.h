// square_sorts - the game's sorts of the land's squares, done without its job system
//
// For each view the game sorts the squares of land within the view distance from near to far (FUN_140371550), and once
// a picture the pieces of the far land (FUN_140370f00). It cuts a list of more than 64 into pieces that are sorted as
// jobs and merged as jobs, and each job takes the job system's one lock several times. They compare a few numbers, so
// for lists of this length the jobs cost more than the sorting. A shorter list both sort whole, on the thread that asks
// and in the same order: this takes out the jump that passes that by for a longer one.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_JOB_WORKERS_SQUARE_SORTS_H
#define WSMOD_JOB_WORKERS_SQUARE_SORTS_H

/// Call once, from the feature's apply, to have both lists sorted whole. Checks the game's bytes first: nothing is
/// changed if the code is not the build this knows. Either way it says so in the log.
void wsmod_square_sorts_install();

#endif
