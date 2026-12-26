// game_setting - reads the game's settings, the player's choices for its graphics and the like
//
// The game has an object for each, with its name and a value for each level of quality. They are there from the start,
// while what a scene has of them is only once that is drawn.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_GAME_SETTING_H
#define WSMOD_GAME_GAME_SETTING_H

#include <stdint.h>

/// A setting's object in the game.
typedef struct WSModGameSetting WSModGameSetting;

/// Call during startup to find a setting.
///
/// @param rva   Where its object is.
/// @param name  Its name, as the game has it.
/// @return It, or nullptr if there is none of that name: the game is not the build this knows.
[[nodiscard]] const WSModGameSetting* wsmod_game_setting(uint32_t rva, const uint16_t* name);

/// Call to read what it is set to.
///
/// @param setting  The setting, one of a number; can be nullptr.
/// @return Its value for the level that is set, or 0 if it is not known.
[[nodiscard]] float wsmod_game_setting_number(const WSModGameSetting* setting);

#endif
