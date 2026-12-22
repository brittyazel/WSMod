// predication - the game's predicate taken off its context while WSMod works there
//
// A predicate (ID3D11DeviceContext::SetPredication) makes the GPU skip draws, dispatches, copies, clears and buffer
// updates while an occlusion query says nothing was visible. The game draws each light under one: a box marks the
// light's zone inside a query, then the light is drawn under it (FUN_140261280 for LightSunSkyPS). ssao and shadows do
// their work at the first such draw, so with that zone out of sight the GPU skipped their copies and passes as well,
// and the zones in sight were lit from textures that still held an earlier view: a ghost of it. The game uses no
// predicates on AMD cards unless asked to.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_PREDICATION_H
#define WSMOD_D3D11_PREDICATION_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// The predicate taken off a context, from lift to restore. Fill it with lift only.
typedef struct {
    ID3D11Predicate* predicate; ///< With a reference; nullptr if the context had none.
    BOOL value; ///< The query result for which the GPU skips the commands.
} WSModD3D11Predication;

/// Call before WSMod's own work in the middle of the game's frame: takes the context's predicate off, if it has one.
///
/// @param context  The context.
/// @param held     Receives the predicate, for restore.
/// @return True if there was one.
bool wsmod_d3d11_predication_lift(ID3D11DeviceContext* context, WSModD3D11Predication* held);

/// Call after that work, before the game's own draw: sets the predicate again, if there was one, and gives back lift's
/// reference.
///
/// @param context  The same context.
/// @param held     What lift filled; its predicate is nullptr afterwards.
void wsmod_d3d11_predication_restore(ID3D11DeviceContext* context, WSModD3D11Predication* held);

#endif
