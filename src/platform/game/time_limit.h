// time_limit - a time limit of the game's: how long a wait may last, or a loading screen has to
//
// The game hands one to whatever may have to wait: the wait for a job, the readiness check of something that loads. It
// asks how much is left of it with a function of its own, which also marks one that has run out. For what works with
// the game's waits: what they need of that code (build 16042), written down once. Each checks the function's first
// bytes itself, before it changes anything.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_TIME_LIMIT_H
#define WSMOD_GAME_TIME_LIMIT_H

#include <stddef.h>
#include <stdint.h>

/// A time limit. The game often sets only `ms`, where the rest is not read: at 0 and below.
typedef struct {
    int32_t ms; ///< How long; 0: none is left, only look; negative: no limit.
    uint32_t unused;
    int64_t from; ///< When it began: the performance counter's ticks since WSMOD_FIRST_TICK_RVA's.
} WSModGameTimeLimit;

static_assert(sizeof(WSModGameTimeLimit) == 16 && offsetof(WSModGameTimeLimit, from) == 8, "the game's time limit");

/// FUN_14001c520: tells how much is left of a time limit. One that has run out it sets to 0 ms.
///
/// @param limit  The limit.
/// @return The milliseconds left; 0: none; -1: it has no end.
typedef int32_t WSModGameTimeLeft(WSModGameTimeLimit* limit);
constexpr uint32_t WSMOD_TIME_LEFT_RVA = 0x1c520;
#define WSMOD_TIME_LEFT_START "40 53 48 83 EC 20 83 39 00 48 8B D9 7D 09 83 C8 FF"

/// The performance counter's ticks (an int64) that the game counts its times from.
constexpr uint32_t WSMOD_FIRST_TICK_RVA = 0xc87988;

#endif
