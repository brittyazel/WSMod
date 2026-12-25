// scene_depth - which texture is the scene's depth buffer, when the main pass has drawn everything opaque
//
// The game does not say. During the main camera's render it binds the scene's depth buffer with a colour target of the
// same size, so the largest texture bound that way is it. The bindings seen are those of the immediate context, and
// where parallel_draws records every draw of the pass, the first one there comes after the moment the depth is wanted:
// for such a frame the answer is the texture found in the frame before, which the game draws its scene into every
// frame.
//
// Main thread only.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_OCCLUSION_CULL_SCENE_DEPTH_H
#define WSMOD_OCCLUSION_CULL_SCENE_DEPTH_H

#include <d3d11.h>
#include <stdint.h>

/// What was seen longer ago than this, in milliseconds, may be of another place: across a loading screen the world's
/// renders alone do not tell. (4 frames at 20 FPS.)
constexpr uint64_t WSMOD_SEEN_LATELY_MS = 200;

/// Call as the main camera's render starts.
///
/// @param now_ms  The time now, in milliseconds (GetTickCount64). What an earlier render found is given back when that
///                render was not just before (a loading screen, the off switch): the game may draw elsewhere by now.
void wsmod_scene_depth_frame_starts(uint64_t now_ms);

/// Call for what is bound as the render starts, for each binding during it, and for what is bound when the depth is
/// wanted: the depth view's texture becomes the scene's depth buffer if it is bound with a render target of its own
/// size (the shadow map, drawn just before, is bound with none), is a shader-readable, single-sample 2D texture, not a
/// tiny one, and is larger than any seen so far this render.
///
/// @param view    The depth-stencil view, or nullptr.
/// @param target  The first render-target view bound with it, or nullptr.
void wsmod_scene_depth_bound(ID3D11DepthStencilView* view, ID3D11RenderTargetView* target);

/// Call when the depth is wanted.
///
/// @return The scene's depth buffer: this render's, or the last one's if none was bound yet; nullptr if neither had
///         one. It stays valid until the render ends.
[[nodiscard]] ID3D11Texture2D* wsmod_scene_depth_texture();

/// Call as the render ends: what was found, however late, is kept for the next render.
void wsmod_scene_depth_frame_ends();

/// Call when the device is lost: gives back what is kept.
void wsmod_scene_depth_forget();

#endif
