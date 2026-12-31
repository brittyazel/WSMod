// loot_pace - when autoloot asks for the loot that lies around
//
// Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOOT_PACE_H
#define WSMOD_LOOT_PACE_H

#include <stdint.h>

/// How long loot lies there before it is asked for, in milliseconds: it is seen to drop, and what falls together is
/// taken together.
#define WSMOD_LOOT_DELAY_MS 500.0
/// How long to wait before asking again for loot that is still there; twice as long each time.
#define WSMOD_LOOT_AGAIN_MS 1000.0
/// The longest it gets: some loot cannot be taken, and each time makes a sound.
#define WSMOD_LOOT_LONGEST_MS 30000.0

/// Where it stands. Start from a zeroed one.
typedef struct {
    bool is_offered; ///< There was loot to take the last time.
    uint64_t count; ///< How many pieces the game knew of then.
    uint32_t asks; ///< How often the same loot was asked for.
    double next_ms; ///< When to ask.
    double wait_ms; ///< How long to wait after that.
} WSModLootPace;

/// Call in each frame.
///
/// @param pace        Where it stands.
/// @param is_offered  Whether there is loot that may be asked for.
/// @param count       How many pieces of loot the game knows of, whether they can be taken or not.
/// @param now_ms      The time, in milliseconds.
/// @return True if it is to be asked for now.
[[nodiscard]] bool wsmod_loot_pace(WSModLootPace* pace, bool is_offered, uint64_t count, double now_ms);

/// Call to learn whether loot is as good as taken, so that the player need not be told of it: it was not asked for in
/// vain a few times.
///
/// @param pace  Where it stands.
/// @return True if so, and where there is no loot.
[[nodiscard]] static inline bool wsmod_loot_pace_is_quick(const WSModLootPace* pace) {
    static constexpr uint32_t IN_VAIN = 3; // about 3.5 seconds after it fell
    return pace->asks < IN_VAIN;
}

#endif
