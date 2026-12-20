// spin - waiting a moment for another thread, in a loop that reads what it waits for
//
// For waits that usually end within microseconds (another thread finishing one small piece of work): the first
// rounds only pause the CPU, so the wait ends as soon as the value changes; after that each round gives the rest of
// the time slice away, so a longer wait does not hold a core the other thread may need.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SPIN_H
#define WSMOD_SPIN_H

#include <stdint.h>

/// Call once in each round of a wait loop, after the value waited for was found not ready. Start `round` at 0 before
/// the loop.
///
/// @param round         The rounds so far; counted up.
/// @param pause_rounds  How many rounds only pause the CPU before each round yields (0: every round yields).
void wsmod_spin_wait(uint32_t* round, uint32_t pause_rounds);

#endif
