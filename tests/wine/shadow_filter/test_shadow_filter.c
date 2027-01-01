// test_shadow_filter.c - test of what `shadow_filter`'s passes have bound: every map they read
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for Direct3D with the few methods the filter
// calls, on views and textures that are plain memory. As the real one does, it leaves a shader-resource slot empty when
// the view's texture is a target at that moment, and empties the slots of a texture that becomes one.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/shadows/shadow_cost.h"
#include "graphics/shadows/shadow_filter.h"
#include "graphics/shadows/shadow_filter_shaders.h"
#include "platform/com.h"
#include "platform/d3d11/fullscreen.h"
#include "platform/d3d11/hooks.h"
#include "platform/d3d11/lighting_gbuffer.h"
#include "platform/d3d11/pass_state.h"
#include "platform/d3d11/textures.h"

#include "platform/game/world.h"

#include <string.h>

/// A stand-in object: its methods first, as Direct3D's.
typedef struct Thing {
    const void* methods;
    const struct Thing* texture; ///< A view's or target's.
    const char* shader; ///< A pixel shader's name.
} Thing;

/// The filter's slots: maps, and the pass before.
static constexpr UINT CHARACTER_MAP = 11;
static constexpr UINT SCENERY_MAP = 12;
static constexpr UINT BEFORE = 13;

static ID3D11DeviceVtbl g_device_methods;
static ID3D11DeviceContextVtbl g_context_methods;
static ID3D11SamplerStateVtbl g_object_methods; ///< AddRef, Release, and GetDesc are where every object has them.
static Thing g_device = {.methods = &g_device_methods};
static Thing g_context = {.methods = &g_context_methods};
static Thing g_things[64];
static size_t g_thing_count;

static Thing g_game_map = {.methods = &g_object_methods, .texture = &g_game_map};
static Thing g_game_depth = {.methods = &g_object_methods, .texture = &g_game_depth};
static Thing g_game_sampler = {.methods = &g_object_methods};
static Thing g_other_sampler = {.methods = &g_object_methods}; ///< Compares the other way around.
static bool g_other_sampled; ///< The lighting draw has that one.
static bool g_plain_bound; ///< A sampler of the filter's own is bound where its shaders have it.
static Thing g_character_map = {.methods = &g_object_methods, .texture = &g_character_map};
static Thing g_scenery_map = {.methods = &g_object_methods, .texture = &g_scenery_map};
static Thing g_gbuffer = {.methods = &g_object_methods, .texture = &g_gbuffer};
static Thing g_gbuffer_copy = {.methods = &g_object_methods, .texture = &g_gbuffer_copy};

static const Thing* g_slots[D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT]; ///< The pixel shader's textures.
static const Thing* g_target; ///< The one target.
static const Thing* g_shader;
static int g_filter_passes; ///< Draws of blocks_ps, settle_ps, and filter_ps.
static unsigned g_version = 1; ///< The G-buffer copy's.

/// A new stand-in.
///
/// @return It.
static Thing* make() {
    CHECK(g_thing_count < sizeof g_things / sizeof g_things[0]);
    Thing* thing = &g_things[g_thing_count];
    g_thing_count++;
    thing->methods = &g_object_methods;
    thing->texture = thing;
    return thing;
}

// what the filter uses of the rest of WSMod

/// The world's scene, of which only the view distance is read.
alignas(float) static uint8_t g_scene[0x100];
static bool g_in_world = true;

const uint8_t* wsmod_world_scene() {
    return g_in_world ? g_scene : nullptr;
}

/// Does nothing.
int wsmod_shadow_cost_begin([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] WSModShadowCostKind kind) {
    return -1;
}

/// Does nothing.
void wsmod_shadow_cost_end([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] int slot) {}

/// Hands out the stand-in G-buffer.
bool wsmod_lighting_gbuffer_open([[maybe_unused]] ID3D11DeviceContext* context, WSModLightingGbuffer* gbuffer) {
    const WSModLightingGbuffer opened = {
            .game = (ID3D11ShaderResourceView*)&g_gbuffer, .copy = (ID3D11RenderTargetView*)&g_gbuffer_copy,
            .width = 64, .height = 32, .version = g_version, .changes = 1,
        };
    *gbuffer = opened;
    return true;
}

/// Another version.
void wsmod_lighting_gbuffer_renew([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] bool put_again,
                                  WSModLightingGbuffer* gbuffer) {
    g_version++;
    gbuffer->version = g_version;
}

/// Does nothing.
void wsmod_lighting_gbuffer_bind([[maybe_unused]] ID3D11DeviceContext* context) {}

/// Does nothing: the test looks only at what the passes themselves bind.
void wsmod_d3d11_pass_state_save([[maybe_unused]] ID3D11DeviceContext* context,
                                 [[maybe_unused]] ID3D11DeviceContext1* context1,
                                 [[maybe_unused]] const WSModD3D11PassSlots* slots,
                                 [[maybe_unused]] WSModD3D11PassState* state) {}

/// Takes the last pass's target and textures away, as putting the game's back does.
void wsmod_d3d11_pass_state_restore([[maybe_unused]] ID3D11DeviceContext* context,
                                    [[maybe_unused]] ID3D11DeviceContext1* context1,
                                    [[maybe_unused]] WSModD3D11PassState* state) {
    g_target = nullptr;
    memset(&g_slots[10], 0, 4 * sizeof g_slots[0]);
}

/// Makes nothing.
bool wsmod_d3d11_fullscreen_make([[maybe_unused]] ID3D11Device* device,
                                 [[maybe_unused]] WSModD3D11Fullscreen* fullscreen) {
    return true;
}

/// Releases nothing.
void wsmod_d3d11_fullscreen_release([[maybe_unused]] WSModD3D11Fullscreen* fullscreen) {}

/// Binds nothing.
void wsmod_d3d11_fullscreen_size([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] const UINT width,
                                 [[maybe_unused]] const UINT height) {}

/// Binds nothing.
void wsmod_d3d11_fullscreen_bind([[maybe_unused]] ID3D11DeviceContext* context,
                                 [[maybe_unused]] const WSModD3D11Fullscreen* fullscreen,
                                 [[maybe_unused]] const UINT width, [[maybe_unused]] const UINT height) {}

/// A pass: checks what its shader reads.
void wsmod_d3d11_fullscreen_draw([[maybe_unused]] ID3D11DeviceContext* context) {
    CHECK(g_shader && g_target);
    const char* shader = g_shader->shader;
    if (strcmp(shader, "compose") != 0) {
        g_filter_passes++;
        CHECK(g_slots[CHARACTER_MAP] == &g_character_map && g_slots[SCENERY_MAP] == &g_scenery_map);
        CHECK((g_slots[BEFORE] != nullptr) == (strcmp(shader, "blocks") != 0));
    }
}

/// Names the shader by its code.
HRESULT wsmod_d3d11_create_pixel_shader([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                                        ID3D11PixelShader** shader) {
    const struct {
        const void* code;
        size_t size;
        const char* name;
    } known[] = {
            {shadows_filter_ps, sizeof shadows_filter_ps, "filter"},
            {shadows_compose_ps, sizeof shadows_compose_ps, "compose"},
            {shadows_blocks_ps, sizeof shadows_blocks_ps, "blocks"},
            {shadows_settle_ps, sizeof shadows_settle_ps, "settle"},
        };
    Thing* made = make();
    for (size_t i = 0; i < sizeof known / sizeof known[0]; i++) {
        if (known[i].size == size && memcmp(known[i].code, bytecode, size) == 0) {
            made->shader = known[i].name;
        }
    }
    CHECK(made->shader != nullptr);
    *shader = (ID3D11PixelShader*)made;
    return S_OK;
}

/// One stand-in is the target and the view, both of itself.
bool wsmod_d3d11_make_drawn([[maybe_unused]] ID3D11Device* device, [[maybe_unused]] DXGI_FORMAT format,
                            [[maybe_unused]] UINT width, [[maybe_unused]] UINT height, ID3D11RenderTargetView** target,
                            ID3D11ShaderResourceView** view) {
    Thing* made = make();
    *target = (ID3D11RenderTargetView*)made;
    *view = (ID3D11ShaderResourceView*)made;
    return true;
}

/// By the texture.
bool wsmod_d3d11_view_is_of(ID3D11View* view, const void* resource) {
    return view && ((const Thing*)view)->texture == resource;
}

/// The view's texture, as a depth target.
ID3D11Texture2D* wsmod_d3d11_view_texture(ID3D11View* view, D3D11_TEXTURE2D_DESC* desc) {
    const D3D11_TEXTURE2D_DESC what = {.BindFlags = D3D11_BIND_DEPTH_STENCIL, .SampleDesc = {.Count = 1}};
    *desc = what;
    return (ID3D11Texture2D*)view;
}

// the methods

static ULONG STDMETHODCALLTYPE add_ref([[maybe_unused]] ID3D11SamplerState* object) {
    return 1;
}

static ULONG STDMETHODCALLTYPE release([[maybe_unused]] ID3D11SamplerState* object) {
    return 1;
}

static void STDMETHODCALLTYPE sampler_desc(ID3D11SamplerState* sampler, D3D11_SAMPLER_DESC* desc) {
    const bool other = sampler == (ID3D11SamplerState*)&g_other_sampler;
    const D3D11_SAMPLER_DESC what = {
            .ComparisonFunc = other ? D3D11_COMPARISON_GREATER : D3D11_COMPARISON_LESS_EQUAL,
        };
    *desc = what;
}

static void STDMETHODCALLTYPE view_resource(ID3D11ShaderResourceView* view, ID3D11Resource** resource) {
    *resource = (ID3D11Resource*)view;
}

static HRESULT STDMETHODCALLTYPE make_buffer([[maybe_unused]] ID3D11Device* device,
                                             [[maybe_unused]] const D3D11_BUFFER_DESC* desc,
                                             [[maybe_unused]] const D3D11_SUBRESOURCE_DATA* data,
                                             ID3D11Buffer** buffer) {
    *buffer = (ID3D11Buffer*)make();
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE make_sampler([[maybe_unused]] ID3D11Device* device,
                                              [[maybe_unused]] const D3D11_SAMPLER_DESC* desc,
                                              ID3D11SamplerState** sampler) {
    *sampler = (ID3D11SamplerState*)make();
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE make_blend([[maybe_unused]] ID3D11Device* device,
                                            [[maybe_unused]] const D3D11_BLEND_DESC* desc, ID3D11BlendState** blend) {
    *blend = (ID3D11BlendState*)make();
    return S_OK;
}

static void STDMETHODCALLTYPE get_textures([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                           const UINT count, ID3D11ShaderResourceView** views) {
    CHECK(count == 1 && (first == 3 || first == 9));
    views[0] = (ID3D11ShaderResourceView*)(first == 3 ? &g_game_depth : &g_game_map);
}

static void STDMETHODCALLTYPE get_samplers([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                           const UINT count, ID3D11SamplerState** samplers) {
    CHECK(count == 1 && first == 9);
    samplers[0] = (ID3D11SamplerState*)(g_other_sampled ? &g_other_sampler : &g_game_sampler);
}

static void STDMETHODCALLTYPE get_viewports([[maybe_unused]] ID3D11DeviceContext* context, UINT* count,
                                            D3D11_VIEWPORT* viewports) {
    const D3D11_VIEWPORT whole = {.Width = 64, .Height = 32, .MaxDepth = 1};
    *count = 1;
    viewports[0] = whole;
}

static void STDMETHODCALLTYPE set_textures([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                           const UINT count, ID3D11ShaderResourceView* const* views) {
    for (UINT i = 0; i < count; i++) {
        const Thing* view = (const Thing*)views[i];
        const bool is_target = view && g_target && view->texture == g_target->texture;
        g_slots[first + i] = is_target ? nullptr : view;
    }
}

/// Binds a target; its texture is then no pass's input any more.
void wsmod_d3d11_set_targets([[maybe_unused]] ID3D11DeviceContext* context, const UINT count,
                             ID3D11RenderTargetView* const* targets,
                             [[maybe_unused]] ID3D11DepthStencilView* depth) {
    CHECK(count <= 1);
    g_target = count == 1 ? (const Thing*)targets[0] : nullptr;
    for (size_t i = 0; i < sizeof g_slots / sizeof g_slots[0]; i++) {
        if (g_target && g_slots[i] && g_slots[i]->texture == g_target->texture) {
            g_slots[i] = nullptr;
        }
    }
}

static void STDMETHODCALLTYPE set_shader([[maybe_unused]] ID3D11DeviceContext* context, ID3D11PixelShader* shader,
                                         [[maybe_unused]] ID3D11ClassInstance* const* instances,
                                         [[maybe_unused]] UINT count) {
    g_shader = (const Thing*)shader;
}

static void STDMETHODCALLTYPE set_samplers([[maybe_unused]] ID3D11DeviceContext* context, const UINT first,
                                           const UINT count, ID3D11SamplerState* const* samplers) {
    CHECK(first == 10 && count == 1); // s9 stays the game's, which the filter compares with
    g_plain_bound = samplers[0] != nullptr;
}

static void STDMETHODCALLTYPE set_constants([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] UINT first,
                                            [[maybe_unused]] UINT count,
                                            [[maybe_unused]] ID3D11Buffer* const* buffers) {}

static void STDMETHODCALLTYPE set_viewports([[maybe_unused]] ID3D11DeviceContext* context, [[maybe_unused]] UINT count,
                                            [[maybe_unused]] const D3D11_VIEWPORT* viewports) {}

static void STDMETHODCALLTYPE set_blend([[maybe_unused]] ID3D11DeviceContext* context,
                                        [[maybe_unused]] ID3D11BlendState* blend,
                                        [[maybe_unused]] const FLOAT factor[4], [[maybe_unused]] UINT mask) {}

static float g_sent_far_gone = -1.0f; // the same for from how far on nothing casts a shadow
static float g_sent_sunlight = -1.0f; // the sunlight in the filter's settings as they were last sent

/// Notes the sunlight sent.
static void STDMETHODCALLTYPE update([[maybe_unused]] ID3D11DeviceContext* context,
                                     [[maybe_unused]] ID3D11Resource* resource, [[maybe_unused]] UINT subresource,
                                     [[maybe_unused]] const D3D11_BOX* box, const void* data,
                                     [[maybe_unused]] UINT row, [[maybe_unused]] UINT slice) {
    static constexpr size_t SUNLIGHT_AT = 3; // cbuffer Filter in shadow_filter.hlsl
    static constexpr size_t FAR_GONE_AT = 26;
    const float* values = data;
    g_sent_sunlight = values[SUNLIGHT_AT];
    g_sent_far_gone = values[FAR_GONE_AT];
}

/// A lighting draw: the filter's three passes run.
static void light() {
    const WSModShadowFilterMaps maps = {
            .characters = {.view = (ID3D11ShaderResourceView*)&g_character_map},
            .scenery = {.view = (ID3D11ShaderResourceView*)&g_scenery_map},
        };
    g_filter_passes = 0;
    CHECK(wsmod_shadow_filter_draw((ID3D11DeviceContext*)&g_context, &maps));
    CHECK(g_filter_passes == 3);
    wsmod_shadow_filter_frame_end();
}

/// Fills the stand-ins' methods and runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_object_methods.AddRef = add_ref;
    g_object_methods.Release = release;
    g_object_methods.GetDesc = sampler_desc;
    static ID3D11ShaderResourceViewVtbl depth_methods;
    memcpy(&depth_methods, &g_object_methods, 3 * sizeof(void*)); // QueryInterface, AddRef, Release
    depth_methods.GetResource = view_resource;
    g_game_depth.methods = &depth_methods;
    g_device_methods.CreateBuffer = make_buffer;
    g_device_methods.CreateSamplerState = make_sampler;
    g_device_methods.CreateBlendState = make_blend;
    g_context_methods.PSGetShaderResources = get_textures;
    g_context_methods.PSGetSamplers = get_samplers;
    g_context_methods.RSGetViewports = get_viewports;
    g_context_methods.PSSetShaderResources = set_textures;
    g_context_methods.PSSetShader = set_shader;
    g_context_methods.PSSetSamplers = set_samplers;
    g_context_methods.PSSetConstantBuffers = set_constants;
    g_context_methods.RSSetViewports = set_viewports;
    g_context_methods.OMSetBlendState = set_blend;
    g_context_methods.UpdateSubresource = update;

    wsmod_shadow_filter_device_made((ID3D11Device*)&g_device, nullptr, 0.1f, 0.3f, 70.0f);
    light();
    light();
    CHECK(g_sent_sunlight == 1.0f);
    wsmod_shadow_filter_set_sunlight(0.25f);
    light();
    CHECK(g_sent_sunlight == 0.25f && g_plain_bound);
    // what is far off casts a shadow as far as the game surely has it in its map, and all does where that is not known
    static constexpr float VIEW_M = 600.0f;
    memcpy(g_scene + WSMOD_SCENE_VIEW_DISTANCE, &VIEW_M, sizeof VIEW_M);
    light();
    CHECK(g_sent_far_gone == 520.0f);
    g_in_world = false;
    light();
    CHECK(g_sent_far_gone == 0.0f);
    // a sampler that compares the other way around is not this game's: its own filter stays, and ours comes back with
    // the one that is
    const WSModShadowFilterMaps none = {};
    g_other_sampled = true;
    g_filter_passes = 0;
    CHECK(!wsmod_shadow_filter_draw((ID3D11DeviceContext*)&g_context, &none) && g_filter_passes == 0);
    CHECK(!wsmod_shadow_filter_draw((ID3D11DeviceContext*)&g_context, &none) && g_filter_passes == 0);
    g_other_sampled = false;
    light();
    return check_report();
}
