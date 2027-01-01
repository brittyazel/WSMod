// clouds.c - see clouds.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "clouds.h"

#include "image.h"
#include "outdoor_light.h"

#include "../com.h"
#include "../d3d11/textures.h"
#include "../log.h"
#include "../memory.h"

#include <string.h>

// The numbers FUN_14025e420 writes into the lighting's constants: the way to the clouds (four floats), and how high
// they are over where their shadows are measured from, in meters (the first of a setting's five levels, which are all
// the same).
static constexpr uint32_t WAY_RVA = 0xb7a860;
static constexpr uint32_t HEIGHT_RVA = 0xc403c0;
/// Where a scene's block of light has the sky's cube picture (a pointer to the game's texture object, a cube's:
/// FUN_1402a7350 makes its views), and how dark the shadows are at most.
static constexpr size_t BLOCK_SKY = 0x2f8;
static constexpr size_t BLOCK_MOST = 0x2e8;
/// Where such an object has its ID3D11Texture2D, and a scene the place the shadows are measured from.
static constexpr size_t OBJECT_TEXTURE = 0x70;
static constexpr size_t SCENE_FROM = 0x360;

static ID3D11ShaderResourceView* g_sky; ///< Of the picture seen last.

/// Makes a view of a texture, if it is a cube's.
///
/// @param context  The immediate context.
/// @param texture  The texture.
/// @return The view; nullptr if it is no cube, or none can be made.
static ID3D11ShaderResourceView* view_cube(ID3D11DeviceContext* context, ID3D11Texture2D* texture) {
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D_GetDesc(texture, &desc);
    if ((desc.MiscFlags & D3D11_RESOURCE_MISC_TEXTURECUBE) == 0) {
        return nullptr;
    }
    const D3D11_SHADER_RESOURCE_VIEW_DESC read = {
            .Format = desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBE, .TextureCube = {.MipLevels = 1},
        };
    ID3D11ShaderResourceView* view = nullptr;
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext_GetDevice(context, &device);
    if (FAILED(ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)texture, &read, &view))) {
        view = nullptr;
    }
    WSMOD_RELEASE(device);
    return view;
}

/// Has a view of the sky's cube picture, if the scene has one.
///
/// @param context  The immediate context.
/// @param light    The scene's block of light.
static void find_sky(ID3D11DeviceContext* context, const uint8_t* light) {
    uint64_t object;
    ID3D11Texture2D* texture = nullptr;
    memcpy(&object, light + BLOCK_SKY, sizeof object);
    (void)wsmod_memory_read(object + OBJECT_TEXTURE, &texture, sizeof texture); // else: there is none
    if (texture && wsmod_d3d11_view_is_of((ID3D11View*)g_sky, texture)) {
        return;
    }
    WSMOD_RELEASE_CLEAR(g_sky);
    if (!texture) {
        return;
    }
    g_sky = view_cube(context, texture);
    static bool said;
    if (!said) {
        said = true;
        wsmod_log("game/clouds: %s", g_sky
                                         ? "what is far away has the clouds' shadows too"
                                         : "the clouds cannot be read: what is far away has none of their shadows");
    }
}

/// The plane is level, as high over that place as the clouds are.
void wsmod_clouds_of(ID3D11DeviceContext* context, const uint8_t* scene, WSModClouds* clouds) {
    memset(clouds, 0, sizeof *clouds);
    const uint8_t* light = (const uint8_t*)wsmod_outdoor_light_of(scene);
    const float* way = wsmod_game_image_rva_to_ptr(WAY_RVA, sizeof clouds->way);
    const float* height = wsmod_game_image_rva_to_ptr(HEIGHT_RVA, sizeof *height);
    if (!way || !height || !(way[1] > 0.0f)) {
        return;
    }
    find_sky(context, light);
    if (!g_sky) {
        return;
    }
    clouds->sky = g_sky;
    memcpy(clouds->from, scene + SCENE_FROM, sizeof clouds->from);
    memcpy(&clouds->most, light + BLOCK_MOST, sizeof clouds->most);
    memcpy(clouds->way, way, sizeof clouds->way);
    clouds->plane[1] = -1.0f / way[1];
    clouds->plane[3] = *height / way[1];
}
