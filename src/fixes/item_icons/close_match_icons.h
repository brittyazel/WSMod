// close_match_icons - for gear that none of the game's icons shows, one of the same kind. Pure C (host-testable).
//
// Unlike the icons of correct_icons, these do not show the thing itself, only what sort of thing it is: a hood with a
// breathing mask gets another such hood, not goggles; a breastplate gets a breastplate, not a shirt; and a psyblade
// gets one with as many blades. They are kept apart from those as they are a matter of judgment.
//
// An icon is only changed if it shows something of another kind than the thing is: a closed helmet with the icon of
// another closed helmet keeps it. What has the shape of no icon, such as helmets with large horns, or is between two
// kinds is not in the list. Neither are guns, pistols, resonators, and swords: their icons are of the right kind.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ITEM_ICONS_CLOSE_MATCH_ICONS_H
#define WSMOD_ITEM_ICONS_CLOSE_MATCH_ICONS_H

#include <stdint.h>
#include <uchar.h>

/// Call with what an item looks like and the icon the game has for it, if correct_icons knows none.
///
/// @param display  The item's look: a row of the game's ItemDisplay table.
/// @param icon     The name of its icon, as in the game's tables; nullptr for none.
/// @return The name of the icon that comes closest, which stays valid; nullptr to leave it as it is: the look is not in
///         the list, or the icon shows the right kind already, or it is not among those for ordinary gear.
[[nodiscard]] const char16_t* wsmod_item_icons_close_match(uint32_t display, const char16_t* icon);

#endif
