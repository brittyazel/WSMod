// textures - the 2D texture behind a resource or a view, and the description of a texture made like it
//
// The graphics features keep asking the same of what the game binds: is this resource (or the resource behind this
// view) a 2D texture, and what is its description; and they make textures of their own like the game's (a copy of its
// G-buffer, of its lit image, of its depth) to read on the GPU. These are those steps, written once.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_TEXTURES_H
#define WSMOD_D3D11_TEXTURES_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// Call to know whether a resource is a 2D texture, and its description.
///
/// @param resource  The resource. May be nullptr.
/// @param desc      Receives its description, if it is one. May be nullptr.
/// @return False if it is nullptr or not a 2D texture (`desc` is left as it was).
[[nodiscard]] bool wsmod_d3d11_texture_desc(ID3D11Resource* resource, D3D11_TEXTURE2D_DESC* desc);

/// Call to get the 2D texture behind a view (a shader-resource, render-target or depth-stencil view).
///
/// @param view  The view. May be nullptr.
/// @param desc  Receives the texture's description, if it is one. May be nullptr.
/// @return The texture, with a reference for the caller; nullptr if there is no view or its resource is not a 2D
///         texture (`desc` is left as it was).
[[nodiscard]] ID3D11Texture2D* wsmod_d3d11_view_texture(ID3D11View* view, D3D11_TEXTURE2D_DESC* desc);

/// Call to get the size of the 2D texture behind a view.
///
/// @param view    The view. May be nullptr.
/// @param width   Receives its width in pixels; 0 if it is not a 2D texture.
/// @param height  Receives its height in pixels; 0 if it is not a 2D texture.
void wsmod_d3d11_view_size(ID3D11View* view, UINT* width, UINT* height);

/// Call to describe a texture of WSMod's like `desc` (the same size, format, mip levels, layers and samples), for the GPU
/// only: default usage, no CPU access, no misc flags, bound as `bind_flags`. A copy made with CopyResource needs those
/// to match.
///
/// @param desc        The texture it is like.
/// @param bind_flags  How it is bound (D3D11_BIND_SHADER_RESOURCE, D3D11_BIND_RENDER_TARGET, ...).
/// @return The description.
[[nodiscard]] D3D11_TEXTURE2D_DESC wsmod_d3d11_texture_like(const D3D11_TEXTURE2D_DESC* desc, UINT bind_flags);

#endif
