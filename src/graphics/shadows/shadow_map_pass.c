// shadow_map_pass - what the game's draws into the shadow map are given instead of its own (see shadow_map_pass.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_map_pass.h"

#include "raster_states.h"
#include "shadow_log.h"

#include "../../platform/com.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ID3D11Device* g_device;

struct WSModShadowMapPass {
    bool active; // our state is bound for the pass
    ID3D11RasterizerState* bound_raster; // what is bound now, ours or the game's (identity only)
    ID3D11RasterizerState* game_raster; // the game's, with a reference, when ours is bound
    bool raster_swapped;
    D3D11_VIEWPORT bound_viewport; // the first viewport bound now, ours or the game's
    D3D11_VIEWPORT game_viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT game_viewport_count;
    bool viewport_swapped;
    float texel_factor; // how many times smaller our texels are than the game's: the enlargement times the zoom
    bool scissor_on; // the bound state clips to a scissor rectangle
    D3D11_RECT game_scissors[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT game_scissor_count;
    D3D11_RECT bound_scissor; // ours, when scissor_swapped
    bool scissor_swapped;
};

static WSModShadowMapPass g_map_pass; // the immediate context's

// with debug_log_shadow: the pairs of the game's depth bias and ours seen since the last refit log line
#define LOGGED_BIASES 6
static int g_logged_bias[LOGGED_BIASES][2];
static unsigned g_logged_biases;
static_assert(WSMOD_SHADOW_MAP_PASS_BIASES_SIZE >= LOGGED_BIASES * 24 + 8, "room for every pair");

/// The game's viewport `game` made to fill our map (which may be larger than the game's) and zoomed onto the shadows'
/// reach.
///
/// @param game          The game's viewport.
/// @param ours          Receives ours, when something changes.
/// @param texel_factor  Receives how many times smaller that makes the texels (1 if nothing changes).
/// @param map_size      The map's width and height, in texels; 0: unknown.
/// @param zoom          The zoom fixed for this pass; nullptr: not zoomed.
/// @return False if nothing changes (the map's size not known, or neither enlarged nor zoomed).
static bool map_viewport(const D3D11_VIEWPORT* game, D3D11_VIEWPORT* ours, float* texel_factor, const UINT map_size,
                         const WSModShadowZoom* zoom) {
    *texel_factor = 1.0f;
    if (!map_size || !(game->Width > 0)) {
        return false;
    }
    // how many times larger the map is than the game draws it (2 when map_size doubled it; 1 if the game sized its
    // viewport from the map itself)
    float enlarged = roundf((float)map_size / game->Width);
    enlarged = enlarged >= 2 ? enlarged : 1.0f;
    if (!zoom && enlarged == 1) {
        return false;
    }
    const WSModShadowViewport filled = {
            .x = game->TopLeftX * enlarged, .y = game->TopLeftY * enlarged,
            .width = game->Width * enlarged, .height = game->Height * enlarged,
        };
    const WSModShadowViewport zoomed = zoom ? wsmod_shadow_zoom_viewport(zoom, (float)map_size, filled) : filled;
    *ours = *game;
    ours->TopLeftX = zoomed.x;
    ours->TopLeftY = zoomed.y;
    ours->Width = zoomed.width;
    ours->Height = zoomed.height;
    *texel_factor = enlarged * (zoom ? zoom->scale : 1.0f);
    return true;
}

/// For the game's rasterizer state: the same with the depth bias as much smaller as our texels are, bound for the pass;
/// or, if nothing changes, the game's left bound. Notes whether the state clips to a scissor rectangle, which map_draw
/// then makes the whole of our map.
///
/// @param c     The context the draw is on.
/// @param game  The state bound now, with a reference, which this takes; nullptr for the default state.
/// @param pass  The context's map pass (its texel_factor sets the bias).
static void map_raster(ID3D11DeviceContext* c, ID3D11RasterizerState* game, WSModShadowMapPass* pass) {
    if (pass->raster_swapped) {
        WSMOD_RELEASE(pass->game_raster);
        pass->game_raster = nullptr;
        pass->raster_swapped = false;
    }
    pass->bound_raster = game;
    if (!game) {
        return; // the default state: no bias to make smaller, no scissor
    }
    D3D11_RASTERIZER_DESC desc;
    ID3D11RasterizerState_GetDesc(game, &desc);
    const int bias = wsmod_shadow_zoom_depth_bias(desc.DepthBias, pass->texel_factor);
    pass->scissor_on = desc.ScissorEnable && pass->texel_factor != 1.0f;
    if (wsmod_shadow_log_on() && pass == &g_map_pass) {
        bool seen = false;
        for (unsigned i = 0; i < g_logged_biases && !seen; i++) {
            seen = g_logged_bias[i][0] == desc.DepthBias && g_logged_bias[i][1] == bias;
        }
        if (!seen && g_logged_biases < LOGGED_BIASES) {
            g_logged_bias[g_logged_biases][0] = desc.DepthBias;
            g_logged_bias[g_logged_biases][1] = bias;
            g_logged_biases++;
        }
    }
    const WSModRasterChange change = {.depth_bias = bias};
    ID3D11RasterizerState* ours = bias != desc.DepthBias ? wsmod_raster_states_get(g_device, game, change) : nullptr;
    if (!ours) {
        ID3D11RasterizerState_Release(game);
        return;
    }
    ID3D11DeviceContext_RSSetState(c, ours);
    ID3D11RasterizerState_Release(ours); // the context keeps it while it is bound
    pass->bound_raster = ours;
    pass->game_raster = game; // keeps the reference until the pass ends
    pass->raster_swapped = true;
}

/// With a scissor rectangle: the whole of our map, unless it still is (the game's is for its own size of map).
///
/// @param c         The context the draw is on.
/// @param pass      The context's map pass, which keeps the game's rectangles to put back.
/// @param map_size  The map's width and height, in texels.
static void map_scissor(ID3D11DeviceContext* c, WSModShadowMapPass* pass, const UINT map_size) {
    D3D11_RECT rects[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DeviceContext_RSGetScissorRects(c, &count, rects);
    const D3D11_RECT whole = {.right = (LONG)map_size, .bottom = (LONG)map_size};
    if (count == 1 && memcmp(&rects[0], &whole, sizeof whole) == 0) {
        return;
    }
    // what is bound is the game's (its first, or one it set since): that is what goes back when the pass ends
    memcpy(pass->game_scissors, rects, count * sizeof rects[0]);
    pass->game_scissor_count = count;
    pass->bound_scissor = whole;
    pass->scissor_swapped = true;
    ID3D11DeviceContext_RSSetScissorRects(c, 1, &whole);
}

/// At each draw into the map: our viewport and rasterizer state (and scissor) bound, unless they still are.
///
/// @param c         The context the draw is on: the immediate one, or a deferred one it is recorded on.
/// @param pass      The context's map pass: g_map_pass, or the recording's.
/// @param map_size  The map's width and height, in texels; 0: unknown.
/// @param zoom      The zoom fixed for this pass; nullptr: not zoomed.
static void map_draw(ID3D11DeviceContext* c, WSModShadowMapPass* pass, const UINT map_size,
                     const WSModShadowZoom* zoom) {
    D3D11_VIEWPORT viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DeviceContext_RSGetViewports(c, &count, viewports);
    const bool new_viewport = !pass->active || !count ||
        memcmp(&viewports[0], &pass->bound_viewport, sizeof viewports[0]) != 0;
    if (new_viewport && count) {
        // the game set a viewport of its own (or the pass begins): ours from it
        if (pass->viewport_swapped) {
            pass->viewport_swapped = false; // the game replaced ours; its own is what it set now
        }
        D3D11_VIEWPORT ours;
        if (map_viewport(&viewports[0], &ours, &pass->texel_factor, map_size, zoom)) {
            memcpy(pass->game_viewports, viewports, count * sizeof viewports[0]);
            pass->game_viewport_count = count;
            viewports[0] = ours;
            ID3D11DeviceContext_RSSetViewports(c, count, viewports);
            pass->viewport_swapped = true;
        }
        pass->bound_viewport = viewports[0];
    }
    ID3D11RasterizerState* raster = nullptr;
    ID3D11DeviceContext_RSGetState(c, &raster);
    if (!pass->active || new_viewport || raster != pass->bound_raster) {
        // the game set a state of its own (or the pass or its viewport is new: the bias follows the texels)
        if (pass->raster_swapped && raster == pass->bound_raster) {
            // ours is still bound, the texels changed: from the game's state again
            ID3D11RasterizerState_Release(raster);
            raster = pass->game_raster;
            ID3D11RasterizerState_AddRef(raster);
        }
        map_raster(c, raster, pass); // takes the reference
    }
    else {
        WSMOD_RELEASE(raster);
    }
    if (pass->scissor_on) {
        map_scissor(c, pass, map_size);
    }
    pass->active = true;
}

/// Whether our scissor rectangle is still the one bound.
///
/// @param c     The immediate context.
/// @param pass  Its map pass, with scissor_swapped.
/// @return True if it is.
static bool scissor_still_ours(ID3D11DeviceContext* c, const WSModShadowMapPass* pass) {
    D3D11_RECT rects[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DeviceContext_RSGetScissorRects(c, &count, rects);
    return count == 1 && memcmp(&rects[0], &pass->bound_scissor, sizeof rects[0]) == 0;
}

/// Puts back what the pass swapped, then forgets it. Before a draw the game binds its rasterizer state first and its
/// targets after it (FUN_140279030, then FUN_140279560), so by now the next pass's may be bound: that one stays. The
/// viewport it sets after the targets.
void wsmod_shadow_map_pass_end(ID3D11DeviceContext* c) {
    if (!g_map_pass.active) {
        return;
    }
    if (g_map_pass.raster_swapped) {
        ID3D11RasterizerState* bound = nullptr;
        ID3D11DeviceContext_RSGetState(c, &bound);
        if (bound == g_map_pass.bound_raster) {
            ID3D11DeviceContext_RSSetState(c, g_map_pass.game_raster);
        }
        WSMOD_RELEASE(bound);
        WSMOD_RELEASE(g_map_pass.game_raster);
    }
    if (g_map_pass.viewport_swapped) {
        ID3D11DeviceContext_RSSetViewports(c, g_map_pass.game_viewport_count, g_map_pass.game_viewports);
    }
    if (g_map_pass.scissor_swapped && scissor_still_ours(c, &g_map_pass)) {
        ID3D11DeviceContext_RSSetScissorRects(c, g_map_pass.game_scissor_count, g_map_pass.game_scissors);
    }
    memset(&g_map_pass, 0, sizeof g_map_pass);
}

/// From g_map_pass when ours are bound in their place.
void wsmod_shadow_map_pass_game_state(ID3D11DeviceContext* c, D3D11_RASTERIZER_DESC* raster, bool* have_raster,
                                      D3D11_VIEWPORT* viewport) {
    *have_raster = false;
    ID3D11RasterizerState* bound = nullptr;
    ID3D11DeviceContext_RSGetState(c, &bound);
    ID3D11RasterizerState* game_raster = g_map_pass.active && g_map_pass.raster_swapped &&
                                         bound == g_map_pass.bound_raster
                                             ? g_map_pass.game_raster
                                             : bound;
    if (game_raster) {
        ID3D11RasterizerState_GetDesc(game_raster, raster);
        *have_raster = true;
    }
    WSMOD_RELEASE(bound);
    UINT viewports = 1;
    ID3D11DeviceContext_RSGetViewports(c, &viewports, viewport);
    if (g_map_pass.active && g_map_pass.viewport_swapped && g_map_pass.game_viewport_count &&
        memcmp(viewport, &g_map_pass.bound_viewport, sizeof *viewport) == 0) {
        *viewport = g_map_pass.game_viewports[0];
    }
}

/// Keeps the device.
void wsmod_shadow_map_pass_device_made(ID3D11Device* device) {
    g_device = device;
}

/// map_draw on g_map_pass.
void wsmod_shadow_map_pass_draw(ID3D11DeviceContext* c, const UINT map_size, const WSModShadowZoom* zoom) {
    map_draw(c, &g_map_pass, map_size, zoom);
}

/// A copy of g_map_pass, with a reference of its own to the game's rasterizer state.
WSModShadowMapPass* wsmod_shadow_map_pass_recording_begin(const bool into_map) {
    if (!into_map) {
        return nullptr;
    }
    WSModShadowMapPass* pass = calloc(1, sizeof *pass);
    if (!pass) {
        return nullptr; // its draws keep the game's state: the shadows are as without the refit for a frame
    }
    *pass = g_map_pass;
    if (pass->raster_swapped && pass->game_raster) {
        ID3D11RasterizerState_AddRef(pass->game_raster);
    }
    return pass;
}

/// map_draw on the recording's pass.
void wsmod_shadow_map_pass_recorded_draw(WSModShadowMapPass* pass, ID3D11DeviceContext* c, const UINT map_size,
                                         const WSModShadowZoom* zoom) {
    map_draw(c, pass, map_size, zoom);
}

/// Releases its reference, and frees it.
void wsmod_shadow_map_pass_recording_end(WSModShadowMapPass* pass) {
    if (!pass) {
        return;
    }
    if (pass->raster_swapped) {
        WSMOD_RELEASE(pass->game_raster);
    }
    free(pass);
}

/// Formats the pairs, and starts them again.
void wsmod_shadow_map_pass_take_biases(char* out, const size_t size) {
    if (!size) {
        return;
    }
    out[0] = 0;
    for (unsigned i = 0; i < g_logged_biases; i++) {
        const size_t used = strlen(out);
        snprintf(out + used, size - used, "%s %d to %d", i ? "," : "", g_logged_bias[i][0], g_logged_bias[i][1]);
    }
    if (!g_logged_biases) {
        snprintf(out, size, " none seen");
    }
    g_logged_biases = 0;
}
