// textures.c - the 2D texture behind a resource or a view (see textures.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "textures.h"

#include "hooks.h"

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

/// `desc` with its usage, binds, CPU access, and misc flags replaced.
D3D11_TEXTURE2D_DESC wsmod_d3d11_texture_like(const D3D11_TEXTURE2D_DESC* desc, const UINT bind_flags) {
    D3D11_TEXTURE2D_DESC like = *desc;
    like.Usage = D3D11_USAGE_DEFAULT;
    like.BindFlags = bind_flags;
    like.CPUAccessFlags = 0;
    like.MiscFlags = 0;
    return like;
}

/// By the resource's identity.
bool wsmod_d3d11_view_is_of(ID3D11View* view, const void* resource) {
    if (!view || !resource) {
        return false;
    }
    ID3D11Resource* behind = nullptr;
    ID3D11View_GetResource(view, &behind);
    if (!behind) {
        return false;
    }
    ID3D11Resource_Release(behind); // the view keeps it
    return behind == resource;
}

/// Looks behind each.
bool wsmod_d3d11_targets_include(ID3D11RenderTargetView* const* targets, const UINT count, const void* resource) {
    for (UINT i = 0; targets && i < count && i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; i++) {
        if (wsmod_d3d11_view_is_of((ID3D11View*)targets[i], resource)) {
            return true;
        }
    }
    return false;
}

/// The texture, then its two views.
bool wsmod_d3d11_make_drawn(ID3D11Device* device, const DXGI_FORMAT format, const UINT width, const UINT height,
                            ID3D11RenderTargetView** target, ID3D11ShaderResourceView** view) {
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
        };
    ID3D11Texture2D* texture = nullptr;
    if (FAILED(wsmod_d3d11_create_texture_2d(device, &desc, nullptr, &texture))) {
        return false;
    }
    ID3D11Resource* resource = (ID3D11Resource*)texture;
    const bool made = SUCCEEDED(ID3D11Device_CreateRenderTargetView(device, resource, nullptr, target)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(device, resource, nullptr, view));
    ID3D11Texture2D_Release(texture);
    return made;
}

/// The four depth formats that have one.
DXGI_FORMAT wsmod_d3d11_depth_view_format(const DXGI_FORMAT format) {
    switch (format) {
    case DXGI_FORMAT_R24G8_TYPELESS:
        return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    case DXGI_FORMAT_R32_TYPELESS:
        return DXGI_FORMAT_R32_FLOAT;
    case DXGI_FORMAT_R32G8X24_TYPELESS:
        return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    case DXGI_FORMAT_R16_TYPELESS:
        return DXGI_FORMAT_R16_UNORM;
    default:
        return DXGI_FORMAT_UNKNOWN;
    }
}
