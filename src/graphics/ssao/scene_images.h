// scene_images - the game's own images and camera that ssao works from, and copies of what it changes in them
//
// All of it is taken from the game's lighting draws: the depth and normal views LightSunSkyPS reads as t3 and t2,
// and the camera constants (the first 48 bytes of its cb0, copied on the GPU into a buffer of ours). Those constants
// are the projection only (pixel to uv, uv to view ray, depth to distance), not where the camera is, so the copy
// from an earlier round is right for the next one; the views are the same objects every frame.
//
// The occlusion is written into the alpha of the normals' texture, and over a round's lit image, so this also keeps a
// target on the one and a copy of each from before.
//
// Every call is on the thread that renders, with the game's immediate context.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SCENE_IMAGES_H
#define WSMOD_SCENE_IMAGES_H

#include "../../platform/d3d11/constants.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// What there is now; read only. The references are this module's.
typedef struct {
    ID3D11Buffer* camera; ///< Our copy of the game's camera constants.
    bool have_camera; ///< It holds one.
    ID3D11ShaderResourceView* normal; ///< The game's view on the G-buffer's normals.
    ID3D11ShaderResourceView* depth; ///< The game's view on the scene's depth.
    ID3D11Texture2D* normal_texture; ///< The texture behind `normal`, once wsmod_scene_images_normal_target was called.
    ID3D11RenderTargetView* normal_target; ///< A target on it.
    ID3D11ShaderResourceView* lit_before; ///< A view on the copy of the last lit image saved.
} WSModSceneImages;

/// Call once the game has its device: makes the camera's buffer.
///
/// @param device     The device.
/// @param context1   Its immediate context's ID3D11DeviceContext1, for constant buffers bound with an offset. May be
///                   nullptr.
/// @param constants  Reads the game's constants. May be nullptr: copied directly.
/// @param trace      Log when the views change (debug_ao_trace).
void wsmod_scene_images_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1,
                                    WSModD3D11Constants* constants, bool trace);

/// Call to look at them.
///
/// @return The images.
[[nodiscard]] const WSModSceneImages* wsmod_scene_images();

/// Call at a lighting draw that reads the hardware depth: copies its camera constants (cb0[0..2]) into our buffer, and
/// keeps the depth and normal views it reads (t3, t2).
///
/// @param c  The game's immediate context, at that draw.
/// @return True if the views are others than before: what was worked out from those no longer holds.
[[nodiscard]] bool wsmod_scene_images_take(ID3D11DeviceContext* c);

/// Whether there is a camera, and depth and normal views of this size.
///
/// @param width   The lit image's width in pixels.
/// @param height  Its height.
/// @return True if so.
[[nodiscard]] bool wsmod_scene_images_fit(UINT width, UINT height);

/// Whether the pixel shader's t2 and t3 now are the views kept (for the trace).
///
/// @param c  The game's immediate context.
/// @return True if both are.
[[nodiscard]] bool wsmod_scene_images_bound(ID3D11DeviceContext* c);

/// Call before the normals are written to: makes a target on the texture behind their view, and a texture to copy it
/// into, once for each texture.
///
/// @param renewed  Set to true if the copy is new, so that it holds nothing yet; else left alone.
/// @return False if the texture is not a single-sample 2D render target or making them failed.
[[nodiscard]] bool wsmod_scene_images_normal_target(bool* renewed);

/// Copies the normals, alpha included, for wsmod_scene_images_restore_normals.
///
/// @param c  The game's immediate context.
void wsmod_scene_images_save_normals(ID3D11DeviceContext* c);

/// Puts them back as they were saved.
///
/// @param c  The game's immediate context.
void wsmod_scene_images_restore_normals(ID3D11DeviceContext* c);

/// Copies a round's lit image as it is now, into `lit_before`. The copy's texture is made again only when the image's
/// size or format changes (the scene's and the clutter's are alike, so they share it).
///
/// @param c    The game's immediate context.
/// @param lit  The lit image's target.
/// @return False if it cannot be copied (logged once).
[[nodiscard]] bool wsmod_scene_images_save_lit(ID3D11DeviceContext* c, ID3D11RenderTargetView* lit);

/// Whether the next draw can read the normals' texture: it is in one of the pixel shader's first 8 texture slots.
///
/// @param c  The game's immediate context, at that draw.
/// @return True if so.
[[nodiscard]] bool wsmod_scene_images_normals_bound(ID3D11DeviceContext* c);

#endif
