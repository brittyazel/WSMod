// turned_plants - the grass and small plants that all face one way in the game
//
// A plant's turn is a random one between two angles that WorldClutter.tbl gives for it. For most plants that is any
// direction, but for the small curls of Celestion both angles are the same, or close: a whole field of them faces one
// way, and as each is a single flat picture, the field is hardly there when seen along it. This lists them, with the
// angles the table has, so that they can be given any direction and get the game's back.
//
// Much of the game's grass has one angle too. It is meant to lie one way, as if the wind went over it, but each tuft is
// turned exactly like the next. Any plant with a single angle, other than the curls, gets a small turn to either side
// of it. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_TURNED_PLANTS_H
#define WSMOD_FOLIAGE_TURNED_PLANTS_H

#include <stddef.h>
#include <stdint.h>

/// The angles a plant is turned between, in radians, as the game keeps them in a plant's entry.
typedef struct {
    float from;
    float to;
} WSModTurnRange;

/// Any direction: once around.
constexpr WSModTurnRange WSMOD_TURN_ANY = {.from = 0.0f, .to = 6.2831853f};

/// Call to find out whether a plant is one that is to face any direction.
///
/// @param set_id  Its set's number in WorldClutter.tbl.
/// @param plant   Its place among the set's plants as the game loads them: a column without a model takes none.
/// @param game    Receives the angles the table has for it, if so.
/// @return True if so.
[[nodiscard]] bool wsmod_turned_plant(uint32_t set_id, size_t plant, WSModTurnRange* game);

/// Call with the angles a listed plant has now to get those it should have.
///
/// @param game  The angles the table has for it.
/// @param any   True to have it face any direction, false for the game's angles.
/// @param now   Its angles; receives the new ones if they change.
/// @return True if they changed. Angles that are neither the table's nor ours are left alone: the plant is then not
///         the one that was listed.
[[nodiscard]] bool wsmod_turned_range(WSModTurnRange game, bool any, WSModTurnRange* now);

/// Call with the angles of a plant that is not listed, to let it turn a little if it always has the same one, or to
/// undo that.
///
/// @param loose  True to let it turn, false for the game's one angle.
/// @param now    Its angles; receives the new ones if they change.
/// @return True if they changed. A plant that the game turns, however little, is left alone.
[[nodiscard]] bool wsmod_loosened_range(bool loose, WSModTurnRange* now);

#endif
