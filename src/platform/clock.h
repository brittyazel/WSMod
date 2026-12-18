// clock - the performance counter, for timing what WSMod does
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CLOCK_H
#define WSMOD_CLOCK_H

#include <stdint.h>

/// Call to read the performance counter.
///
/// @return Its ticks now.
[[nodiscard]] int64_t wsmod_clock_ticks();

/// Call to turn a number of the counter's ticks (a time between two wsmod_clock_ticks) into milliseconds.
///
/// @param ticks  The ticks.
/// @return The milliseconds.
[[nodiscard]] double wsmod_clock_ms(int64_t ticks);

#endif
