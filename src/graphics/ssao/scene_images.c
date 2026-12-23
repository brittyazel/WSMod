// scene_images.c - taking the images from the game's draws, and the copies (see scene_images.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "scene_images.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/log.h"

// the bytes of the camera constants: cb0[0..2] of the lighting shader
#define CAMERA_BYTES 48
// a constant buffer's size must be a multiple of 16 bytes (Windows' D3D11 refuses others; DXVK does not)
static_assert(CAMERA_BYTES % 16 == 0, "the camera constants are a constant buffer: a multiple of 16 bytes");

static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1; // for constant buffers bound with an offset; nullptr if there is none
static WSModD3D11Constants* g_constants; // reads the game's camera; nullptr: copied directly
static bool g_trace;
static unsigned g_view_changes; // with trace: how often the camera's views changed

static WSModSceneImages g_images;
static ID3D11Texture2D* g_normal_backup; // the normals' texture as it was saved
static ID3D11Texture2D* g_lit_backup; // the texture behind lit_before

// each problem is logged once, not every frame
static bool g_said_no_target;
static bool g_said_offset_buffer;
static bool g_said_no_lit_copy;

/// Keeps what it is given, and makes the camera's buffer. Without one there is never a camera, so no occlusion.
void wsmod_scene_images_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1,
                                    WSModD3D11Constants* constants, const bool trace) {
    g_device = device;
    g_context1 = context1;
    g_constants = constants;
    g_trace = trace;
    const D3D11_BUFFER_DESC camera = {
            .ByteWidth = CAMERA_BYTES, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    if (FAILED(ID3D11Device_CreateBuffer(device, &camera, nullptr, &g_images.camera))) {
        g_images.camera = nullptr;
        wsmod_log("ssao: could not make a buffer for the game's camera; no occlusion");
    }
}

/// g_images.
const WSModSceneImages* wsmod_scene_images() {
    return &g_images;
}

/// The camera by d3d11/constants, the views by reference. Neither without the camera's buffer.
bool wsmod_scene_images_take(ID3D11DeviceContext* c) {
    if (!g_images.camera) {
        return false;
    }
    // read as the game's shaders read it (d3d11/constants): a copy of the buffer itself took another version of it
    // with NVIDIA's "Threaded optimization", and the occlusion was worked out for a camera from elsewhere
    const UINT copied = wsmod_d3d11_constants_copy(g_constants, c, g_context1, WSMOD_D3D11_CONSTANTS_PIXEL, 0, 0,
                                                   g_images.camera, 0, CAMERA_BYTES, nullptr);
    if (copied == 0) {
        return false; // nothing bound
    }
    if (copied == CAMERA_BYTES) {
        g_images.have_camera = true;
    }
    else if (!g_said_offset_buffer) {
        g_said_offset_buffer = true;
        wsmod_log("ssao: the lighting constants hold %u bytes of the camera's %u; no occlusion", copied,
                  CAMERA_BYTES);
    }

    ID3D11ShaderResourceView* views[2] = {nullptr, nullptr}; // t2 normals, t3 depth
    ID3D11DeviceContext_PSGetShaderResources(c, 2, 2, views);
    const bool changed = views[0] != g_images.normal || views[1] != g_images.depth;
    if (changed && g_trace && (++g_view_changes <= 20 || g_view_changes % 600 == 0)) {
        wsmod_log("ssao trace: the camera's views changed (%u times so far): normals %p -> %p, depth %p -> %p",
                  g_view_changes, (void*)g_images.normal, (void*)views[0], (void*)g_images.depth, (void*)views[1]);
    }
    if (views[0] != g_images.normal) {
        WSMOD_RELEASE(g_images.normal);
        g_images.normal = views[0];
    }
    else {
        WSMOD_RELEASE(views[0]);
    }
    if (views[1] != g_images.depth) {
        WSMOD_RELEASE(g_images.depth);
        g_images.depth = views[1];
    }
    else {
        WSMOD_RELEASE(views[1]);
    }
    return changed;
}

/// Both views' sizes.
bool wsmod_scene_images_fit(const UINT width, const UINT height) {
    if (!g_images.have_camera || !g_images.depth || !g_images.normal) {
        return false;
    }
    UINT w = 0;
    UINT h = 0;
    wsmod_d3d11_view_size((ID3D11View*)g_images.normal, &w, &h);
    UINT dw = 0;
    UINT dh = 0;
    wsmod_d3d11_view_size((ID3D11View*)g_images.depth, &dw, &dh);
    return w == width && h == height && dw == width && dh == height;
}

/// Their identity.
bool wsmod_scene_images_bound(ID3D11DeviceContext* c) {
    ID3D11ShaderResourceView* views[2] = {nullptr, nullptr};
    ID3D11DeviceContext_PSGetShaderResources(c, 2, 2, views);
    const bool same = views[0] == g_images.normal && views[1] == g_images.depth;
    WSMOD_RELEASE(views[0]);
    WSMOD_RELEASE(views[1]);
    return same;
}

/// Drops the target, backup and texture of the G-buffer's normals: the normal view is on a new texture, so
/// wsmod_scene_images_normal_target makes them again for it.
static void forget_normal_texture() {
    WSMOD_RELEASE(g_images.normal_target);
    WSMOD_RELEASE(g_normal_backup);
    WSMOD_RELEASE(g_images.normal_texture);
    g_images.normal_target = nullptr;
    g_normal_backup = nullptr;
    g_images.normal_texture = nullptr;
}

/// Made again when the view is on another texture.
bool wsmod_scene_images_normal_target(bool* renewed) {
    ID3D11Resource* resource = nullptr;
    ID3D11ShaderResourceView_GetResource(g_images.normal, &resource);
    if (!resource) {
        return false;
    }
    if ((ID3D11Texture2D*)resource == g_images.normal_texture) {
        ID3D11Resource_Release(resource);
        return g_images.normal_target && g_normal_backup;
    }
    forget_normal_texture();
    *renewed = true;
    g_images.normal_texture = (ID3D11Texture2D*)resource; // keeps the reference
    D3D11_TEXTURE2D_DESC desc;
    if (!wsmod_d3d11_texture_desc(resource, &desc)) {
        return false;
    }
    const D3D11_TEXTURE2D_DESC backup = wsmod_d3d11_texture_like(&desc, D3D11_BIND_SHADER_RESOURCE);
    const bool made = (desc.BindFlags & D3D11_BIND_RENDER_TARGET) && desc.SampleDesc.Count == 1 &&
        SUCCEEDED(ID3D11Device_CreateRenderTargetView(g_device, resource, nullptr,
            &g_images.normal_target)) &&
        SUCCEEDED(wsmod_d3d11_create_texture_2d(g_device, &backup, nullptr, &g_normal_backup));
    if (!made && !g_said_no_target) {
        g_said_no_target = true;
        wsmod_log("ssao: cannot write the G-buffer's normal texture (format %u, bind flags 0x%x); "
                  "no ambient occlusion", (unsigned)desc.Format, desc.BindFlags);
    }
    return made;
}

/// Into g_normal_backup.
void wsmod_scene_images_save_normals(ID3D11DeviceContext* c) {
    ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g_normal_backup, (ID3D11Resource*)g_images.normal_texture);
}

/// From g_normal_backup.
void wsmod_scene_images_restore_normals(ID3D11DeviceContext* c) {
    ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g_images.normal_texture, (ID3D11Resource*)g_normal_backup);
}

/// Into the copy, made again if it is unlike the image.
bool wsmod_scene_images_save_lit(ID3D11DeviceContext* c, ID3D11RenderTargetView* lit) {
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)lit, &desc);
    if (!texture) {
        return false;
    }
    bool same = false;
    if (g_lit_backup) {
        D3D11_TEXTURE2D_DESC had;
        ID3D11Texture2D_GetDesc(g_lit_backup, &had);
        same = had.Width == desc.Width && had.Height == desc.Height && had.Format == desc.Format &&
            had.MipLevels == desc.MipLevels && had.ArraySize == desc.ArraySize &&
            had.SampleDesc.Count == desc.SampleDesc.Count;
    }
    if (!same) {
        WSMOD_RELEASE(g_images.lit_before);
        WSMOD_RELEASE(g_lit_backup);
        g_images.lit_before = nullptr;
        g_lit_backup = nullptr;
        D3D11_RENDER_TARGET_VIEW_DESC target_desc;
        ID3D11RenderTargetView_GetDesc(lit, &target_desc);
        const D3D11_TEXTURE2D_DESC backup = wsmod_d3d11_texture_like(&desc, D3D11_BIND_SHADER_RESOURCE);
        const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {
                .Format = target_desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
                .Texture2D = {.MostDetailedMip = 0, .MipLevels = 1},
            };
        const bool made = desc.SampleDesc.Count == 1 && desc.ArraySize == 1 &&
            target_desc.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D && target_desc.Texture2D.MipSlice == 0 &&
            SUCCEEDED(wsmod_d3d11_create_texture_2d(g_device, &backup, nullptr, &g_lit_backup)) &&
            SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)g_lit_backup,
                &view_desc, &g_images.lit_before));
        if (!made) {
            WSMOD_RELEASE(g_images.lit_before);
            WSMOD_RELEASE(g_lit_backup);
            g_images.lit_before = nullptr;
            g_lit_backup = nullptr;
            if (!g_said_no_lit_copy) {
                g_said_no_lit_copy = true;
                wsmod_log("ssao: cannot copy the lit image (format %u, %u samples); the sun's light stays "
                          "without the occlusion", (unsigned)desc.Format, desc.SampleDesc.Count);
            }
            ID3D11Texture2D_Release(texture);
            return false;
        }
    }
    ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g_lit_backup, (ID3D11Resource*)texture);
    ID3D11Texture2D_Release(texture);
    return true;
}

/// Compares the texture behind each view, as the game may have more than one view of it.
bool wsmod_scene_images_normals_bound(ID3D11DeviceContext* c) {
    if (!g_images.normal_texture) {
        return false;
    }
    constexpr UINT slots = 8;
    ID3D11ShaderResourceView* views[slots] = {};
    ID3D11DeviceContext_PSGetShaderResources(c, 0, slots, views);
    bool bound = false;
    for (UINT i = 0; i < slots; i++) {
        if (!views[i]) {
            continue;
        }
        if (!bound) {
            ID3D11Resource* resource = nullptr;
            ID3D11ShaderResourceView_GetResource(views[i], &resource);
            bound = resource == (ID3D11Resource*)g_images.normal_texture;
            WSMOD_RELEASE(resource); // only its identity is needed
        }
        ID3D11ShaderResourceView_Release(views[i]);
    }
    return bound;
}
