// shadow_filter - the shadows' own filter for the sun's shadow, put into the game's shadowed lighting (see
// shadow_filter.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_filter.h"

#include "shadow_cost.h"
#include "shadow_filter_shaders.h"
#include "shadow_sizes.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/fullscreen.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/lighting_draw.h"
#include "../../platform/d3d11/lighting_gbuffer.h"
#include "../../platform/d3d11/pass_state.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/game/world.h"
#include "../../platform/log.h"
#include "../../utils/fields.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

// fixed: chosen in game (2026-12), no longer settings
// every edge's softness; the filter's least radius (LEAST_RADIUS_TEXELS) decides: as sharp as the map allows
#define FILTER_RADIUS_M 0.01f
#define PENUMBRA_PER_M 0.005f // the radius grows by this a meter from what casts the shadow: about the sun's
// the same two for the characters' shadows, from the character map, whose texels are fine enough for a crisp edge: as
// soft as the sun's own (half a degree across), sharp at the feet
#define CHARACTER_RADIUS_M 0.003f
#define CHARACTER_PENUMBRA_PER_M 0.0046f
#define FILTER_MAX_RADIUS_M 0.4f // the filter's radius at most, and how far it looks for what casts a shadow
// only shadows cast from at most this far off the surface take sky light: characters' do, tree canopies' do not
#define AMBIENT_HEIGHT_M 3.0f

static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1; // for constant buffers bound with an offset; nullptr if there is none
static float g_distance_m; // how far from the camera shadows show
static float g_sunlight = 1.0f; // how much of its light the sun or moon gives

typedef struct {
    float radius_m;
    float penumbra_per_m;
    float max_radius_m;
    float sunlight; // how much of its light the sun or moon gives
    float ambient;
    float ambient_height_m;
    float characters; // 1: the character map is bound as t11
    float character_radius_m; // radius_m and penumbra_per_m for the characters' shadows
    float character_window[4]; // the character map's uv from the map's: uv * [0] + ([1], [2]); [3]: its fade-in
    float character_depth[2]; // its depth from the map's: depth * [0] + [1]
    float character_penumbra_per_m;
    float scenery; // 1: the scenery map is bound as t12
    float scenery_window[4]; // the same two for the scenery map
    float scenery_depth[2];
    float reach; // cb1[14].w for how far shadows show: 1 over the distance squared
    float ambient_in_shade; // as ambient, for a character's shadow in another
    float sunk_m; // how far something has sunk since the game's map was drawn, and since the scenery map was
    float scenery_sunk_m;
    float far_gone_m; // from how far over the ground nothing casts a shadow any more; 0: all does
    float unused;
} FilterSettings; // filter_ps's and compose_ps's cbuffer Filter
// a constant buffer's size must be a multiple of 16 bytes (Windows' D3D11 refuses others; DXVK does not)
static_assert(sizeof(FilterSettings) % 16 == 0, "FilterSettings is a constant buffer: a multiple of 16 bytes");

static struct {
    bool made;
    bool broken;
    WSModD3D11Fullscreen fullscreen; // the triangle, no-cull rasterizer, and no-depth states the passes draw with
    ID3D11PixelShader* filter;
    ID3D11PixelShader* compose;
    ID3D11PixelShader* blocks;
    ID3D11PixelShader* settle;
    ID3D11SamplerState* plain; // for the shaders' gathers
    ID3D11Buffer* settings; // FilterSettings
    FilterSettings values; // what it holds, once values_set
    bool values_set;
    ID3D11BlendState* put_in; // into the G-buffer's copy: its blue replaced, its alpha multiplied
    ID3D11SamplerState* game_sampler; // the last looked at, with a reference, so its address is not reused for another
    bool sampler_fits;
    UINT width; // the size of the G-buffer, and of our textures
    UINT height;
    ID3D11RenderTargetView* shadow_target; // filter_ps's result: the shadow, and the share of the sky light left
    ID3D11ShaderResourceView* shadow_view;
    // blocks_ps's result and settle_ps's: which blocks of pixels need no filtering
    ID3D11RenderTargetView* block_target[2];
    ID3D11ShaderResourceView* block_view[2];
    ID3D11Resource* depth; // the hardware depth the shadow was worked out from (identity only)
    bool shadow_fresh; // the shadow holds for the scene as it is now, in this frame
    unsigned worked_out_from; // the game's draws into the G-buffer then (WSModLightingGbuffer's changes)
    unsigned in_version; // the G-buffer's copy the shadow is in (its version); 0: none
    bool depth_target; // the game's depth target now is that depth, writable
} g_res;

static bool g_said_filter;
/// The filter last did its work then (GetTickCount64); 0: never.
static uint64_t g_worked_ms;
/// How long after that it counts as working: longer than a hitch.
static constexpr uint64_t WORKS_MS = 1000;
static bool g_said_no_filter;

/// Makes the filter's shaders, settings buffer and blend, rasterizer, and depth states the first time.
///
/// @return False if any of them failed, now or before (logged then).
static bool make_objects() {
    if (g_res.made) {
        return !g_res.broken;
    }
    g_res.made = true;
    const D3D11_BUFFER_DESC settings = {
            .ByteWidth = sizeof(FilterSettings), .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    const D3D11_SAMPLER_DESC plain = {
            .Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
            .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
            .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX,
        };
    const D3D11_BLEND_DESC put_in = {
            .RenderTarget[0] = {
                .BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ZERO,
                .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ZERO,
                .DestBlendAlpha = D3D11_BLEND_SRC_ALPHA, .BlendOpAlpha = D3D11_BLEND_OP_ADD,
                .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_BLUE | D3D11_COLOR_WRITE_ENABLE_ALPHA,
            },
        };
    const bool made = wsmod_d3d11_fullscreen_make(g_device, &g_res.fullscreen) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, shadows_filter_ps, sizeof shadows_filter_ps,
            &g_res.filter)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, shadows_compose_ps, sizeof shadows_compose_ps,
            &g_res.compose)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, shadows_blocks_ps, sizeof shadows_blocks_ps,
            &g_res.blocks)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, shadows_settle_ps, sizeof shadows_settle_ps,
            &g_res.settle)) &&
        SUCCEEDED(ID3D11Device_CreateSamplerState(g_device, &plain, &g_res.plain)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &settings, nullptr, &g_res.settings)) &&
        SUCCEEDED(ID3D11Device_CreateBlendState(g_device, &put_in, &g_res.put_in));
    if (!made) {
        wsmod_log("shadows: could not make the filter's shaders or states; the game's filter stays");
        g_res.broken = true;
        wsmod_d3d11_fullscreen_release(&g_res.fullscreen);
        WSMOD_RELEASE_CLEAR(g_res.filter);
        WSMOD_RELEASE_CLEAR(g_res.compose);
        WSMOD_RELEASE_CLEAR(g_res.blocks);
        WSMOD_RELEASE_CLEAR(g_res.settle);
        WSMOD_RELEASE_CLEAR(g_res.plain);
        WSMOD_RELEASE_CLEAR(g_res.settings);
        WSMOD_RELEASE_CLEAR(g_res.put_in);
    }
    return made;
}

/// Our textures at the G-buffer's size (the shadow and the blocks), made again when that changes.
///
/// @param width   The size.
/// @param height  Its height.
/// @return False if they cannot be made, now or the last time for that size.
static bool have_textures(const UINT width, const UINT height) {
    if (width == g_res.width && height == g_res.height) {
        return g_res.shadow_view != nullptr;
    }
    WSMOD_RELEASE_CLEAR(g_res.shadow_target);
    WSMOD_RELEASE_CLEAR(g_res.shadow_view);
    for (int i = 0; i < 2; i++) {
        WSMOD_RELEASE_CLEAR(g_res.block_target[i]);
        WSMOD_RELEASE_CLEAR(g_res.block_view[i]);
    }
    g_res.shadow_fresh = false;
    g_res.width = width;
    g_res.height = height;
    const UINT blocks_wide = (width + WSMOD_SHADOW_BLOCK - 1) / WSMOD_SHADOW_BLOCK;
    const UINT blocks_high = (height + WSMOD_SHADOW_BLOCK - 1) / WSMOD_SHADOW_BLOCK;
    constexpr DXGI_FORMAT block_format = DXGI_FORMAT_R8G8B8A8_UNORM;
    const bool made = wsmod_d3d11_make_drawn(g_device, block_format, blocks_wide, blocks_high, &g_res.block_target[0],
                                             &g_res.block_view[0]) &&
        wsmod_d3d11_make_drawn(g_device, block_format, blocks_wide, blocks_high, &g_res.block_target[1],
                               &g_res.block_view[1]) &&
        wsmod_d3d11_make_drawn(g_device, DXGI_FORMAT_R10G10B10A2_UNORM, width, height, &g_res.shadow_target,
                               &g_res.shadow_view);
    if (!made) {
        WSMOD_RELEASE_CLEAR(g_res.shadow_view); // marks the size as unusable
        if (!g_said_no_filter) {
            g_said_no_filter = true;
            wsmod_log("shadows: could not make the filter's %ux%u textures; the game's filter stays", width, height);
        }
    }
    return made;
}

/// Whether the game's comparison sampler says lit where nothing is nearer the light, as the filter's shaders take it
/// to. Looked at once for each.
///
/// @param game  The lighting draw's s9.
/// @return False if it compares another way (logged): the game's filter stays.
static bool sampler_fits(ID3D11SamplerState* game) {
    if (game == g_res.game_sampler) {
        return g_res.sampler_fits;
    }
    WSMOD_RELEASE(g_res.game_sampler);
    ID3D11SamplerState_AddRef(game);
    g_res.game_sampler = game;
    D3D11_SAMPLER_DESC desc;
    ID3D11SamplerState_GetDesc(game, &desc);
    const D3D11_COMPARISON_FUNC comparison = desc.ComparisonFunc;
    g_res.sampler_fits = comparison == D3D11_COMPARISON_LESS || comparison == D3D11_COMPARISON_LESS_EQUAL;
    wsmod_log("shadows: the game's shadow sampler: filter 0x%x, comparison %d, address %d/%d, border %.2f%s",
              (unsigned)desc.Filter, (int)comparison, (int)desc.AddressU, (int)desc.AddressV,
              (double)desc.BorderColor[0],
              g_res.sampler_fits ? "" : "; that is not the way this knows, and the game's filter stays");
    return g_res.sampler_fits;
}

/// The next frame's is another, whatever the game draws.
void wsmod_shadow_filter_frame_end() {
    g_res.shadow_fresh = false;
}

/// How far off what casts a shadow may be: the game's map has it while it is within the view distance of the player, and
/// its shadow shows as far from the camera as shadows do, which is a little behind them.
///
/// @return The distance over the ground, in meters; 0 if it is not known.
static float far_gone() {
    static constexpr float CAMERA_BEHIND_M = 10.0f;
    const uint8_t* scene = wsmod_world_scene();
    if (!scene) {
        return 0.0f;
    }
    return fmaxf(wsmod_float_at(scene, WSMOD_SCENE_VIEW_DISTANCE) - g_distance_m - CAMERA_BEHIND_M, 0.0f);
}

/// The pixel-shader slots the filter's passes bind their own objects in: b2, t10-t13, and s10. (The
/// maps are compared with the game's own sampler, s9.)
static const WSModD3D11PassSlots PASS_SLOTS = {
        .constants = {.first = 2, .count = 1}, .textures = {.first = 10, .count = 4},
        .samplers = {.first = 10, .count = 1},
    };

/// The filter's passes, as needed: the shadow (from the lighting's own cb0, cb1, t2, t3, and t9, still bound), then
/// that put into the G-buffer's copy. The pipeline's state is put back, but for t2, which is the game's.
///
/// @param context  The immediate context.
/// @param maps     The maps of what is around the player.
/// @param gbuffer  The G-buffer, its copy without a shadow if one has to be put in.
static void run_passes(ID3D11DeviceContext* context, const WSModShadowFilterMaps* maps,
                       const WSModLightingGbuffer* gbuffer) {
    WSModD3D11PassState saved;
    wsmod_d3d11_pass_state_save(context, g_context1, &PASS_SLOTS, &saved);
    constexpr FLOAT no_factor[4] = {};
    wsmod_d3d11_fullscreen_bind(context, &g_res.fullscreen, g_res.width, g_res.height);
    ID3D11DeviceContext_PSSetShaderResources(context, 2, 1, &gbuffer->game); // ssao may have given the draw the copy
    ID3D11DeviceContext_PSSetConstantBuffers(context, 2, 1, &g_res.settings);
    FilterSettings values = g_res.values;
    values.characters = maps->characters.view ? 1.0f : 0.0f;
    values.scenery = maps->scenery.view ? 1.0f : 0.0f;
    values.sunlight = g_sunlight;
    memcpy(values.character_window, maps->characters.window, sizeof values.character_window);
    memcpy(values.character_depth, maps->characters.depth, sizeof values.character_depth);
    memcpy(values.scenery_window, maps->scenery.window, sizeof values.scenery_window);
    memcpy(values.scenery_depth, maps->scenery.depth, sizeof values.scenery_depth);
    values.sunk_m = maps->sunk_m;
    values.scenery_sunk_m = maps->scenery.sunk_m;
    values.far_gone_m = far_gone();
    if (!g_res.values_set || memcmp(&values, &g_res.values, sizeof values) != 0) {
        g_res.values = values;
        ID3D11DeviceContext_UpdateSubresource(context, (ID3D11Resource*)g_res.settings, 0, nullptr, &g_res.values, 0,
                                              0);
        g_res.values_set = true;
    }
    if (!g_res.shadow_fresh) {
        const int timing = wsmod_shadow_cost_begin(context, WSMOD_SHADOW_COST_FILTER);
        ID3D11DeviceContext_OMSetBlendState(context, nullptr, no_factor, 0xffffffff);
        ID3D11ShaderResourceView* const none = nullptr;
        ID3D11DeviceContext_PSSetSamplers(context, 10, 1, &g_res.plain);
        ID3D11ShaderResourceView* const views[2] = {maps->characters.view, maps->scenery.view};
        ID3D11DeviceContext_PSSetShaderResources(context, 11, 2, views);
        // which blocks are wholly lit or shaded, then that carried on where a penumbra is wide, then the filter for the
        // rest: each reads the one before as t13
        const UINT blocks_wide = (g_res.width + WSMOD_SHADOW_BLOCK - 1) / WSMOD_SHADOW_BLOCK;
        const UINT blocks_high = (g_res.height + WSMOD_SHADOW_BLOCK - 1) / WSMOD_SHADOW_BLOCK;
        ID3D11RenderTargetView* const targets[3] = {
                g_res.block_target[0], g_res.block_target[1], g_res.shadow_target,
            };
        ID3D11ShaderResourceView* const before[3] = {nullptr, g_res.block_view[0], g_res.block_view[1]};
        ID3D11PixelShader* const shaders[3] = {g_res.blocks, g_res.settle, g_res.filter};
        for (int i = 0; i < 3; i++) {
            ID3D11DeviceContext_PSSetShaderResources(context, 13, 1, &none);
            wsmod_d3d11_set_targets(context, 1, &targets[i], nullptr);
            wsmod_d3d11_fullscreen_size(context, i < 2 ? blocks_wide : g_res.width, i < 2 ? blocks_high : g_res.height);
            ID3D11DeviceContext_PSSetShaderResources(context, 13, 1, &before[i]);
            ID3D11DeviceContext_PSSetShader(context, shaders[i], nullptr, 0);
            wsmod_d3d11_fullscreen_draw(context);
        }
        g_res.shadow_fresh = true;
        wsmod_shadow_cost_end(context, timing);
    }
    if (g_res.in_version != gbuffer->version) {
        const int timing = wsmod_shadow_cost_begin(context, WSMOD_SHADOW_COST_COPY);
        wsmod_d3d11_set_targets(context, 1, &gbuffer->copy, nullptr);
        ID3D11DeviceContext_OMSetBlendState(context, g_res.put_in, no_factor, 0xffffffff);
        ID3D11DeviceContext_PSSetShaderResources(context, 10, 1, &g_res.shadow_view);
        ID3D11DeviceContext_PSSetShader(context, g_res.compose, nullptr, 0);
        wsmod_d3d11_fullscreen_draw(context);
        g_res.in_version = gbuffer->version;
        wsmod_shadow_cost_end(context, timing);
    }
    wsmod_d3d11_pass_state_restore(context, g_context1, &saved);
}

/// Works the shadow out if it is not fresh, puts it into the G-buffer's copy if it is not in there, and binds that.
bool wsmod_shadow_filter_draw(ID3D11DeviceContext* context, const WSModShadowFilterMaps* maps) {
    if (!make_objects()) {
        return false;
    }
    ID3D11ShaderResourceView* depth = wsmod_lighting_draw_depth(context, nullptr);
    ID3D11ShaderResourceView* map = nullptr;
    ID3D11SamplerState* sampler = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(context, 9, 1, &map);
    ID3D11DeviceContext_PSGetSamplers(context, 9, 1, &sampler);
    WSModLightingGbuffer gbuffer;
    const bool all_bound = depth && map && sampler;
    const bool filtered = all_bound && wsmod_lighting_gbuffer_open(context, &gbuffer) &&
        wsmod_lighting_draw_covers(context, gbuffer.width, gbuffer.height) &&
        have_textures(gbuffer.width, gbuffer.height) && sampler_fits(sampler);
    if (filtered) {
        if (!wsmod_d3d11_view_is_of((ID3D11View*)depth, g_res.depth) || gbuffer.changes != g_res.worked_out_from) {
            ID3D11Resource* resource = nullptr;
            ID3D11ShaderResourceView_GetResource(depth, &resource);
            g_res.depth = resource; // identity only
            WSMOD_RELEASE(resource);
            g_res.worked_out_from = gbuffer.changes;
            g_res.shadow_fresh = false;
        }
        if (!g_res.shadow_fresh && g_res.in_version == gbuffer.version) {
            wsmod_lighting_gbuffer_renew(context, true, &gbuffer); // the shadow in there is the one to be replaced
        }
        run_passes(context, maps, &gbuffer);
        wsmod_lighting_gbuffer_bind(context);
        g_worked_ms = GetTickCount64();
        if (!g_said_filter) {
            g_said_filter = true;
            wsmod_log("shadows: filtering the sun's shadows at %ux%u (radius %.0f cm, %.1f cm more a meter from what "
                      "casts them, at most %.0f cm)", g_res.width, g_res.height,
                      (double)(FILTER_RADIUS_M * 100), (double)(PENUMBRA_PER_M * 100),
                      (double)(FILTER_MAX_RADIUS_M * 100));
        }
    }
    WSMOD_RELEASE(depth);
    WSMOD_RELEASE(map);
    WSMOD_RELEASE(sampler);
    return filtered;
}

/// By g_worked_ms.
bool wsmod_shadow_filter_works() {
    return g_worked_ms != 0 && GetTickCount64() - g_worked_ms < WORKS_MS;
}

/// Notes whether it is the depth the shadow was worked out from, writable.
void wsmod_shadow_filter_targets_set(ID3D11DepthStencilView* depth) {
    g_res.depth_target = false;
    if (wsmod_d3d11_view_is_of((ID3D11View*)depth, g_res.depth)) {
        D3D11_DEPTH_STENCIL_VIEW_DESC desc;
        ID3D11DepthStencilView_GetDesc(depth, &desc);
        g_res.depth_target = !(desc.Flags & D3D11_DSV_READ_ONLY_DEPTH);
    }
}

static ID3D11DepthStencilState* g_last_depth_state; // the last state looked at, with a reference
static bool g_last_depth_writes;

/// The shadow is lost if the draw writes the scene's depth. (One into the G-buffer: WSModLightingGbuffer's changes.)
void wsmod_shadow_filter_draw_seen(ID3D11DeviceContext* context) {
    if (!g_res.shadow_fresh || !g_res.depth_target) {
        return;
    }
    bool writes = true; // the default state writes depth
    ID3D11DepthStencilState* state = nullptr;
    UINT stencil_ref = 0;
    ID3D11DeviceContext_OMGetDepthStencilState(context, &state, &stencil_ref);
    if (state && state == g_last_depth_state) {
        writes = g_last_depth_writes;
        ID3D11DepthStencilState_Release(state);
    }
    else if (state) {
        D3D11_DEPTH_STENCIL_DESC desc;
        ID3D11DepthStencilState_GetDesc(state, &desc);
        writes = desc.DepthEnable && desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL;
        WSMOD_RELEASE(g_last_depth_state);
        g_last_depth_state = state; // keeps the reference, so its address is not reused while remembered
        g_last_depth_writes = writes;
    }
    if (writes) {
        g_res.shadow_fresh = false;
    }
}

/// Keeps them, in the filter's settings.
void wsmod_shadow_filter_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1, const float ambient,
                                     const float ambient_in_shade, const float distance_m) {
    g_device = device;
    g_context1 = context1;
    g_distance_m = distance_m;
    const FilterSettings values = {
            .radius_m = FILTER_RADIUS_M, .penumbra_per_m = PENUMBRA_PER_M, .max_radius_m = FILTER_MAX_RADIUS_M,
            .ambient = ambient, .ambient_height_m = AMBIENT_HEIGHT_M, .character_radius_m = CHARACTER_RADIUS_M,
            .character_penumbra_per_m = CHARACTER_PENUMBRA_PER_M, .reach = 1.0f / (distance_m * distance_m),
            .ambient_in_shade = ambient_in_shade,
        };
    g_res.values = values; // sent with the first passes
}

/// The shadow is lost.
void wsmod_shadow_filter_map_new() {
    g_res.shadow_fresh = false;
}

/// Sent with the next passes.
void wsmod_shadow_filter_set_sunlight(const float share) {
    g_sunlight = share;
}
