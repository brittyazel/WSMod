// terrain - the terrain's draws, recorded on the recorders
//
// The terrain loop (FUN_1403613f0, build 16042) sets up the terrain's state, then calls the tile draw
// (FUN_140383920) for each tile in view; it runs once a frame, so it is also where the feature checks each frame
// whether it may record (game_renderer). While it runs, each tile draw is only noted; after it, the tiles are shared
// out among the recorders, recorded and played back. Too few to share out, or while the scene's tile callback is
// set (code this does not know), they are drawn here as the game would have.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_TERRAIN_H
#define WSMOD_PARALLEL_DRAWS_TERRAIN_H

#include "../../platform/hook.h"

/// Call once, from the feature's apply, before installing.
///
/// @return False if the terrain loop or the tile draw is not the build this knows.
[[nodiscard]] bool wsmod_terrain_known();

/// Call once, from the feature's apply: adds the tile draw and the terrain loop to the feature's hooks, which the
/// feature installs as one.
///
/// @param log_cost  debug_log_cost
/// @param hooks     The feature's hook list.
void wsmod_terrain_install(bool log_cost, WSModHookList* hooks);

#endif
