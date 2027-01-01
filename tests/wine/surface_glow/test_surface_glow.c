// test_surface_glow.c - test of `lighting`'s `surface_glow`: when the surfaces are copied, and when the copy is of use
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for Direct3D with the few methods asked of it. What
// the shader makes of the copy is not tested here.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/stand_in_log.h"
#include "support/stand_in_switch.h"
#include "graphics/lighting/surface_glow.h"
#include "platform/d3d11/hooks.h"
#include "platform/d3d11/lighting_draw.h"
#include "platform/d3d11/marks.h"
#include "platform/d3d11/textures.h"
#include "platform/game/lighting_shaders.h"

#include <string.h>

/// A stand-in object: its methods first, as Direct3D's. A view is its texture.
typedef struct {
    const void* methods;
    int references;
    UINT width;
    UINT height;
} Thing;

static ID3D11DeviceVtbl g_device_methods;
static ID3D11DeviceContextVtbl g_context_methods;
static ID3D11ShaderResourceViewVtbl g_thing_methods;
static Thing g_device = {.methods = &g_device_methods, .references = 1000};
static Thing g_context = {.methods = &g_context_methods};
static Thing g_surfaces = {.methods = &g_thing_methods, .references = 1, .width = 3440, .height = 1440};
static Thing g_portrait = {.methods = &g_thing_methods, .references = 1, .width = 64, .height = 64};
static Thing g_ours = {.methods = &g_thing_methods, .width = 3440, .height = 1440};

static Thing* g_read = &g_surfaces; ///< What the draw has for its surfaces.
static bool g_sun = true; ///< The draw's shader lights by the sun.
static bool g_no_room;
static int g_in_corner; ///< So many of the next draws go to a corner of the picture.
static UINT g_screen[2] = {3440, 1440};
static int g_copies;
static int g_clears;
static const Thing* g_bound; ///< In the copy's slot.

static ULONG STDMETHODCALLTYPE add_reference(ID3D11ShaderResourceView* object) {
    return (ULONG)++((Thing*)object)->references;
}

static ULONG STDMETHODCALLTYPE release(ID3D11ShaderResourceView* object) {
    CHECK(((Thing*)object)->references > 0);
    return (ULONG)--((Thing*)object)->references;
}

static void STDMETHODCALLTYPE describe_view([[maybe_unused]] ID3D11ShaderResourceView* view,
                                            D3D11_SHADER_RESOURCE_VIEW_DESC* desc) {
    memset(desc, 0, sizeof *desc);
}

static HRESULT STDMETHODCALLTYPE create_view([[maybe_unused]] ID3D11Device* device, ID3D11Resource* resource,
                                             [[maybe_unused]] const D3D11_SHADER_RESOURCE_VIEW_DESC* desc,
                                             ID3D11ShaderResourceView** view) {
    ((Thing*)resource)->references++;
    *view = (ID3D11ShaderResourceView*)resource;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE create_target([[maybe_unused]] ID3D11Device* device, ID3D11Resource* resource,
                                               [[maybe_unused]] const D3D11_RENDER_TARGET_VIEW_DESC* desc,
                                               ID3D11RenderTargetView** view) {
    ((Thing*)resource)->references++;
    *view = (ID3D11RenderTargetView*)resource;
    return S_OK;
}

static void STDMETHODCALLTYPE get_textures([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                           const UINT count, ID3D11ShaderResourceView** views) {
    CHECK(first == 0 && count == 1);
    g_read->references++;
    views[0] = (ID3D11ShaderResourceView*)g_read;
}

static void STDMETHODCALLTYPE set_textures([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                           const UINT count, ID3D11ShaderResourceView* const* views) {
    CHECK(first == 12 && count == 1);
    g_bound = (const Thing*)views[0];
}

static void STDMETHODCALLTYPE copy([[maybe_unused]] ID3D11DeviceContext* context, ID3D11Resource* to,
                                   ID3D11Resource* from) {
    CHECK((Thing*)to == &g_ours && (Thing*)from == &g_surfaces);
    g_copies++;
}

static void STDMETHODCALLTYPE clear([[maybe_unused]] ID3D11DeviceContext* context, ID3D11RenderTargetView* target,
                                    const FLOAT color[4]) {
    CHECK((Thing*)target == &g_surfaces && color[3] == 0.0f);
    g_clears++;
}

static void STDMETHODCALLTYPE get_device([[maybe_unused]] ID3D11DeviceContext* context, ID3D11Device** device) {
    g_device.references++;
    *device = (ID3D11Device*)&g_device;
}

static ULONG STDMETHODCALLTYPE release_device([[maybe_unused]] ID3D11Device* device) {
    return (ULONG)--g_device.references;
}

// what it has of WSMod's own

WSModLightingShader wsmod_lighting_shader([[maybe_unused]] const void* bytecode, [[maybe_unused]] size_t size) {
    return (WSModLightingShader){.role = WSMOD_LIGHTING_NONE, .variant = -1};
}

bool wsmod_d3d11_mark_set([[maybe_unused]] ID3D11DeviceChild* object,
                          [[maybe_unused]] const GUID* guid,
                          [[maybe_unused]] const void* value,
                          [[maybe_unused]] UINT size) {
    return true;
}

bool wsmod_d3d11_mark_drawn([[maybe_unused]] WSModD3D11MarkCache* cache, [[maybe_unused]] ID3D11DeviceContext* context,
                            [[maybe_unused]] const GUID* guid, [[maybe_unused]] void* data,
                            [[maybe_unused]] UINT size) {
    return g_sun;
}

HRESULT wsmod_d3d11_create_texture_2d([[maybe_unused]] ID3D11Device* device,
                                      [[maybe_unused]] const D3D11_TEXTURE2D_DESC* desc,
                                      [[maybe_unused]] const D3D11_SUBRESOURCE_DATA* initial,
                                      ID3D11Texture2D** texture) {
    if (g_no_room) {
        return E_OUTOFMEMORY;
    }
    g_ours.references++;
    *texture = (ID3D11Texture2D*)&g_ours;
    return S_OK;
}

bool wsmod_lighting_draw_covers([[maybe_unused]] ID3D11DeviceContext* context, const UINT width, const UINT height) {
    CHECK(width == g_read->width && height == g_read->height);
    if (g_in_corner > 0) {
        g_in_corner--;
        return false;
    }
    return true;
}

ID3D11Texture2D* wsmod_d3d11_view_texture(ID3D11View* view, D3D11_TEXTURE2D_DESC* desc) {
    Thing* thing = (Thing*)view;
    memset(desc, 0, sizeof *desc);
    desc->Width = thing->width;
    desc->Height = thing->height;
    thing->references++;
    return (ID3D11Texture2D*)thing;
}

D3D11_TEXTURE2D_DESC wsmod_d3d11_texture_like(const D3D11_TEXTURE2D_DESC* desc, [[maybe_unused]] UINT bind_flags) {
    return *desc;
}

bool wsmod_d3d11_view_is_of(ID3D11View* view, const void* resource) {
    return view && (const void*)view == resource;
}

/// A frame: two sunlight draws, the two passes that read the copy, and its end.
///
/// @param wanted  The next one's copy is of use.
/// @return What they had.
static WSModGlowUse frame(const bool wanted) {
    ID3D11DeviceContext* context = (ID3D11DeviceContext*)&g_context;
    wsmod_surface_glow_drawn(context);
    wsmod_surface_glow_drawn(context);
    const WSModGlowUse use = wsmod_surface_glow_bind(context);
    for (int pass = 0; pass < 2; pass++) {
        // the bloom's first step and the last color pass have the same
        CHECK(wsmod_surface_glow_bind(context) == use);
        CHECK(use == WSMOD_GLOW_NONE ? !g_bound : g_bound == &g_ours);
        wsmod_surface_glow_unbind(context);
        CHECK(!g_bound);
    }
    wsmod_surface_glow_frame_end(context, g_screen[0], g_screen[1], wanted);
    return use;
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_thing_methods.AddRef = add_reference;
    g_thing_methods.Release = release;
    g_thing_methods.GetDesc = describe_view;
    g_device_methods.Release = release_device;
    g_device_methods.CreateShaderResourceView = create_view;
    g_device_methods.CreateRenderTargetView = create_target;
    g_context_methods.PSGetShaderResources = get_textures;
    g_context_methods.PSSetShaderResources = set_textures;
    g_context_methods.CopyResource = copy;
    g_context_methods.ClearRenderTargetView = clear;
    g_context_methods.GetDevice = get_device;

    // where it is of no use nothing is done
    CHECK(frame(false) == WSMOD_GLOW_NONE && frame(false) == WSMOD_GLOW_NONE && g_copies == 0 && g_clears == 0);
    // the first copy can have surfaces of old frames, where there is sky now: only from the first clear on it is of use
    CHECK(frame(true) == WSMOD_GLOW_NONE && g_copies == 0);
    CHECK(frame(true) == WSMOD_GLOW_NONE && g_copies == 1 && g_clears == 1);
    CHECK(frame(true) == WSMOD_GLOW_RAISED && g_copies == 2 && g_clears == 2); // one a frame, not at the second draw
    // no sunlight draw, or a portrait's: nothing of the frame before is taken for this one's
    g_sun = false;
    CHECK(frame(true) == WSMOD_GLOW_NONE && g_copies == 2);
    g_sun = true;
    g_read = &g_portrait;
    CHECK(frame(true) == WSMOD_GLOW_NONE && g_copies == 2);
    g_read = &g_surfaces;
    CHECK(frame(true) == WSMOD_GLOW_RAISED && g_copies == 3);
    // a portrait on the world's own pictures, before the world: the copy waits for that, or is not made without it
    g_in_corner = 1;
    CHECK(frame(true) == WSMOD_GLOW_RAISED && g_copies == 4 && g_in_corner == 0);
    g_in_corner = 2;
    CHECK(frame(true) == WSMOD_GLOW_NONE && g_copies == 4);
    // a small window, and the world drawn in half as many pixels each way: it is the world all the same
    g_surfaces.width = 960;
    g_surfaces.height = 540;
    CHECK(frame(true) == WSMOD_GLOW_NONE && g_copies == 4); // that is no size of this screen's
    g_screen[0] = 1920;
    g_screen[1] = 1080;
    (void)frame(true);
    CHECK(frame(true) == WSMOD_GLOW_RAISED && g_copies == 5);
    // off and on again: as at first
    CHECK(frame(false) == WSMOD_GLOW_RAISED);
    const int clears = g_clears;
    CHECK(frame(false) == WSMOD_GLOW_NONE && g_clears == clears);
    CHECK(frame(true) == WSMOD_GLOW_NONE && frame(true) == WSMOD_GLOW_RAISED);

    stand_in_switch_put(true);
    (void)frame(false);
    CHECK(strstr(stand_in_switch_path(), "glow_view") && frame(false) == WSMOD_GLOW_ALONE);
    stand_in_switch_put(false);
    (void)frame(false);

    // another device: nothing is kept; and what cannot be made is not tried in every frame
    wsmod_surface_glow_device_lost();
    CHECK(g_ours.references == 0 && g_surfaces.references == 1 && g_portrait.references == 1);
    g_no_room = true;
    stand_in_log_clear();
    for (int i = 0; i < 4; i++) {
        CHECK(frame(true) == WSMOD_GLOW_NONE);
    }
    CHECK(stand_in_log_count() == 1 && g_surfaces.references == 1 && g_ours.references == 0);
    return check_report();
}
