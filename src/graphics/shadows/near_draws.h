// near_draws - draws a list of the game's into one of the maps around the player
//
// The game's own runner draws the items, with the light's matrix in the model renderer changed to the map's close-up
// and the map as the target. The game keeps track of what it has bound and binds nothing twice, so what it bound last
// is put back after. The scenery's draws are recorded on several threads where parallel_draws draws the passes: they do
// not depend on their order, as the game's map's do not. The few characters are drawn with the game's runner.
//
// Every call is on the thread that renders, but wsmod_near_draws_before_recorded_draw.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_NEAR_DRAWS_H
#define WSMOD_NEAR_DRAWS_H

#include "near_maps.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stdint.h>

/// Call when the game makes its device.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
void wsmod_near_draws_device_made(ID3D11Device* device, ID3D11DeviceContext* immediate);

/// Call, after wsmod_near_maps_ready, to clear a map and draw the pass's list into it.
///
/// @param map       The map.
/// @param close_up  Its close-up, in the clip space the scene has now.
/// @param renderer  The model renderer that draws the list.
/// @param queue     The render queue, its list for the pass holding only what goes in.
/// @param pass      The pass.
/// @param mask      Which items are drawn.
void wsmod_near_draws_run(WSModNearMap map, const WSModCloseUp* close_up, uint8_t* renderer, void* queue, int32_t pass,
                          uint32_t mask);

/// Whether one of the maps is being drawn now: then a draw of the game's goes into it, and wsmod_near_draws_before_draw
/// is called for it.
///
/// @return True while one is.
[[nodiscard]] bool wsmod_near_draws_drawing();

/// Call before each such draw: our targets, viewport, and rasterizer state bound, unless they still are.
///
/// @param context  The immediate context.
void wsmod_near_draws_before_draw(ID3D11DeviceContext* context);

/// Call before each such draw that is recorded on another context, on the thread recording it: the same bound there.
/// Nothing is put back, since the state ends with the recording.
///
/// @param context  The deferred context.
/// @param ours     The recording's: the rasterizer state of ours it has bound, identity only; nullptr to start. nullptr
///                 itself if there is no room to keep it: the state is then worked out at each draw.
void wsmod_near_draws_before_recorded_draw(ID3D11DeviceContext* context, ID3D11RasterizerState** ours);

#endif
