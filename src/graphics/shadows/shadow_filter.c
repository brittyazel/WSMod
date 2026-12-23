// shadow_filter - the shadows' own filter for the sun's shadow, put into the game's shadowed lighting (see
// shadow_filter.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_filter.h"

#include "shadow_cost.h"
#include "shadow_filter_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/fullscreen.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/pass_state.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/log.h"
#include "../../utils/frame_fresh.h"

#include <math.h>
#include <string.h>

// fixed: chosen in game (2026-12), no longer settings
// every edge's softness; the filter's least radius (LEAST_RADIUS_TEXELS) decides: as sharp as the map allows
#define FILTER_RADIUS_M 0.01f
#define PENUMBRA_PER_M 0.005f // the radius grows by this a metre from what casts the shadow: about the sun's
// the same two for the characters' shadows, from the character map, whose texels are fine enough for a crisp edge: as
// soft as the sun's own (half a degree across), sharp at the feet
#define CHARACTER_RADIUS_M 0.003f
#define CHARACTER_PENUMBRA_PER_M 0.0046f
#define FILTER_MAX_RADIUS_M 0.4f // the filter's radius at most, and how far it looks for what casts a shadow
// only shadows cast from at most this far off the surface take sky light: characters' do, tree canopies' do not
#define AMBIENT_HEIGHT_M 3.0f

static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1; // for constant buffers bound with an offset; nullptr if there is none
static float g_ambient; // shadow_darkness_percent / 100: how much of the sky's light a shadow takes away
static float g_far_depth = 1.0f; // nothing there, for the game's comparison: the character map is cleared to it
static WSModShadowFilterCounts g_counts; // since the last take

typedef struct {
    float radius_m;
    float penumbra_per_m;
    float max_radius_m;
    float blocked_sign;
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
    float unused[2];
} FilterSettings; // filter_ps's and compose_ps's cbuffer Filter
// a constant buffer's size must be a multiple of 16 bytes (Windows' D3D11 refuses others; DXVK does not)
static_assert(sizeof(FilterSettings) % 16 == 0, "FilterSettings is a constant buffer: a multiple of 16 bytes");

/// What nearest_ps and spread_ps are given.
typedef struct {
    float used[4];
    int32_t spread;
    int32_t unused[3];
} OverviewSettings; // cbuffer Overview
static_assert(sizeof(OverviewSettings) % 16 == 0, "OverviewSettings is a constant buffer: a multiple of 16 bytes");

/// The overview of one of the maps of what is around the player, which spares most pixels the filtering of it.
typedef struct {
    ID3D11RenderTargetView* target[2]; ///< [0] nearest_ps's result, [1] spread_ps's: the overview.
    ID3D11ShaderResourceView* view[2];
    bool holds;
    unsigned drawing; ///< The drawing of the map it was made from (WSModShadowFilterMap's).
} Overview;

/// Texels of a map, each way, to a texel of its overview (shadow_filter.hlsl's TILE).
#define OVERVIEW_TILE 32
/// Pixels, each way, to a texel of blocks_ps's result (its BLOCK).
#define BLOCK_PIXELS 4

static struct {
    bool made;
    bool broken;
    WSModD3D11Fullscreen fullscreen; // the triangle, no-cull rasterizer and no-depth states the passes draw with
    ID3D11PixelShader* filter;
    ID3D11PixelShader* compose;
    ID3D11PixelShader* blocks;
    ID3D11PixelShader* settle;
    ID3D11PixelShader* nearest;
    ID3D11PixelShader* spread;
    ID3D11Buffer* overview_settings; // OverviewSettings
    ID3D11SamplerState* plain; // for the overviews' gathers
    Overview overviews[2]; // the characters' and the scenery's
    ID3D11Buffer* settings; // FilterSettings; blocked_sign follows the game's sampler
    FilterSettings values; // what it holds
    bool values_set;
    ID3D11BlendState* write_blue;
    // the game's comparison sampler, and ours: the same with bilinear filtering
    ID3D11SamplerState* game_sampler; // with a reference, so its address is not reused for another
    ID3D11SamplerState* sampler;
    // the game's G-buffer texture, and ours for its size
    ID3D11Resource* gbuffer; // with a reference
    UINT width;
    UINT height;
    ID3D11Texture2D* copy; // the G-buffer texture's copy, with our shadow in its blue
    ID3D11RenderTargetView* copy_target;
    ID3D11ShaderResourceView* copy_view;
    ID3D11RenderTargetView* shadow_target; // filter_ps's result: the shadow, and the share of the sky light left
    ID3D11ShaderResourceView* shadow_view;
    // blocks_ps's result and settle_ps's: which blocks of pixels need no filtering
    ID3D11RenderTargetView* block_target[2];
    ID3D11ShaderResourceView* block_view[2];
    ID3D11Resource* depth; // the hardware depth the shadow was worked out from (identity only)
    // whether the shadow, and the copy, hold for the scene as it is now; a pass that only the frame's end made run is
    // counted (stale_reuses)
    WSModFrameFresh shadow_freshness;
    WSModFrameFresh copy_freshness;
    unsigned stale_reuses; // filter passes that would have reused an earlier frame's shadow or copy
    bool depth_target; // the game's depth target now is that depth, writable
    bool gbuffer_target; // the G-buffer texture is one of the game's render targets now
    bool in_passes; // our own OMSetRenderTargets calls are not the game's
} g_res;

static bool g_gbuffer_swapped;
static ID3D11ShaderResourceView* g_saved_gbuffer; // the game's t2, with a reference
static bool g_said_filter;
/// The filter last did its work then (GetTickCount64); 0: never.
static uint64_t g_worked_ms;
/// How long after that it counts as working: longer than a hitch.
static constexpr uint64_t WORKS_MS = 1000;
static bool g_said_no_filter;

/// Makes the filter's shaders, settings buffer and blend, rasterizer and depth states the first time.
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
    const D3D11_BUFFER_DESC overview = {
            .ByteWidth = sizeof(OverviewSettings), .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    const D3D11_SAMPLER_DESC plain = {
            .Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
            .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
            .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX,
        };
    D3D11_BLEND_DESC blue = {};
    blue.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_BLUE | D3D11_COLOR_WRITE_ENABLE_ALPHA;
    const bool made = wsmod_d3d11_fullscreen_make(g_device, &g_res.fullscreen) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, shadows_filter_ps, sizeof shadows_filter_ps,
            &g_res.filter)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, shadows_compose_ps, sizeof shadows_compose_ps,
            &g_res.compose)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, shadows_blocks_ps, sizeof shadows_blocks_ps,
            &g_res.blocks)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, shadows_settle_ps, sizeof shadows_settle_ps,
            &g_res.settle)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, shadows_nearest_ps, sizeof shadows_nearest_ps,
            &g_res.nearest)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, shadows_spread_ps, sizeof shadows_spread_ps,
            &g_res.spread)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &overview, nullptr, &g_res.overview_settings)) &&
        SUCCEEDED(ID3D11Device_CreateSamplerState(g_device, &plain, &g_res.plain)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &settings, nullptr, &g_res.settings)) &&
        SUCCEEDED(ID3D11Device_CreateBlendState(g_device, &blue, &g_res.write_blue));
    if (!made) {
        wsmod_log("shadows: could not make the filter's shaders or states; the game's filter stays");
        g_res.broken = true;
        wsmod_d3d11_fullscreen_release(&g_res.fullscreen);
        WSMOD_RELEASE_CLEAR(g_res.filter);
        WSMOD_RELEASE_CLEAR(g_res.compose);
        WSMOD_RELEASE_CLEAR(g_res.blocks);
        WSMOD_RELEASE_CLEAR(g_res.settle);
        WSMOD_RELEASE_CLEAR(g_res.nearest);
        WSMOD_RELEASE_CLEAR(g_res.spread);
        WSMOD_RELEASE_CLEAR(g_res.overview_settings);
        WSMOD_RELEASE_CLEAR(g_res.plain);
        WSMOD_RELEASE_CLEAR(g_res.settings);
        WSMOD_RELEASE_CLEAR(g_res.write_blue);
    }
    return made;
}

/// Releases the textures made for the G-buffer at its size (the copy and the shadow), so they are made again for
/// a new G-buffer texture.
static void forget_textures() {
    WSMOD_RELEASE(g_res.gbuffer);
    WSMOD_RELEASE(g_res.copy);
    WSMOD_RELEASE(g_res.copy_target);
    WSMOD_RELEASE(g_res.copy_view);
    WSMOD_RELEASE_CLEAR(g_res.shadow_target);
    WSMOD_RELEASE_CLEAR(g_res.shadow_view);
    for (int i = 0; i < 2; i++) {
        WSMOD_RELEASE_CLEAR(g_res.block_target[i]);
        WSMOD_RELEASE_CLEAR(g_res.block_view[i]);
    }
    g_res.gbuffer = nullptr;
    g_res.copy = nullptr;
    g_res.copy_target = nullptr;
    g_res.copy_view = nullptr;
    wsmod_frame_fresh_lost(&g_res.shadow_freshness);
    wsmod_frame_fresh_lost(&g_res.copy_freshness);
}

/// Makes a texture our passes draw into and read (one mip); its views keep it.
///
/// @param format  Its format.
/// @param width   Its width, in texels.
/// @param height  Its height.
/// @param target  Receives the render-target view.
/// @param view    Receives the shader-resource view.
/// @return False if one of the three could not be made; what was made is left for the caller to release.
static bool make_drawn(const DXGI_FORMAT format, const UINT width, const UINT height, ID3D11RenderTargetView** target,
                       ID3D11ShaderResourceView** view) {
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format,
            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE,
        };
    ID3D11Texture2D* texture = nullptr;
    if (FAILED(wsmod_d3d11_create_texture_2d(g_device, &desc, nullptr, &texture))) {
        return false;
    }
    const bool made =
        SUCCEEDED(ID3D11Device_CreateRenderTargetView(g_device, (ID3D11Resource*)texture, nullptr, target)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)texture, nullptr, view));
    ID3D11Texture2D_Release(texture);
    return made;
}

/// Our textures for the G-buffer texture behind `view` (the copy, the shadow and the blocks), made once per texture:
/// those for another texture are released first.
///
/// @param view  The lighting draw's t2.
/// @return False if they cannot be made for it (not a single 2D texture, or making one failed).
static bool have_textures(ID3D11ShaderResourceView* view) {
    ID3D11Resource* resource = nullptr;
    ID3D11ShaderResourceView_GetResource(view, &resource);
    if (!resource) {
        return false;
    }
    if (resource == g_res.gbuffer) {
        ID3D11Resource_Release(resource);
        return g_res.copy_view != nullptr;
    }
    forget_textures();
    g_res.gbuffer = resource; // keeps the reference
    D3D11_TEXTURE2D_DESC desc;
    if (!wsmod_d3d11_texture_desc(resource, &desc)) {
        return false;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc;
    ID3D11ShaderResourceView_GetDesc(view, &view_desc);
    const UINT copy_binds = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    const D3D11_TEXTURE2D_DESC copy = wsmod_d3d11_texture_like(&desc, copy_binds);
    const D3D11_RENDER_TARGET_VIEW_DESC copy_target = {
            .Format = view_desc.Format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D,
        };
    const UINT blocks_wide = (desc.Width + BLOCK_PIXELS - 1) / BLOCK_PIXELS;
    const UINT blocks_high = (desc.Height + BLOCK_PIXELS - 1) / BLOCK_PIXELS;
    const bool made = desc.SampleDesc.Count == 1 && desc.ArraySize == 1 &&
        view_desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D &&
        SUCCEEDED(wsmod_d3d11_create_texture_2d(g_device, &copy, nullptr, &g_res.copy)) &&
        SUCCEEDED(ID3D11Device_CreateRenderTargetView(g_device, (ID3D11Resource*)g_res.copy, &copy_target,
            &g_res.copy_target)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)g_res.copy, &view_desc,
            &g_res.copy_view)) &&
        make_drawn(DXGI_FORMAT_R10G10B10A2_UNORM, desc.Width, desc.Height, &g_res.shadow_target, &g_res.shadow_view) &&
        make_drawn(DXGI_FORMAT_R8G8B8A8_UNORM, blocks_wide, blocks_high, &g_res.block_target[0],
            &g_res.block_view[0]) &&
        make_drawn(DXGI_FORMAT_R8G8B8A8_UNORM, blocks_wide, blocks_high, &g_res.block_target[1],
            &g_res.block_view[1]);
    if (!made) {
        if (!g_said_no_filter) {
            g_said_no_filter = true;
            wsmod_log("shadows: could not copy the G-buffer texture (%ux%u, format %u, view format %u); the game's "
                      "filter stays", desc.Width, desc.Height, (unsigned)desc.Format, (unsigned)view_desc.Format);
        }
        WSMOD_RELEASE(g_res.copy_view);
        g_res.copy_view = nullptr; // marks the texture as unusable
        return false;
    }
    g_res.width = desc.Width;
    g_res.height = desc.Height;
    return true;
}

/// Our sampler for the game's comparison sampler `game`: the same, with bilinear filtering; and the sign of a blocked
/// comparison into the filter's settings, and the character map's clear depth. Made once per game sampler.
///
/// @param game  The lighting draw's s9.
/// @return False if its comparison is not LESS, LESS_EQUAL, GREATER or GREATER_EQUAL, or ours could not be made.
static bool have_sampler(ID3D11SamplerState* game) {
    if (game == g_res.game_sampler) {
        return g_res.sampler != nullptr;
    }
    WSMOD_RELEASE(g_res.game_sampler);
    WSMOD_RELEASE(g_res.sampler);
    g_res.sampler = nullptr;
    ID3D11SamplerState_AddRef(game);
    g_res.game_sampler = game;
    D3D11_SAMPLER_DESC desc;
    ID3D11SamplerState_GetDesc(game, &desc);
    const D3D11_FILTER game_filter = desc.Filter;
    desc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    const D3D11_COMPARISON_FUNC f = desc.ComparisonFunc;
    const bool passes_below = f == D3D11_COMPARISON_LESS || f == D3D11_COMPARISON_LESS_EQUAL;
    const bool passes_above = f == D3D11_COMPARISON_GREATER || f == D3D11_COMPARISON_GREATER_EQUAL;
    if (!passes_below && !passes_above) {
        wsmod_log("shadows: the game's shadow sampler compares with function %d; the game's filter stays", (int)f);
        return false;
    }
    if (FAILED(ID3D11Device_CreateSamplerState(g_device, &desc, &g_res.sampler))) {
        g_res.sampler = nullptr;
        return false;
    }
    const FilterSettings values = {
            .radius_m = FILTER_RADIUS_M, .penumbra_per_m = PENUMBRA_PER_M, .max_radius_m = FILTER_MAX_RADIUS_M,
            .blocked_sign = passes_below ? 1.0f : -1.0f, .ambient = g_ambient,
            .ambient_height_m = AMBIENT_HEIGHT_M, .character_radius_m = CHARACTER_RADIUS_M,
            .character_penumbra_per_m = CHARACTER_PENUMBRA_PER_M,
        };
    g_res.values = values;
    g_res.values_set = false; // sent with the filter's next passes
    g_far_depth = passes_below ? 1.0f : 0.0f; // nothing there: further than anything, for the game's comparison
    wsmod_log(
        "shadows: the game's shadow sampler: filter 0x%x, comparison %d, address %d/%d, border %.2f; ours filters "
        "bilinearly", (unsigned)game_filter, (int)f, (int)desc.AddressU, (int)desc.AddressV,
        (double)desc.BorderColor[0]);
    return true;
}

/// At the filter's passes: counts, and logs, a pass that runs only because the frame's end made the shadow or the
/// copy stale (wsmod_shadow_filter_frame_end): without that, this lighting draw would have read an earlier frame's.
static void note_stale_reuse() {
    const bool shadow_stale = wsmod_frame_fresh_take_stale(&g_res.shadow_freshness);
    const bool copy_stale = wsmod_frame_fresh_take_stale(&g_res.copy_freshness);
    if (!shadow_stale && !copy_stale) {
        return;
    }
    const unsigned count = ++g_res.stale_reuses;
    if (count == 1 || count % 600 == 0) {
        wsmod_log("shadows: the filter would have reused an earlier frame's shadow (%u times so far); worked out "
                  "again", count);
    }
}

/// The shadow and the copy are no longer fresh; whether they were is carried.
void wsmod_shadow_filter_frame_end() {
    wsmod_frame_fresh_frame_end(&g_res.shadow_freshness);
    wsmod_frame_fresh_frame_end(&g_res.copy_freshness);
}

/// The pixel-shader slots the filter's passes bind their own objects in: b1-b3, t10-t15 and s10-s11.
static const WSModD3D11PassSlots PASS_SLOTS = {
        .constants = {.first = 1, .count = 3}, .textures = {.first = 10, .count = 6},
        .samplers = {.first = 10, .count = 2},
    };

/// Makes an overview's textures for a map, the first time.
///
/// @param overview  The overview.
/// @param size      Its size, in its own texels each way.
/// @return False if one could not be made.
static bool have_overview(Overview* overview, const UINT size) {
    if (overview->view[1]) {
        return true;
    }
    const bool made = make_drawn(DXGI_FORMAT_R16_UNORM, size, size, &overview->target[0], &overview->view[0]) &&
        make_drawn(DXGI_FORMAT_R16_UNORM, size, size, &overview->target[1], &overview->view[1]);
    if (!made) {
        for (int i = 0; i < 2; i++) {
            WSMOD_RELEASE_CLEAR(overview->target[i]);
            WSMOD_RELEASE_CLEAR(overview->view[i]);
        }
    }
    return made;
}

/// Works out a map's overview, unless it is of the map as it is now. In the filter's passes: the triangle, its states
/// and the filter's settings are bound.
///
/// @param c         The immediate context.
/// @param overview  The overview.
/// @param map       The map; one without a view has none.
/// @return Its view, or nullptr if there is none: the map must be left out.
static ID3D11ShaderResourceView* overview_of(ID3D11DeviceContext* c, Overview* overview,
                                             const WSModShadowFilterMap* map) {
    if (!map->view) {
        return nullptr;
    }
    if (overview->holds && overview->drawing == map->drawing) {
        return overview->view[1];
    }
    UINT width = 0;
    UINT height = 0;
    wsmod_d3d11_view_size((ID3D11View*)map->view, &width, &height);
    const UINT size = width / OVERVIEW_TILE;
    if (!size || !have_overview(overview, size)) {
        return nullptr;
    }
    // the search reaches this many of the map's texels, and a bilinear comparison one more
    const float reach = FILTER_MAX_RADIUS_M / map->size_m * (float)width + 2.0f;
    OverviewSettings settings = {.spread = (int32_t)ceilf(reach / (float)OVERVIEW_TILE)};
    memcpy(settings.used, map->used, sizeof settings.used);
    ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource*)g_res.overview_settings, 0, nullptr, &settings, 0, 0);
    const D3D11_VIEWPORT viewport = {.Width = (FLOAT)size, .Height = (FLOAT)size, .MaxDepth = 1.0f};
    ID3D11DeviceContext_RSSetViewports(c, 1, &viewport);
    ID3D11DeviceContext_PSSetConstantBuffers(c, 3, 1, &g_res.overview_settings);
    ID3D11ShaderResourceView* const sources[2] = {map->view, overview->view[0]};
    ID3D11PixelShader* const shaders[2] = {g_res.nearest, g_res.spread};
    ID3D11ShaderResourceView* const none = nullptr;
    for (int i = 0; i < 2; i++) {
        ID3D11DeviceContext_PSSetShaderResources(c, 15, 1, &none);
        ID3D11DeviceContext_OMSetRenderTargets(c, 1, &overview->target[i], nullptr);
        ID3D11DeviceContext_PSSetShaderResources(c, 15, 1, &sources[i]);
        ID3D11DeviceContext_PSSetShader(c, shaders[i], nullptr, 0);
        wsmod_d3d11_fullscreen_draw(c);
    }
    ID3D11DeviceContext_PSSetShaderResources(c, 15, 1, &none);
    overview->holds = true;
    overview->drawing = map->drawing;
    return overview->view[1];
}

/// The filter's passes, as needed: the shadow (from the lighting's own cb0, t2, t3 and t9, still bound, and our cb1
/// copy), then the copy of the G-buffer texture with it in its blue. The pipeline's state is put back.
///
/// @param c           The immediate context, at the lighting draw.
/// @param rows        The refit's copy of the lighting's cb1, bound as b1.
/// @param maps        The maps of what is around the player.
static void run_passes(ID3D11DeviceContext* c, ID3D11Buffer* rows, const WSModShadowFilterMaps* maps) {
    g_res.in_passes = true;
    WSModD3D11PassState saved;
    wsmod_d3d11_pass_state_save(c, g_context1, &PASS_SLOTS, &saved);
    constexpr FLOAT no_factor[4] = {};
    const D3D11_VIEWPORT viewport = {
            .Width = (FLOAT)g_res.width, .Height = (FLOAT)g_res.height, .MaxDepth = 1.0f,
        };
    ID3D11Buffer* const constants[2] = {rows, g_res.settings};
    wsmod_d3d11_fullscreen_bind(c, &g_res.fullscreen, &viewport);
    ID3D11DeviceContext_PSSetConstantBuffers(c, 1, 2, constants);
    ID3D11DeviceContext_PSSetSamplers(c, 10, 1, &g_res.sampler);
    FilterSettings values = g_res.values;
    values.characters = maps->characters.view ? 1.0f : 0.0f;
    values.scenery = maps->scenery.view ? 1.0f : 0.0f;
    memcpy(values.character_window, maps->characters.window, sizeof values.character_window);
    memcpy(values.character_depth, maps->characters.depth, sizeof values.character_depth);
    memcpy(values.scenery_window, maps->scenery.window, sizeof values.scenery_window);
    memcpy(values.scenery_depth, maps->scenery.depth, sizeof values.scenery_depth);
    if (!g_res.values_set || memcmp(&values, &g_res.values, sizeof values) != 0) {
        g_res.values = values;
        ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource*)g_res.settings, 0, nullptr, &g_res.values, 0, 0);
        g_res.values_set = true;
    }
    note_stale_reuse();
    if (!g_res.shadow_freshness.fresh) {
        const int timing = wsmod_shadow_cost_begin(c, WSMOD_SHADOW_COST_FILTER);
        ID3D11DeviceContext_OMSetBlendState(c, nullptr, no_factor, 0xffffffff);
        ID3D11ShaderResourceView* const none[4] = {nullptr, nullptr, nullptr, nullptr};
        ID3D11DeviceContext_PSSetShaderResources(c, 11, 4, none);
        ID3D11DeviceContext_PSSetSamplers(c, 11, 1, &g_res.plain);
        ID3D11ShaderResourceView* const overviews[2] = {
                overview_of(c, &g_res.overviews[0], &maps->characters),
                overview_of(c, &g_res.overviews[1], &maps->scenery),
            };
        ID3D11ShaderResourceView* const views[4] = {
                maps->characters.view, maps->scenery.view, overviews[0], overviews[1],
            };
        ID3D11DeviceContext_PSSetShaderResources(c, 11, 4, views);
        // which blocks are wholly lit or shaded, then that carried on where a penumbra is wide, then the filter for the
        // rest: each reads the one before as t15
        const D3D11_VIEWPORT block_viewport = {
                .Width = (FLOAT)((g_res.width + BLOCK_PIXELS - 1) / BLOCK_PIXELS),
                .Height = (FLOAT)((g_res.height + BLOCK_PIXELS - 1) / BLOCK_PIXELS), .MaxDepth = 1.0f,
            };
        ID3D11RenderTargetView* const targets[3] = {
                g_res.block_target[0], g_res.block_target[1], g_res.shadow_target,
            };
        ID3D11ShaderResourceView* const before[3] = {nullptr, g_res.block_view[0], g_res.block_view[1]};
        ID3D11PixelShader* const shaders[3] = {g_res.blocks, g_res.settle, g_res.filter};
        for (int i = 0; i < 3; i++) {
            ID3D11DeviceContext_PSSetShaderResources(c, 15, 1, &none[0]);
            ID3D11DeviceContext_OMSetRenderTargets(c, 1, &targets[i], nullptr);
            ID3D11DeviceContext_RSSetViewports(c, 1, i < 2 ? &block_viewport : &viewport);
            ID3D11DeviceContext_PSSetShaderResources(c, 15, 1, &before[i]);
            ID3D11DeviceContext_PSSetShader(c, shaders[i], nullptr, 0);
            wsmod_d3d11_fullscreen_draw(c);
        }
        wsmod_frame_fresh_made(&g_res.shadow_freshness);
        wsmod_frame_fresh_lost(&g_res.copy_freshness); // made from the shadow just replaced
        g_counts.shadows++;
        wsmod_shadow_cost_end(c, timing);
    }
    if (!g_res.copy_freshness.fresh) {
        const int timing = wsmod_shadow_cost_begin(c, WSMOD_SHADOW_COST_COPY);
        ID3D11RenderTargetView* const none = nullptr;
        ID3D11DeviceContext_OMSetRenderTargets(c, 1, &none, nullptr);
        ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g_res.copy, g_res.gbuffer);
        ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g_res.copy_target, nullptr);
        ID3D11DeviceContext_OMSetBlendState(c, g_res.write_blue, no_factor, 0xffffffff);
        ID3D11DeviceContext_PSSetShaderResources(c, 10, 1, &g_res.shadow_view);
        ID3D11DeviceContext_PSSetShader(c, g_res.compose, nullptr, 0);
        wsmod_d3d11_fullscreen_draw(c);
        wsmod_frame_fresh_made(&g_res.copy_freshness);
        g_counts.copies++;
        wsmod_shadow_cost_end(c, timing);
    }
    wsmod_d3d11_pass_state_restore(c, g_context1, &saved);
    g_res.in_passes = false;
}

/// Whether the draw's first viewport covers a `width` x `height` target (the game's are offset by half a pixel).
///
/// @param c       The immediate context.
/// @param width   The target's width, in pixels.
/// @param height  Its height.
/// @return True if it does, to within a pixel.
static bool covers(ID3D11DeviceContext* c, const UINT width, const UINT height) {
    D3D11_VIEWPORT viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DeviceContext_RSGetViewports(c, &count, viewports);
    return count >= 1 && fabsf(viewports[0].TopLeftX) <= 1 && fabsf(viewports[0].TopLeftY) <= 1 &&
        fabsf(viewports[0].Width - (float)width) <= 1 && fabsf(viewports[0].Height - (float)height) <= 1;
}

/// Gives the draw the copy that holds the shadow, if it reads the hardware depth and lights the whole target.
bool wsmod_shadow_filter_draw(ID3D11DeviceContext* c, ID3D11ShaderResourceView* depth, ID3D11Buffer* rows,
                              const WSModShadowFilterMaps* maps) {
    if (!make_objects()) {
        return false;
    }
    ID3D11ShaderResourceView* gbuffer = nullptr;
    ID3D11ShaderResourceView* map = nullptr;
    ID3D11SamplerState* sampler = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(c, 2, 1, &gbuffer);
    ID3D11DeviceContext_PSGetShaderResources(c, 9, 1, &map);
    ID3D11DeviceContext_PSGetSamplers(c, 9, 1, &sampler);
    bool filtered = false;
    if (depth && gbuffer && map && sampler && have_textures(gbuffer) &&
        covers(c, g_res.width, g_res.height) && have_sampler(sampler)) {
        ID3D11Resource* depth_resource = nullptr;
        ID3D11ShaderResourceView_GetResource(depth, &depth_resource);
        if (depth_resource != g_res.depth) {
            g_res.depth = depth_resource; // identity only
            wsmod_frame_fresh_lost(&g_res.shadow_freshness);
        }
        WSMOD_RELEASE(depth_resource);
        run_passes(c, rows, maps);
        ID3D11DeviceContext_PSSetShaderResources(c, 2, 1, &g_res.copy_view);
        g_saved_gbuffer = gbuffer; // keeps the reference until after_draw
        gbuffer = nullptr;
        g_gbuffer_swapped = true;
        filtered = true;
        g_counts.draws++;
        g_worked_ms = GetTickCount64();
        if (!g_said_filter) {
            g_said_filter = true;
            wsmod_log("shadows: filtering the sun's shadows at %ux%u (radius %.0f cm, %.1f cm more a metre from what "
                      "casts them, at most %.0f cm)", g_res.width, g_res.height,
                      (double)(FILTER_RADIUS_M * 100), (double)(PENUMBRA_PER_M * 100),
                      (double)(FILTER_MAX_RADIUS_M * 100));
        }
    }
    WSMOD_RELEASE(gbuffer);
    WSMOD_RELEASE(map);
    WSMOD_RELEASE(sampler);
    return filtered;
}

/// By g_worked_ms.
bool wsmod_shadow_filter_works() {
    return g_worked_ms != 0 && GetTickCount64() - g_worked_ms < WORKS_MS;
}

/// Notes depth and G-buffer targets; the copy is stale if the G-buffer texture is bound.
void wsmod_shadow_filter_targets_set(const UINT count, ID3D11RenderTargetView* const* targets,
                                     ID3D11DepthStencilView* depth) {
    if (g_res.in_passes) {
        return;
    }
    g_res.depth_target = false;
    if (depth && g_res.depth) {
        ID3D11Resource* resource = nullptr;
        ID3D11DepthStencilView_GetResource(depth, &resource);
        if (resource == g_res.depth) {
            D3D11_DEPTH_STENCIL_VIEW_DESC desc;
            ID3D11DepthStencilView_GetDesc(depth, &desc);
            g_res.depth_target = !(desc.Flags & D3D11_DSV_READ_ONLY_DEPTH);
        }
        WSMOD_RELEASE(resource);
    }
    g_res.gbuffer_target = false;
    for (UINT i = 0; targets && g_res.gbuffer && i < count && i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT &&
         !g_res.gbuffer_target; i++) {
        if (targets[i]) {
            ID3D11Resource* resource = nullptr;
            ID3D11RenderTargetView_GetResource(targets[i], &resource);
            g_res.gbuffer_target = resource == g_res.gbuffer;
            WSMOD_RELEASE(resource);
        }
    }
    if (g_res.gbuffer_target) {
        wsmod_frame_fresh_lost(&g_res.copy_freshness);
    }
}

static ID3D11DepthStencilState* g_last_depth_state; // the last state looked at, with a reference
static bool g_last_depth_writes;

/// The shadow is lost if the draw writes the scene's depth or the G-buffer texture.
void wsmod_shadow_filter_draw_seen(ID3D11DeviceContext* c) {
    if (!wsmod_frame_fresh_followed(&g_res.shadow_freshness) ||
        (!g_res.depth_target && !g_res.gbuffer_target)) {
        return;
    }
    bool writes = g_res.gbuffer_target;
    if (!writes) {
        ID3D11DepthStencilState* state = nullptr;
        UINT stencil_ref = 0;
        ID3D11DeviceContext_OMGetDepthStencilState(c, &state, &stencil_ref);
        if (!state) {
            writes = true; // the default state writes depth
        }
        else if (state == g_last_depth_state) {
            writes = g_last_depth_writes;
            ID3D11DepthStencilState_Release(state);
        }
        else {
            D3D11_DEPTH_STENCIL_DESC desc;
            ID3D11DepthStencilState_GetDesc(state, &desc);
            writes = desc.DepthEnable && desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL;
            WSMOD_RELEASE(g_last_depth_state);
            g_last_depth_state = state; // keeps the reference, so its address is not reused while remembered
            g_last_depth_writes = writes;
        }
    }
    if (writes) {
        wsmod_frame_fresh_lost(&g_res.shadow_freshness);
    }
}

/// Keeps the device, its ID3D11DeviceContext1 and the darkness.
void wsmod_shadow_filter_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1, const float ambient) {
    g_device = device;
    g_context1 = context1;
    g_ambient = ambient;
}

/// Makes the objects the first time.
bool wsmod_shadow_filter_ready() {
    return make_objects();
}

/// Puts the game's t2 back.
void wsmod_shadow_filter_after_draw(ID3D11DeviceContext* c) {
    if (g_gbuffer_swapped) {
        ID3D11DeviceContext_PSSetShaderResources(c, 2, 1, &g_saved_gbuffer);
        WSMOD_RELEASE(g_saved_gbuffer);
        g_saved_gbuffer = nullptr;
        g_gbuffer_swapped = false;
    }
}

/// During run_passes.
bool wsmod_shadow_filter_in_passes() {
    return g_res.in_passes;
}

/// The shadow is lost.
void wsmod_shadow_filter_map_new() {
    wsmod_frame_fresh_lost(&g_res.shadow_freshness);
}

/// Set by have_sampler.
float wsmod_shadow_filter_far_depth() {
    return g_far_depth;
}

/// Returns the counts and zeroes them.
WSModShadowFilterCounts wsmod_shadow_filter_take_counts() {
    const WSModShadowFilterCounts counts = g_counts;
    const WSModShadowFilterCounts none = {};
    g_counts = none;
    return counts;
}
