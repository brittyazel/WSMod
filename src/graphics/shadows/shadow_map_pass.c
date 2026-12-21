// shadow_map_pass - what the game's draws into the shadow map are given instead of its own (see shadow_map_pass.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_map_pass.h"

#include "shadow_log.h"

#include "../../platform/com.h"
#include "../../platform/log.h"

#include <math.h>
#include <stdatomic.h>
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
    bool scissor_swapped;
};

static WSModShadowMapPass g_map_pass; // the immediate context's

// with debug_log_recorded: how the map's draws recorded on other threads (parallel_draws) are given ours
static bool g_log_recorded;
static atomic_ullong g_rec_into_map; ///< Recordings begun while the map pass was on,
static atomic_ullong g_rec_sessions; ///< of them given a map pass of their own,
static atomic_ullong g_rec_draws; ///< and the draws they were given ours for.
static atomic_bool g_rec_sample_due; ///< Log the next recorded draw into the map in detail,
static atomic_bool g_imm_sample_due; ///< and the next one on the immediate context.
static ULONGLONG g_rec_next_log;

// with debug_log_shadow: the pairs of the game's depth bias and ours seen since the last refit log line
#define LOGGED_BIASES 6
static int g_logged_bias[LOGGED_BIASES][2];
static unsigned g_logged_biases;
static_assert(WSMOD_SHADOW_MAP_PASS_BIASES_SIZE >= LOGGED_BIASES * 24 + 8, "room for every pair");

// the game's rasterizer states for the map, each with the depth bias made smaller for the zoom: the game keeps few
#define BIASED_STATES 8

static struct {
    ID3D11RasterizerState* game; // with a reference, so its address is not reused for another
    int bias;
    ID3D11RasterizerState* ours;
} g_biased[BIASED_STATES];

static unsigned g_biased_next;
static SRWLOCK g_biased_lock = SRWLOCK_INIT; // recordings on other threads ask for them too

/// The game's rasterizer state with the depth bias `bias`, made once. Call with g_biased_lock held.
///
/// @param game  The game's rasterizer state.
/// @param bias  The depth bias ours has.
/// @return Ours, kept by g_biased (no reference for the caller); nullptr if it could not be made.
static ID3D11RasterizerState* biased_state_locked(ID3D11RasterizerState* game, const int bias) {
    for (unsigned i = 0; i < BIASED_STATES; i++) {
        if (g_biased[i].game == game && g_biased[i].bias == bias) {
            return g_biased[i].ours;
        }
    }
    D3D11_RASTERIZER_DESC desc;
    ID3D11RasterizerState_GetDesc(game, &desc);
    desc.DepthBias = bias;
    ID3D11RasterizerState* ours = nullptr;
    if (FAILED(ID3D11Device_CreateRasterizerState(g_device, &desc, &ours)) || !ours) {
        return nullptr;
    }
    const unsigned slot = g_biased_next;
    g_biased_next = (slot + 1) % BIASED_STATES;
    WSMOD_RELEASE(g_biased[slot].game);
    WSMOD_RELEASE(g_biased[slot].ours);
    ID3D11RasterizerState_AddRef(game);
    g_biased[slot].game = game;
    g_biased[slot].bias = bias;
    g_biased[slot].ours = ours;
    return ours;
}

/// biased_state_locked, under g_biased_lock, with a reference for the caller: another thread may replace the state's
/// slot before the caller binds it.
///
/// @param game  The game's rasterizer state.
/// @param bias  The depth bias ours has.
/// @return Ours, with a reference; nullptr if it could not be made.
static ID3D11RasterizerState* biased_state(ID3D11RasterizerState* game, const int bias) {
    AcquireSRWLockExclusive(&g_biased_lock);
    ID3D11RasterizerState* ours = biased_state_locked(game, bias);
    if (ours) {
        ID3D11RasterizerState_AddRef(ours);
    }
    ReleaseSRWLockExclusive(&g_biased_lock);
    return ours;
}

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
    ID3D11RasterizerState* ours = bias != desc.DepthBias ? biased_state(game, bias) : nullptr;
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

/// map_draw, and with debug_log_recorded when a sample is due: the context's viewport and the pass before it, and the
/// viewport, rasterizer state and scissor bound after it, logged.
///
/// @param c         The context the draw is on.
/// @param pass      The context's map pass.
/// @param map_size  The map's width and height, in texels; 0: unknown.
/// @param zoom      The zoom fixed for this pass; nullptr: not zoomed.
/// @param due       This kind of draw's sample flag (set by recorded_log), cleared when the sample is taken.
/// @param where     Which kind of draw it is, for the log.
static void map_draw_logged(ID3D11DeviceContext* c, WSModShadowMapPass* pass, const UINT map_size,
                            const WSModShadowZoom* zoom, atomic_bool* due, const char* where) {
    if (!g_log_recorded || !atomic_exchange_explicit(due, false, memory_order_relaxed)) {
        map_draw(c, pass, map_size, zoom);
        return;
    }
    D3D11_VIEWPORT before[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT before_count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DeviceContext_RSGetViewports(c, &before_count, before);
    const bool was_active = pass->active;
    const bool was_swapped = pass->viewport_swapped;
    const D3D11_VIEWPORT was_bound = pass->bound_viewport;
    map_draw(c, pass, map_size, zoom);
    D3D11_VIEWPORT after[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT after_count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DeviceContext_RSGetViewports(c, &after_count, after);
    ID3D11RasterizerState* raster = nullptr;
    ID3D11DeviceContext_RSGetState(c, &raster);
    D3D11_RASTERIZER_DESC desc = {};
    if (raster) {
        ID3D11RasterizerState_GetDesc(raster, &desc);
        ID3D11RasterizerState_Release(raster);
    }
    const D3D11_VIEWPORT none = {};
    const D3D11_VIEWPORT* b = before_count ? &before[0] : &none;
    const D3D11_VIEWPORT* a = after_count ? &after[0] : &none;
    wsmod_log("shadows: recorded check, %s (thread %lu): read %u viewports, first %.1f %.1f %.0fx%.0f; the pass was %s"
              ", ours %s, bound %.1f %.1f %.0fx%.0f; after: %u viewports, first %.1f %.1f %.0fx%.0f, swapped %s; "
              "rasterizer %s, depth bias %d, slope %.3f, scissor %s", where, GetCurrentThreadId(), before_count,
              (double)b->TopLeftX, (double)b->TopLeftY, (double)b->Width, (double)b->Height,
              was_active ? "on" : "not begun", was_swapped ? "bound" : "not bound", (double)was_bound.TopLeftX,
              (double)was_bound.TopLeftY, (double)was_bound.Width, (double)was_bound.Height, after_count,
              (double)a->TopLeftX, (double)a->TopLeftY, (double)a->Width, (double)a->Height,
              pass->viewport_swapped ? "yes" : "no", raster ? (pass->raster_swapped ? "ours" : "the game's") : "none",
              desc.DepthBias, (double)desc.SlopeScaledDepthBias, desc.ScissorEnable ? "on" : "off");
}

/// With debug_log_recorded, every 10 seconds on the thread that renders: the recordings' counts, and a sample of
/// each kind of draw into the map asked for.
static void recorded_log() {
    const ULONGLONG now = GetTickCount64();
    if (!g_log_recorded || now < g_rec_next_log) {
        return;
    }
    g_rec_next_log = now + 10000;
    wsmod_log("shadows: recorded, in 10 s: %llu recordings begun during the map pass, %llu given ours, %llu of their "
              "draws given ours", (unsigned long long)atomic_exchange(&g_rec_into_map, 0),
              (unsigned long long)atomic_exchange(&g_rec_sessions, 0),
              (unsigned long long)atomic_exchange(&g_rec_draws, 0));
    atomic_store(&g_rec_sample_due, true);
    atomic_store(&g_imm_sample_due, true);
}

/// Puts back what the pass swapped, then forgets it.
void wsmod_shadow_map_pass_end(ID3D11DeviceContext* c) {
    if (!g_map_pass.active) {
        return;
    }
    if (g_map_pass.raster_swapped) {
        ID3D11DeviceContext_RSSetState(c, g_map_pass.game_raster);
        WSMOD_RELEASE(g_map_pass.game_raster);
    }
    if (g_map_pass.viewport_swapped) {
        ID3D11DeviceContext_RSSetViewports(c, g_map_pass.game_viewport_count, g_map_pass.game_viewports);
    }
    if (g_map_pass.scissor_swapped) {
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

/// Turns the recorded draws' log on.
void wsmod_shadow_map_pass_log_recorded() {
    g_log_recorded = true;
}

/// map_draw on g_map_pass, sampled for debug_log_recorded.
void wsmod_shadow_map_pass_draw(ID3D11DeviceContext* c, const UINT map_size, const WSModShadowZoom* zoom) {
    map_draw_logged(c, &g_map_pass, map_size, zoom, &g_imm_sample_due, "main thread");
}

/// A copy of g_map_pass, with a reference of its own to the game's rasterizer state.
WSModShadowMapPass* wsmod_shadow_map_pass_recording_begin(const bool into_map) {
    recorded_log();
    if (!into_map) {
        return nullptr;
    }
    atomic_fetch_add_explicit(&g_rec_into_map, 1, memory_order_relaxed);
    WSModShadowMapPass* pass = calloc(1, sizeof *pass);
    if (!pass) {
        return nullptr; // its draws keep the game's state: the shadows are as without the refit for a frame
    }
    *pass = g_map_pass;
    atomic_fetch_add_explicit(&g_rec_sessions, 1, memory_order_relaxed);
    if (pass->raster_swapped && pass->game_raster) {
        ID3D11RasterizerState_AddRef(pass->game_raster);
    }
    return pass;
}

/// map_draw on the recording's pass, sampled and counted for debug_log_recorded.
void wsmod_shadow_map_pass_recorded_draw(WSModShadowMapPass* pass, ID3D11DeviceContext* c, const UINT map_size,
                                         const WSModShadowZoom* zoom) {
    map_draw_logged(c, pass, map_size, zoom, &g_rec_sample_due, "recorded");
    atomic_fetch_add_explicit(&g_rec_draws, 1, memory_order_relaxed);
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
