// scenery_age - how old the scenery map may get (see shadow_characters). Pure C (host-testable).
//
// The scenery map is drawn only in the frames that use the game's map again (reuse_rule). At a low frame rate or with
// the camera turning fast there are none, so after a while one is asked for. And where none comes at all (the reuse is
// switched off, or nothing near the player casts a shadow) what the map holds must be forgotten: its shadows would stay
// where the player was.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SCENERY_AGE_H
#define WSMOD_SCENERY_AGE_H

#include "reuse_rule.h"

#include <stdint.h>

/// How old the map may get before a frame that draws it is asked for,
constexpr uint64_t WSMOD_SCENERY_ASK_MS = 100;
/// and before it is asked for even if the camera turned or moved far.
constexpr uint64_t WSMOD_SCENERY_INSIST_MS = 300;
/// The map is forgotten once it is older than this,
constexpr uint64_t WSMOD_SCENERY_FORGET_MS = 600;
/// and the game drew its own map more often than this since (one long frame does not make it old).
constexpr unsigned WSMOD_SCENERY_FORGET_MAPS = 8;

/// What is remembered: zero it to start.
typedef struct {
    uint64_t drawn_ms; ///< When the map was last drawn,
    uint64_t asked_ms; ///< and when a frame asked for was last given.
    unsigned maps_since; ///< How often the game drew its own map since the scenery's was drawn.
} WSModSceneryAge;

/// Call when the scenery map was drawn.
///
/// @param age     What it remembers.
/// @param now_ms  The time now, in milliseconds.
void wsmod_scenery_age_drawn(WSModSceneryAge* age, uint64_t now_ms);

/// Call when a frame that was asked for is given: if it cannot draw the map, the next is not asked for at once.
///
/// @param age     What it remembers.
/// @param now_ms  The time now.
void wsmod_scenery_age_given(WSModSceneryAge* age, uint64_t now_ms);

/// Call to learn whether a frame that uses the game's map again is wanted.
///
/// @param age     What it remembers.
/// @param now_ms  The time now.
/// @return What to ask reuse_rule.
[[nodiscard]] WSModShadowReuseWish wsmod_scenery_age_wish(const WSModSceneryAge* age, uint64_t now_ms);

/// Call each time the game draws its own map.
///
/// @param age     What it remembers.
/// @param now_ms  The time now.
/// @return True if what the scenery map holds is too old to be shown.
[[nodiscard]] bool wsmod_scenery_age_map_drawn(WSModSceneryAge* age, uint64_t now_ms);

#endif
