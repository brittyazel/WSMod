// lit_copy.c - making the copy (see lit_copy.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "lit_copy.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/log.h"

static ID3D11Device* g_device;
static ID3D11Texture2D* g_copy;
static ID3D11ShaderResourceView* g_view; // on g_copy
static bool g_said_no_copy; // logged once, not every frame

/// Keeps it.
void wsmod_lit_copy_device_made(ID3D11Device* device) {
    g_device = device;
}

/// Into the copy, made again if it is unlike the image.
ID3D11ShaderResourceView* wsmod_lit_copy_take(ID3D11DeviceContext* context, ID3D11RenderTargetView* lit) {
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)lit, &desc);
    if (!texture) {
        return nullptr;
    }
    bool same = false;
    if (g_copy) {
        D3D11_TEXTURE2D_DESC had;
        ID3D11Texture2D_GetDesc(g_copy, &had);
        same = had.Width == desc.Width && had.Height == desc.Height && had.Format == desc.Format &&
            had.MipLevels == desc.MipLevels && had.ArraySize == desc.ArraySize &&
            had.SampleDesc.Count == desc.SampleDesc.Count;
    }
    if (!same) {
        WSMOD_RELEASE_CLEAR(g_view);
        WSMOD_RELEASE_CLEAR(g_copy);
        D3D11_RENDER_TARGET_VIEW_DESC target_desc;
        ID3D11RenderTargetView_GetDesc(lit, &target_desc);
        const D3D11_TEXTURE2D_DESC copy = wsmod_d3d11_texture_like(&desc, D3D11_BIND_SHADER_RESOURCE);
        const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {
                .Format = target_desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1},
            };
        const bool plain_texture = desc.SampleDesc.Count == 1 && desc.ArraySize == 1;
        const bool plain_view = target_desc.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D &&
            target_desc.Texture2D.MipSlice == 0;
        const bool made = plain_texture && plain_view &&
            SUCCEEDED(wsmod_d3d11_create_texture_2d(g_device, &copy, nullptr, &g_copy)) &&
            SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)g_copy,
                &view_desc, &g_view));
        if (!made) {
            WSMOD_RELEASE_CLEAR(g_view);
            WSMOD_RELEASE_CLEAR(g_copy);
            if (!g_said_no_copy) {
                g_said_no_copy = true;
                wsmod_log("ssao: cannot copy the lit image (format %u, %u samples); the sun's light stays "
                          "without the occlusion", (unsigned)desc.Format, desc.SampleDesc.Count);
            }
            ID3D11Texture2D_Release(texture);
            return nullptr;
        }
    }
    ID3D11DeviceContext_CopyResource(context, (ID3D11Resource*)g_copy, (ID3D11Resource*)texture);
    ID3D11Texture2D_Release(texture);
    return g_view;
}
