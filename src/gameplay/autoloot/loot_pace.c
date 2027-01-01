// loot_pace.c - the waits between two asks (see loot_pace.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "loot_pace.h"

#include <math.h>

/// Waits a little for new loot, and longer and longer for what stays.
bool wsmod_loot_pace(WSModLootPace* pace, const bool is_offered, const uint64_t count, const double now_ms) {
    if (!is_offered) {
        pace->is_offered = false;
        pace->asks = 0;
        return false;
    }
    if (!pace->is_offered) {
        pace->is_offered = true;
        pace->count = count;
        pace->next_ms = now_ms + WSMOD_LOOT_DELAY_MS;
        pace->wait_ms = WSMOD_LOOT_AGAIN_MS;
        return false;
    }
    if (count != pace->count) {
        // something new may be among it
        pace->count = count;
        pace->asks = 0;
        pace->next_ms = fmin(pace->next_ms, now_ms + WSMOD_LOOT_DELAY_MS);
        pace->wait_ms = WSMOD_LOOT_AGAIN_MS;
    }
    if (now_ms < pace->next_ms) {
        return false;
    }
    pace->asks++;
    pace->next_ms = now_ms + pace->wait_ms;
    pace->wait_ms = fmin(pace->wait_ms * 2.0, WSMOD_LOOT_LONGEST_MS);
    return true;
}
