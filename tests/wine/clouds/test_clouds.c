// test_clouds.c - test of `game/clouds`: what it reads from a scene and from the game, and when it makes a view
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for Direct3D with the few methods asked of it. What
// clouds.hlsl makes of it is tested in tests/graphics/shaders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/stand_in_log.h"
#include "platform/d3d11/textures.h"
#include "platform/game/clouds.h"
#include "platform/game/far_view.h"
#include "platform/game/image.h"
#include "platform/game/outdoor_light.h"
#include "platform/memory.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

// tests/graphics/shaders has the far view's constants by these rows
static_assert(offsetof(WSModFarConstants, glow) == 27 * 16 && offsetof(WSModFarConstants, clouds) == 28 * 16 &&
    offsetof(WSModFarConstants, clouds_plane) == 30 * 16 && sizeof(WSModFarConstants) == 31 * 16);

/// A stand-in object: its methods first, as Direct3D's. A view is its texture.
typedef struct {
    const void* methods;
    int references;
    bool cube;
} Thing;

static ID3D11DeviceVtbl g_device_methods;
static ID3D11DeviceContextVtbl g_context_methods;
static ID3D11Texture2DVtbl g_texture_methods;
static Thing g_device = {.methods = &g_device_methods, .references = 1};
static Thing g_context = {.methods = &g_context_methods};
static Thing g_cubes[2] = {{&g_texture_methods, 1, true}, {&g_texture_methods, 1, true}};
static Thing g_flat = {.methods = &g_texture_methods, .references = 1};
static int g_made; ///< Views.

static alignas(16) uint8_t g_scene[0x1200];
static alignas(8) uint8_t g_object[0x80]; ///< The game's, for a texture.
static float g_way[4] = {-0.5f, 0.5f, 0.25f, 0.0f};
static float g_height = 400.0f;

static ULONG STDMETHODCALLTYPE release(ID3D11Texture2D* object) {
    CHECK(((Thing*)object)->references > 0);
    return (ULONG)--((Thing*)object)->references;
}

static void STDMETHODCALLTYPE describe(ID3D11Texture2D* texture, D3D11_TEXTURE2D_DESC* desc) {
    memset(desc, 0, sizeof *desc);
    desc->Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc->MiscFlags = ((Thing*)texture)->cube ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0;
}

static HRESULT STDMETHODCALLTYPE make_view([[maybe_unused]] ID3D11Device* device, ID3D11Resource* resource,
                                           const D3D11_SHADER_RESOURCE_VIEW_DESC* desc,
                                           ID3D11ShaderResourceView** view) {
    CHECK(desc->ViewDimension == D3D11_SRV_DIMENSION_TEXTURECUBE && desc->Format == DXGI_FORMAT_B8G8R8A8_UNORM);
    ((Thing*)resource)->references++;
    g_made++;
    *view = (ID3D11ShaderResourceView*)resource;
    return S_OK;
}

static void STDMETHODCALLTYPE get_device([[maybe_unused]] ID3D11DeviceContext* context, ID3D11Device** device) {
    g_device.references++;
    *device = (ID3D11Device*)&g_device;
}

static ULONG STDMETHODCALLTYPE release_device([[maybe_unused]] ID3D11Device* device) {
    return (ULONG)--g_device.references;
}

// what it has of WSMod's own

void* wsmod_game_image_rva_to_ptr(const uint32_t rva, [[maybe_unused]] const size_t size) {
    CHECK(rva == 0xb7a860 || rva == 0xc403c0);
    return rva == 0xb7a860 ? (void*)g_way : (void*)&g_height;
}

const float* wsmod_outdoor_light_of(const uint8_t* scene) {
    return (const float*)(scene + 0xdb0);
}

bool wsmod_memory_read(const uint64_t address, void* out, const size_t size) {
    if (address < 0x10000) {
        return false;
    }
    memcpy(out, (const void*)(uintptr_t)address, size);
    return true;
}

bool wsmod_d3d11_view_is_of(ID3D11View* view, const void* resource) {
    return view && (const void*)view == resource;
}

/// Has the scene have a texture for its sky.
///
/// @param texture  It; nullptr: none yet.
/// @param object   The game has an object for it.
static void give_sky(const Thing* texture, const bool object) {
    const void* pointer = object ? g_object : nullptr;
    memcpy(g_object + 0x70, &texture, sizeof texture);
    memcpy(g_scene + 0xdb0 + 0x2f8, &pointer, sizeof pointer);
}

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_texture_methods.Release = release;
    g_texture_methods.GetDesc = describe;
    g_device_methods.CreateShaderResourceView = make_view;
    g_device_methods.Release = release_device;
    g_context_methods.GetDevice = get_device;
    ID3D11DeviceContext* context = (ID3D11DeviceContext*)&g_context;
    const float from[3] = {10.0f, -900.0f, 30.0f};
    constexpr float most = 0.6f;
    memcpy(g_scene + 0x360, from, sizeof from);
    memcpy(g_scene + 0xdb0 + 0x2e8, &most, sizeof most);
    WSModClouds clouds;

    // no object, one without a texture, and one that is no cube: no shadows, and nothing is asked of Direct3D that could fail
    give_sky(nullptr, false);
    wsmod_clouds_of(context, g_scene, &clouds);
    CHECK(!clouds.sky && clouds.most == 0.0f);
    give_sky(nullptr, true);
    wsmod_clouds_of(context, g_scene, &clouds);
    CHECK(!clouds.sky && clouds.most == 0.0f && stand_in_log_count() == 0);
    give_sky(&g_flat, true);
    wsmod_clouds_of(context, g_scene, &clouds);
    CHECK(!clouds.sky && clouds.most == 0.0f && g_made == 0 && stand_in_log_count() == 1);

    // one view for as long as it is the same picture
    give_sky(&g_cubes[0], true);
    for (int i = 0; i < 3; i++) {
        wsmod_clouds_of(context, g_scene, &clouds);
        CHECK((Thing*)clouds.sky == &g_cubes[0] && g_made == 1 && g_cubes[0].references == 2);
    }
    CHECK(clouds.most == 0.6f && memcmp(clouds.from, from, sizeof from) == 0);
    CHECK(memcmp(clouds.way, g_way, sizeof clouds.way) == 0);
    // from a place 100 m up it is 300 m up to them: 600 times the way
    CHECK(clouds.plane[0] == 0.0f && clouds.plane[2] == 0.0f);
    CHECK(fabsf(clouds.plane[1] * 100.0f + clouds.plane[3] - 600.0f) < 1e-3f);

    give_sky(&g_cubes[1], true); // another world's
    wsmod_clouds_of(context, g_scene, &clouds);
    CHECK((Thing*)clouds.sky == &g_cubes[1] && g_made == 2 && g_cubes[0].references == 1);
    g_way[1] = 0.0f; // a way that never comes there
    wsmod_clouds_of(context, g_scene, &clouds);
    CHECK(!clouds.sky && clouds.most == 0.0f);
    CHECK(g_device.references == 1 && g_flat.references == 1);
    return check_report();
}
