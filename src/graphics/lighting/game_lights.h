// game_lights - the sun, the sky and the lamps shared out anew as the game hands them to its renderer
//
// Hooks five functions (build 16042). FUN_14025e8c0 writes a scene's sun and sky into the constants of every draw that
// lights with them: the scene, the grass and small plants, and the water. FUN_1402605a0 draws a lamp: it sizes the
// volume the lamp lights and writes its constants from one block. FUN_140262750 writes a scene's fog into the constants
// of whatever has it, see-through things and particles too. Each is given a copy of its block with the light shared out
// anew (light_balance), so nothing more is drawn, and the game's own are not touched. FUN_140390390 draws a lamp for
// one of the areas it lights, which says whether that is inside. FUN_140262160 lays a haze over the sky. See-through
// things and particles are lit by shaders that get the sun and sky another way: they keep the game's.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_GAME_LIGHTS_H
#define WSMOD_LIGHTING_GAME_LIGHTS_H

#include "light_balance.h"

/// Call from the feature's apply: checks the game's code and hooks the six functions, as one.
///
/// @return False if the game's code is not the build this knows or cannot be hooked (logged): the light stays the
///         game's.
[[nodiscard]] bool wsmod_game_lights_install();

/// Call on the thread that renders to set how the light is shared out from the next draw on.
///
/// @param balance  How, or nullptr for the game's own light.
void wsmod_game_lights_set(const WSModLightBalance* balance);

/// Call before a draw of a scene's haze to learn which haze it is: the game works out its constants just before.
///
/// @return True if it is (partly) the ordinary haze of the outdoors; false for a place's own fog and for haze indoors.
[[nodiscard]] bool wsmod_game_lights_haze_is_ordinary();

#endif
