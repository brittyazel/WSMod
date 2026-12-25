// sky_day - whether a sky has a day and a night (day_clock says which of them it is)
//
// Of the 336 skies with a sun that zones use, 241 have one mood, the same at any hour (a storm, a dungeon's, a place in
// space). A sun that went down over one of those would leave it as it was. What tells them is the sunlight, a list of
// colours by the hour: a sky with a day has another colour at noon than at midnight. It need not be brighter: the
// nights of Whitevale and Murkmire are as light as their days, but blue.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_SKY_DAY_H
#define WSMOD_GAME_SKY_DAY_H

#include <stdint.h>

/// Call to know it.
///
/// @param file  The sky's file, as the game has it in memory. Read safely: it may be half loaded.
/// @return True if it has.
[[nodiscard]] bool wsmod_sky_has_day(const uint8_t* file);

#endif
