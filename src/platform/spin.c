// spin.c - waiting a moment for another thread (see spin.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "spin.h"

#include <windows.h>

/// Pauses the CPU (YieldProcessor) for the first `pause_rounds` rounds, then gives the time slice away
/// (SwitchToThread).
void wsmod_spin_wait(uint32_t* round, const uint32_t pause_rounds) {
    if (*round < pause_rounds) {
        (*round)++;
        YieldProcessor();
    }
    else {
        SwitchToThread();
    }
}
