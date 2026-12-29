// near_draws.c - the runs, and what is bound for them (see near_draws.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "near_draws.h"

#include "raster_states.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/game/pass_run.h"

#include <string.h>

/// Where the model renderer keeps the matrix to clip space its draws use (row vectors, from view space).
static constexpr size_t RENDERER_TO_CLIP = 0x590;

static ID3D11Device* g_device;
static ID3D11DeviceContext* g_immediate;

// while one of the maps is drawn: its target and kind (the recording threads read them, and they stay until those are
// done), what is bound for it, and what the game bound last
static ID3D11DepthStencilView* g_target; ///< nullptr: none is.
static const WSModNearMapKind* g_kind;
static ID3D11RasterizerState* g_game_raster; ///< With a reference; nullptr for the default state.
static ID3D11RasterizerState* g_our_raster; ///< Identity only: the context keeps it.
static D3D11_VIEWPORT g_game_viewport;
static ID3D11RenderTargetView* g_game_targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]; ///< With references.
static ID3D11DepthStencilView* g_game_depth; ///< With a reference.

/// Keeps both.
void wsmod_near_draws_device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_device = device;
    g_immediate = immediate;
}

/// Remembers the targets bound now as the game's, in place of those remembered before, and binds the map being
/// drawn.
///
/// @param context  The immediate context.
static void take_targets(ID3D11DeviceContext* context) {
    for (int i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; i++) {
        WSMOD_RELEASE_CLEAR(g_game_targets[i]);
    }
    WSMOD_RELEASE_CLEAR(g_game_depth);
    ID3D11DeviceContext_OMGetRenderTargets(context, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, g_game_targets,
                                           &g_game_depth);
    wsmod_d3d11_set_targets(context, 0, nullptr, g_target);
}

/// Binds the targets the game bound last, and forgets them.
///
/// @param context  The immediate context.
static void give_targets_back(ID3D11DeviceContext* context) {
    wsmod_d3d11_set_targets(context, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, g_game_targets, g_game_depth);
    for (int i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; i++) {
        WSMOD_RELEASE_CLEAR(g_game_targets[i]);
    }
    WSMOD_RELEASE_CLEAR(g_game_depth);
}

/// With the matrix changed and the map bound; both put back after.
void wsmod_near_draws_run(const WSModNearMap map, const WSModCloseUp* close_up, uint8_t* renderer, void* queue,
                          const int32_t pass, const uint32_t mask) {
    ID3D11DeviceContext* context = g_immediate;
    UINT viewports = 1;
    ID3D11DeviceContext_RSGetViewports(context, &viewports, &g_game_viewport);
    ID3D11DeviceContext_RSGetState(context, &g_game_raster);
    g_our_raster = nullptr;

    g_kind = wsmod_near_maps_kind(map);
    g_target = wsmod_near_maps_target(map);
    take_targets(context);
    ID3D11DeviceContext_ClearDepthStencilView(context, g_target, D3D11_CLEAR_DEPTH, 1.0f, 0);
    float game_matrix[4][4];
    float matrix[4][4];
    memcpy(game_matrix, renderer + RENDERER_TO_CLIP, sizeof game_matrix);
    memcpy(matrix, game_matrix, sizeof matrix);
    wsmod_close_up_apply(close_up, matrix);
    memcpy(renderer + RENDERER_TO_CLIP, matrix, sizeof matrix);
    if (map == WSMOD_NEAR_SCENERY) {
        (void)wsmod_pass_run_shadows_unsorted(queue, pass, mask);
        g_target = nullptr; // (where the game draws is not kept: it binds its viewport in the recordings, unseen here)
    }
    else {
        (void)wsmod_pass_run_game_unsorted(queue, pass, mask);
        g_target = nullptr;
        wsmod_near_maps_games_viewport(&g_game_viewport);
    }
    memcpy(renderer + RENDERER_TO_CLIP, game_matrix, sizeof game_matrix);

    // what the game bound last, since it keeps track of that and binds nothing twice
    give_targets_back(context);
    ID3D11DeviceContext_RSSetViewports(context, 1, &g_game_viewport);
    ID3D11DeviceContext_RSSetState(context, g_game_raster);
    WSMOD_RELEASE_CLEAR(g_game_raster);
}

/// g_target.
bool wsmod_near_draws_drawing() {
    return g_target != nullptr;
}

/// The viewport of either map.
static constexpr D3D11_VIEWPORT MAP_VIEWPORT = {
        .Width = (FLOAT)WSMOD_NEAR_MAP_TEXELS, .Height = (FLOAT)WSMOD_NEAR_MAP_TEXELS, .MaxDepth = 1.0f,
    };

/// Whether the map being drawn is a context's depth target.
///
/// @param context  The context.
/// @return True if it is.
static bool map_bound(ID3D11DeviceContext* context) {
    ID3D11DepthStencilView* depth = nullptr;
    ID3D11DeviceContext_OMGetRenderTargets(context, 0, nullptr, &depth);
    const bool bound = depth == g_target;
    WSMOD_RELEASE(depth);
    return bound;
}

/// Binds the map's own state in place of one of the game's: with its depth bias, no scissor, and casters flattened as
/// the map wants them.
///
/// @param context  The context.
/// @param game     The game's state.
/// @return Ours, identity only (the context keeps it while it is bound); nullptr if it could not be made: the game's
///         stays.
static ID3D11RasterizerState* bind_our_raster(ID3D11DeviceContext* context, ID3D11RasterizerState* game) {
    D3D11_RASTERIZER_DESC desc;
    ID3D11RasterizerState_GetDesc(game, &desc);
    const WSModRasterChange change = {
            .depth_bias = desc.DepthBias > 0 ? g_kind->depth_bias : 0, .flattened = g_kind->flattened,
        };
    ID3D11RasterizerState* ours = wsmod_raster_states_get(g_device, game, change);
    if (ours) {
        ID3D11DeviceContext_RSSetState(context, ours);
        ID3D11RasterizerState_Release(ours);
    }
    return ours;
}

/// Whatever is bound that is not ours, the game bound since: remembered, then ours bound over it. The targets too: the
/// game keeps a change of targets until its next draw (FUN_140279560), and with the characters alone rendered that is
/// the first of theirs, which would draw them into the game's map.
void wsmod_near_draws_before_draw(ID3D11DeviceContext* context) {
    if (!map_bound(context)) {
        take_targets(context);
    }
    D3D11_VIEWPORT viewport = {};
    UINT viewports = 1;
    ID3D11DeviceContext_RSGetViewports(context, &viewports, &viewport);
    if (memcmp(&viewport, &MAP_VIEWPORT, sizeof viewport) != 0) {
        g_game_viewport = viewport;
        ID3D11DeviceContext_RSSetViewports(context, 1, &MAP_VIEWPORT);
    }
    ID3D11RasterizerState* raster = nullptr;
    ID3D11DeviceContext_RSGetState(context, &raster);
    if (raster && raster == g_our_raster) {
        ID3D11RasterizerState_Release(raster);
        return;
    }
    WSMOD_RELEASE(g_game_raster);
    g_game_raster = raster; // keeps the reference
    g_our_raster = nullptr;
    if (!raster) {
        return; // the default state: no bias, no scissor
    }
    g_our_raster = bind_our_raster(context, raster);
}

/// As before_draw, with nothing remembered. The copies of the renderer that draw here start with the change of targets
/// the game's still keeps for its next draw, so each binds the game's map at its first.
void wsmod_near_draws_before_recorded_draw(ID3D11DeviceContext* context, ID3D11RasterizerState** ours) {
    if (!map_bound(context)) {
        wsmod_d3d11_set_targets(context, 0, nullptr, g_target);
    }
    D3D11_VIEWPORT viewport = {};
    UINT viewports = 1;
    ID3D11DeviceContext_RSGetViewports(context, &viewports, &viewport);
    if (memcmp(&viewport, &MAP_VIEWPORT, sizeof viewport) != 0) {
        ID3D11DeviceContext_RSSetViewports(context, 1, &MAP_VIEWPORT);
    }
    ID3D11RasterizerState* raster = nullptr;
    ID3D11DeviceContext_RSGetState(context, &raster);
    if (raster && !(ours && raster == *ours)) {
        ID3D11RasterizerState* bound = bind_our_raster(context, raster);
        if (ours) {
            *ours = bound;
        }
    }
    WSMOD_RELEASE(raster);
}
