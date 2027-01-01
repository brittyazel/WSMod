// game_lights - the sun, the sky, and the lamps shared out anew before anything is lit with them
//
// Hooks four functions (build 16042). FUN_140262c40 turns a scene's sun and sky into the camera's space once a frame,
// and a room's with a light of its own. All that is drawn reads what it leaves, so the light is shared out anew right
// there (light_balance): for what is solid, what is seen through, and particles alike. The game makes it anew from the
// sky in each frame. FUN_1402605a0 draws a lamp: it sizes the volume the lamp lights and writes its constants from one
// block, and is given a changed copy. FUN_140390390 draws a lamp for one of the areas of a scene, which says whether
// that is inside. FUN_140262160 lays a haze over the sky. What the skies say of the day and of their paint comes from
// world_skies.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_GAME_LIGHTS_H
#define WSMOD_LIGHTING_GAME_LIGHTS_H

#include "light_balance.h"

/// Call from the feature's apply: checks the game's code and hooks the four functions, as one.
///
/// @return False if the game's code is not the build this knows or cannot be hooked (logged): the light stays the
///         game's.
[[nodiscard]] bool wsmod_game_lights_install();

/// Call on the thread that renders to set how the light is shared out from the next frame on.
///
/// @param balance  How, or nullptr for the game's own light.
void wsmod_game_lights_set(const WSModLightBalance* balance);

/// Call to learn how much of a day it is outdoors, as the lights were last shared out by (world_skies has it). Whatever
/// else goes by day and night asks here, so that all of it does alike.
///
/// @return 0 at night to 1 by day; 0 while the outdoors of this world was not lit yet.
[[nodiscard]] float wsmod_game_lights_day();

#endif
