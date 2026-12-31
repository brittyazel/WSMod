// icon_name - looking for a piece in the name of an icon. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ITEM_ICONS_ICON_NAME_H
#define WSMOD_ITEM_ICONS_ICON_NAME_H

#include <uchar.h>

/// Call to tell icons apart: the game's tables have their names with and without "IconSprites:" in front.
///
/// @param name   The name.
/// @param piece  The piece, not empty.
/// @return True if the name has it in it. Capitals count.
[[nodiscard]] bool wsmod_icon_name_has(const char16_t* name, const char16_t* piece);

#endif
