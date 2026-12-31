// right_icons - which of the game's icons shows a helmet as it looks when worn. Pure C (host-testable).
//
// The game has about 20 icons for ordinary helmets. Most were drawn after one of its helmets, but its tables give them
// to others as well, seemingly at random: a gas mask has the icon of a helmet with a visor. The list has the helmets of
// which there is an icon that shows them, each compared with its model by eye. The others are left as they are.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ITEM_ICONS_RIGHT_ICONS_H
#define WSMOD_ITEM_ICONS_RIGHT_ICONS_H

#include <stdint.h>
#include <uchar.h>

/// Call with what an item looks like and the icon the game has for it.
///
/// @param display  The item's look: a row of the game's ItemDisplay table.
/// @param icon     The name of its icon, as in the game's tables; nullptr for none.
/// @return The name of the icon it should have, which stays valid; nullptr to leave it as it is: there is none that
///         shows it, it has that one already, or it has one that is not among those for ordinary helmets.
[[nodiscard]] const char16_t* wsmod_item_icons_right(uint32_t display, const char16_t* icon);

#endif
