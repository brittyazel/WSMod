// turned_plants.c - the list and the change of angles (see turned_plants.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "turned_plants.h"

#include <math.h>

/// How far an angle may be from the one listed, in radians, and still be it.
static constexpr float SAME_ANGLE = 0.001f;

/// How far a plant that always has one angle may turn from it to either side, in radians: 10 degrees.
static constexpr float SMALL_TURN = 0.17453293f;
/// How far the width of a range may be from that of a small turn and still be ours. The table has ranges of 0.349,
/// 0.00007 narrower than ours.
static constexpr float SAME_WIDTH = 0.00002f;

/// A plant that faces one way, or nearly.
typedef struct {
    uint16_t set_id; ///< Its set's number in WorldClutter.tbl.
    uint8_t plant; ///< Its place among the set's plants.
    WSModTurnRange game; ///< The table's angles.
} TurnedPlant;

/// The curls of WorldClutter.tbl (build 16042) that do not already face any direction: every one but the fourth of
/// set 362. Set 361's first column has no model, so its curls, in columns 2 and 4, are plants 0 and 2.
static const TurnedPlant TURNED_PLANTS[] = {
        {349, 0, {0.0f, 0.0f}},
        {349, 1, {0.0f, 0.0f}},
        {349, 2, {0.0f, 0.0f}},
        {349, 3, {0.0f, 0.0f}},
        {349, 4, {0.0f, 0.0f}},
        {361, 0, {-2.705f, -2.705f}},
        {361, 2, {-0.838f, 0.925f}},
        {362, 0, {0.0f, 0.0f}},
        {362, 1, {0.0f, 0.0f}},
        {362, 2, {0.0f, 0.0f}},
        {362, 4, {-3.124f, -2.182f}},
        {363, 0, {0.349f, -0.349f}},
        {363, 1, {0.349f, -0.349f}},
        {363, 2, {-0.349f, 0.349f}},
        {363, 3, {-0.349f, 0.349f}},
        {363, 4, {0.0f, 0.0f}},
        {363, 5, {0.0f, 0.0f}},
    };

/// Goes through the list, which is short.
bool wsmod_turned_plant(const uint32_t set_id, const size_t plant, WSModTurnRange* game) {
    for (size_t i = 0; i < sizeof TURNED_PLANTS / sizeof TURNED_PLANTS[0]; i++) {
        if (TURNED_PLANTS[i].set_id == set_id && TURNED_PLANTS[i].plant == plant) {
            *game = TURNED_PLANTS[i].game;
            return true;
        }
    }
    return false;
}

/// Tells whether two ranges are the same.
///
/// @param a  One.
/// @param b  The other.
/// @return True if both angles are.
static bool same_range(const WSModTurnRange a, const WSModTurnRange b) {
    return fabsf(a.from - b.from) < SAME_ANGLE && fabsf(a.to - b.to) < SAME_ANGLE;
}

/// Changes the one into the other, and nothing else.
bool wsmod_turned_range(const WSModTurnRange game, const bool any, WSModTurnRange* now) {
    const WSModTurnRange wanted = any ? WSMOD_TURN_ANY : game;
    const WSModTurnRange other = any ? game : WSMOD_TURN_ANY;
    if (!same_range(*now, other)) {
        return false;
    }
    *now = wanted;
    return true;
}

/// Tells ours by its width, which no range of the table has.
bool wsmod_loosened_range(const bool loose, WSModTurnRange* now) {
    const float width = now->to - now->from;
    const float middle = now->from + width / 2.0f;
    if (loose) {
        if (fabsf(width) >= SAME_ANGLE) {
            return false;
        }
        now->from = middle - SMALL_TURN;
        now->to = middle + SMALL_TURN;
        return true;
    }
    if (fabsf(width - 2.0f * SMALL_TURN) >= SAME_WIDTH) {
        return false;
    }
    now->from = middle;
    now->to = middle;
    return true;
}
