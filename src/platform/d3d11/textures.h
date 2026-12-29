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

/// Call to get the 2D texture behind a view (a shader-resource, render-target, or depth-stencil view).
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

/// Call to describe a texture of WSMod's like `desc` (the same size, format, mip levels, layers, and samples), for the
/// GPU only: default usage, no CPU access, no misc flags, bound as `bind_flags`. A copy made with CopyResource needs
/// those to match.
///
/// @param desc        The texture it is like.
/// @param bind_flags  How it is bound (D3D11_BIND_SHADER_RESOURCE, D3D11_BIND_RENDER_TARGET, ...).
/// @return The description.
[[nodiscard]] D3D11_TEXTURE2D_DESC wsmod_d3d11_texture_like(const D3D11_TEXTURE2D_DESC* desc, UINT bind_flags);

/// Call to know through which format a shader reads the depth in a typeless texture.
///
/// @param format  The texture's format.
/// @return The view's; DXGI_FORMAT_UNKNOWN if a shader cannot read it (not a typeless depth format).
[[nodiscard]] DXGI_FORMAT wsmod_d3d11_depth_view_format(DXGI_FORMAT format);

/// Call to know whether a view is of a resource: the game may have more than one view of a texture.
///
/// @param view      The view. May be nullptr.
/// @param resource  The resource. May be nullptr.
/// @return True if it is; false if either is nullptr.
[[nodiscard]] bool wsmod_d3d11_view_is_of(ID3D11View* view, const void* resource);

/// Call to know whether a resource is one of the render targets the game binds.
///
/// @param targets   The render-target views. May be nullptr.
/// @param count     How many.
/// @param resource  The resource. May be nullptr.
/// @return True if it is.
[[nodiscard]] bool wsmod_d3d11_targets_include(ID3D11RenderTargetView* const* targets, UINT count,
                                               const void* resource);

/// Call to make a texture WSMod's passes draw into and read: one size, one slice, made without the hook. Its views keep
/// it.
///
/// @param device  The device.
/// @param format  Its format.
/// @param width   Its width, in texels.
/// @param height  Its height.
/// @param target  Receives the view to draw into it.
/// @param view    Receives the view to read it.
/// @return False if one of the three could not be made; what was made is left for the caller to release.
[[nodiscard]] bool wsmod_d3d11_make_drawn(ID3D11Device* device, DXGI_FORMAT format, UINT width, UINT height,
                                          ID3D11RenderTargetView** target, ID3D11ShaderResourceView** view);

#endif
