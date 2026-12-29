// interval.h - something done once every so often (a debug log's sums, say), measured by a clock the caller reads
//
// The caller passes the time now on each call, so this needs no clock of its own and is host-testable. Lives in
// src/utils/, so it depends on nothing else in the project.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_INTERVAL_H
#define WSMOD_INTERVAL_H

#include <stdint.h>

/// How often the debugging logs give their counts and times, in milliseconds. One for all, so that lines of several
/// features are of the same time.
constexpr uint32_t WSMOD_LOG_INTERVAL_MS = 10000;
static_assert(WSMOD_LOG_INTERVAL_MS == 10000, "many of the lines say: in 10 s");

/// An interval: zero it to start.
typedef struct {
    bool started;
    uint64_t since_ms; ///< When the current interval began.
} WSModInterval;

/// Call each time there is something to count: the first call starts the interval. Once `period_ms` have passed since
/// it began, the next call returns true, gives the time that passed in `elapsed_ms`, and starts the next interval.
///
/// @param interval    The interval.
/// @param now_ms      The time now, in milliseconds (GetTickCount64, say).
/// @param period_ms   How long an interval lasts.
/// @param elapsed_ms  Receives how long the interval that ended lasted, when it returns true. May be nullptr.
/// @return True when an interval ended: the caller does its once-an-interval work now.
[[nodiscard]] bool wsmod_interval_due(WSModInterval* interval, uint64_t now_ms, uint64_t period_ms,
                                      uint64_t* elapsed_ms);

#endif
