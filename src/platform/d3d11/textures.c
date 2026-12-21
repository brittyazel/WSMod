// textures.c - the 2D texture behind a resource or a view (see textures.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "textures.h"

/// Reads the resource's dimension; for a 2D texture, its description.
bool wsmod_d3d11_texture_desc(ID3D11Resource* resource, D3D11_TEXTURE2D_DESC* desc) {
    if (!resource) {
        return false;
    }
    D3D11_RESOURCE_DIMENSION dimension = D3D11_RESOURCE_DIMENSION_UNKNOWN;
    ID3D11Resource_GetType(resource, &dimension);
    if (dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
        return false;
    }
    if (desc) {
        ID3D11Texture2D* texture = (ID3D11Texture2D*)resource;
        ID3D11Texture2D_GetDesc(texture, desc);
    }
    return true;
}

/// Takes the view's resource (GetResource adds the reference handed on), and gives it back unless it is a 2D texture.
ID3D11Texture2D* wsmod_d3d11_view_texture(ID3D11View* view, D3D11_TEXTURE2D_DESC* desc) {
    if (!view) {
        return nullptr;
    }
    ID3D11Resource* resource = nullptr;
    ID3D11View_GetResource(view, &resource);
    if (!wsmod_d3d11_texture_desc(resource, desc)) {
        if (resource) {
            ID3D11Resource_Release(resource);
        }
        return nullptr;
    }
    return (ID3D11Texture2D*)resource;
}

/// The texture's width and height, or 0x0.
void wsmod_d3d11_view_size(ID3D11View* view, UINT* width, UINT* height) {
    *width = 0;
    *height = 0;
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture(view, &desc);
    if (texture) {
        *width = desc.Width;
        *height = desc.Height;
        ID3D11Texture2D_Release(texture);
    }
}

/// `desc` with its usage, binds, CPU access and misc flags replaced.
D3D11_TEXTURE2D_DESC wsmod_d3d11_texture_like(const D3D11_TEXTURE2D_DESC* desc, const UINT bind_flags) {
    D3D11_TEXTURE2D_DESC like = *desc;
    like.Usage = D3D11_USAGE_DEFAULT;
    like.BindFlags = bind_flags;
    like.CPUAccessFlags = 0;
    like.MiscFlags = 0;
    return like;
}
