// scene_depth - the depth buffer the game is drawing into, asked of its renderer
//
// The renderer keeps what it draws into, also where parallel_draws records every draw of a pass and nothing is bound on
// the immediate context until later (game/renderer_layout).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_OCCLUSION_CULL_SCENE_DEPTH_H
#define WSMOD_OCCLUSION_CULL_SCENE_DEPTH_H

#include <d3d11.h>

/// Call on the thread that renders, while the game draws what the depth is wanted of. The renderer has to be the one of
/// the build this knows.
///
/// @return The depth buffer, with a reference for the caller; nullptr if none is set.
[[nodiscard]] ID3D11Texture2D* wsmod_scene_depth_now();

#endif
