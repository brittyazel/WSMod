// lighting_gbuffer - a copy of the G-buffer texture the game's lighting reads, for the features to change
//
// The game's sun and sky lighting (LightSunSkyPS) reads one of its G-buffer textures as t2: the normals in .xy, a
// shadow baked for beyond the shadow map's reach in .z, and an ambient occlusion in .w. ssao has an occlusion of its
// own for .w and shadows a shadow for .z. Both put theirs into the one copy here, which a lighting draw is given in
// place of the game's texture, for that draw alone. The game's is only ever read: it reads .w itself elsewhere (how far
// a plant has faded out), and what ssao once left in there made grass see-through.
//
// The copy is made again when the game has drawn into its texture, and in each frame. Each copy made has a version:
// what a feature put into one of another version is not in this one. This module follows the game's targets and draws
// with a listener of its own, which has to be told before the features' (so they install it before they listen). Every
// call is on the thread that renders, with the game's immediate context.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_LIGHTING_GBUFFER_H
#define WSMOD_D3D11_LIGHTING_GBUFFER_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// The game's texture and the copy, at a lighting draw. No reference is the caller's.
typedef struct {
    ID3D11ShaderResourceView* game; ///< The game's view of its texture, as the draw had it.
    ID3D11RenderTargetView* copy; ///< To draw into the copy.
    UINT width; ///< Their size.
    UINT height;
    unsigned version; ///< The copy's.
    unsigned changes; ///< Another number means that the game has drawn into its texture since.
} WSModLightingGbuffer;

/// Puts a feature's part into the copy again.
///
/// @param context  The immediate context.
/// @param gbuffer  The copy, just made again.
typedef void WSModLightingGbufferPutAgain(ID3D11DeviceContext* context, const WSModLightingGbuffer* gbuffer);

/// Call from a feature's apply, before it listens itself. The first call has the module listen.
///
/// @return False if it cannot (logged).
[[nodiscard]] bool wsmod_lighting_gbuffer_install();

/// Call from the apply of the feature whose part goes in first: another may have to have the copy made again to change
/// its own.
///
/// @param put_again  What puts it in.
void wsmod_lighting_gbuffer_first(WSModLightingGbufferPutAgain* put_again);

/// Call at a lighting draw, before anything is put in: the copy is made if it does not hold the game's texture as it is.
///
/// @param context  The immediate context, at that draw.
/// @param gbuffer  Receives the two.
/// @return False if the draw has no t2, or it cannot be copied (logged once).
[[nodiscard]] bool wsmod_lighting_gbuffer_open(ID3D11DeviceContext* context, WSModLightingGbuffer* gbuffer);

/// Call after that to have the copy made again though the game's texture is as it was: what is in there cannot be
/// changed, only put into a new one.
///
/// @param context    The immediate context.
/// @param put_again  Whether the first feature's part is put in too.
/// @param gbuffer    What wsmod_lighting_gbuffer_open gave; its version changes.
void wsmod_lighting_gbuffer_renew(ID3D11DeviceContext* context, bool put_again, WSModLightingGbuffer* gbuffer);

/// Call, once everything of the feature's is in, to give the draw the copy as its t2. The game's goes back after it.
///
/// @param context  The immediate context, at that draw.
void wsmod_lighting_gbuffer_bind(ID3D11DeviceContext* context);

#endif
