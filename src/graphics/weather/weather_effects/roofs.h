// roofs - the map of what the rain falls on around the player, made from the game's solid things and its ground
//
// The game keeps for each square of ground of 32 m what stands on it, and of each thing the solid parts, buildings and
// what is in them included (platform/game/solid_things), and the ground itself (platform/game/ground_shape). That does not depend on where the camera is, so a roof is
// there also for one who stands under it. While it rains the map (roof_map) is made anew as the player moves, and now
// and then where they stand, as things load and doors open.
//
// At most one square a frame, on a thread of its own: the main thread notes what is solid there, the thread puts it on
// the map, and at the end of the frame it stops wherever it is and goes on in the next. So nothing of the game's is held
// past a frame, as it must not be when the game takes a world down, and no frame waits for the thread: that took up to
// 5 ms near large buildings, with a map every few seconds.
//
// Every call is on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WEATHER_ROOFS_H
#define WSMOD_WEATHER_ROOFS_H

#include "roof_map.h"

#include <stdint.h>

/// Call from the feature's apply.
///
/// @return False if the game's solid things are not known or there is no thread (logged): there is never a map.
[[nodiscard]] bool wsmod_roofs_start();

/// Call once in each frame in which it may rain, as early as can be, after which wsmod_roofs_frame_end has to be called in the same frame:
/// goes on with the map.
///
/// @param scene   The world's scene.
/// @param player  Where the player stands, in the world.
/// @param slant   How far rain moves along x and z while it falls a meter.
/// @param now_ms  The time now, in milliseconds (GetTickCount64).
void wsmod_roofs_work(const uint8_t* scene, const float player[3], const float slant[2], uint64_t now_ms);

/// Call at the end of each frame: has the thread stop, and lets go of what it used.
void wsmod_roofs_frame_end();

/// Call to get the map.
///
/// @param version  Receives a number that is another for each map. May be nullptr.
/// @return The last whole one, until the next wsmod_roofs_frame_end; nullptr if there is none for where the player is.
[[nodiscard]] const WSModRoofMap* wsmod_roofs_map(uint32_t* version);

/// Call for the log: how much of the main thread's time it took since the last call.
///
/// @param maps  Receives how many maps were made since then.
/// @return The time, in milliseconds.
[[nodiscard]] double wsmod_roofs_took_ms(unsigned* maps);

#endif
