// correct_icons - which of the game's icons shows a piece of armor or a weapon as it looks. Pure C (host-testable).
//
// For ordinary gear the game has about 20 icons for each part of the body and a few for each kind of weapon. Many were
// drawn after one of its models, but its tables give them to others as well, seemingly at random: a gas mask has the
// icon of a helmet with a visor, and some boots that of pants. The list has the models of which there is an icon that
// shows them, each compared by eye from the side its icon shows, and the looks some items of which have the icon of
// another part of the body. The icons of costumes and sets are used too: many are of the shape of an ordinary piece. A
// model has the same icon in all its colors, unless there is one for each. All else is left as it is, also what has the
// shape of a costume but not its picture, like plain pants and those with a skeleton on them.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ITEM_ICONS_CORRECT_ICONS_H
#define WSMOD_ITEM_ICONS_CORRECT_ICONS_H

#include <stdint.h>
#include <uchar.h>

/// Call with what an item looks like and the icon the game has for it.
///
/// @param display  The item's look: a row of the game's ItemDisplay table.
/// @param icon     The name of its icon, as in the game's tables; nullptr for none.
/// @return The name of the icon it should have, which stays valid; nullptr to leave it as it is: there is none that
///         shows it, it has that one already, it has one that is not among those for ordinary gear, or it has a
///         helmet's and looks like something else (a mask with the look of a glove).
[[nodiscard]] const char16_t* wsmod_item_icons_correct(uint32_t display, const char16_t* icon);

#endif
