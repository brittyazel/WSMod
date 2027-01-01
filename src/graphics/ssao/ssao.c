// ssao.c - following the game's draws, and doing around each lighting round what it needs
//
// How a frame of the game looks (from frame_probe): the G-buffer is drawn, then a lighting round adds every light
// into a lit-image target (FillPS marks a light's volume in the stencil, LightSunSkyPS and LightPS light it), then
// fog (FogDepthPS, FogPS) follows. A second round relights the scene with grass and clutter into another target.
// The water is lit later (from a linear depth of its own), and the character portraits through small viewports on
// the scene's targets, one straight before the scene's own lighting; those rounds are left alone. Here a round
// starts at its first lighting draw and ends at the first draw that is not one, or at a draw into another target or
// through another viewport. The scene's rounds are split in two by a draw in the middle; each half is a round.
//
// The game already has a slot for ambient occlusion: LightSunSkyPS multiplies its sky light (and only that) by the
// alpha of the G-buffer target it reads as t2, which also holds the normals. So the occlusion is multiplied into that
// alpha in a copy of the texture (d3d11/lighting_gbuffer, which shadows puts its shadow into as well), and the sky
// light's draws are given the copy: the game's own lighting applies it to ambient light only. The game's texture is
// never written.
//
// That darkens the sky's light only, which is a small part of a sunlit scene. So the rest of the light gets part of
// the occlusion too (DIRECT_LIGHT): the lit image is copied when the occlusion goes in, and when the round ends the
// light it added is multiplied by m = lerp(1, ao, direct) (what was there before the round, such as the sky and
// the round's first half, is kept from the copy). The alpha then gets ao / m, so the sky's light still ends at ao.
//
// The sky light is drawn by pairs of shaders, of which only one applies that alpha: while the occlusion is in it, a
// draw with the other gets its partner (sky_variants). The depth, normals, and camera the passes need are what
// the game has bound for the lighting draw they run at; the passes are occlusion_passes, and which draws make a round
// is rounds. What is here ties them together: it follows the game's draws and decides when the occlusion is worked out
// and put in.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "ssao.h"

#include "assao.h"
#include "../../platform/game/lighting_shaders.h"
#include "lit_copy.h"
#include "occlusion_passes.h"
#include "options.h"
#include "rounds.h"
#include "sky_variants.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/lighting_draw.h"
#include "../../platform/d3d11/lighting_gbuffer.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/d3d11/timer.h"
#include "../../platform/files.h"
#include "../../platform/log.h"
#include "../../utils/interval.h"

#include <string.h>

// with debug_log_cost: GPU timings in flight, which are read back a few frames later: up to eight a frame
#define TIMINGS 64

// marks a pixel shader with its WSModLightingRole (ID3D11DeviceChild private data)
static constexpr GUID ROLE_GUID = {
        .Data1 = 0x5e1d0a0c, .Data2 = 0x2b6f, .Data3 = 0x4c9e, .Data4 = {0x9a, 0x51, 0x3d, 0x7c, 0x11, 0xa4, 0x6b, 0x02}
    };

/// How much of the occlusion the sun's and the lamps' light gets too, 0 to 1.
static constexpr float DIRECT_LIGHT = WSMOD_SSAO_DIRECT_LIGHT_PERCENT / 100.0f;

// settings, fixed after apply
static WSModOcclusionSettings g_settings;
static bool g_show_ao;
static bool g_log_cost;

// ---------------------------------------------------------------------------------------------------------------
// what is only touched by the thread that renders (all the draws are on the immediate context)

/// The lighting round in progress (see rounds.h), and its lit-image target, with a reference.
static WSModRound g_round;
static ID3D11RenderTargetView* g_lit;
static ID3D11ShaderResourceView* g_lit_before; // the lit image from before its light (for DIRECT_LIGHT), if copied
static ID3D11ShaderResourceView* g_surfaces; // with that: the G-buffer's colors, with a reference for the round

// Whether our textures hold the finished occlusion of the G-buffer as it is now. Made when it is worked out; lost when
// the game draws into the G-buffer's normal texture (the clutter round and the next frame do), and when the depth or
// the size changes, and at the end of every frame. While they do, it is not worked out again.
static bool g_occlusion_fresh;
/// The copy the occlusion is in (WSModLightingGbuffer's version; 0: none), and how it was put in, to put it in again.
static unsigned g_in_version;
static WSModOcclusionRun g_put_in;
/// The game's draws into the normals the occlusion was worked out from (WSModLightingGbuffer's changes).
static unsigned g_worked_out_from;
static uintptr_t g_worked_out_depth; // and the depth it was, only its identity
static uintptr_t g_first_lit; // this frame's first lit image with occlusion; the grass and shrubs have another
static unsigned g_computed; // rounds since the last cost line that worked the occlusion out, and that reused it
static unsigned g_reused;

/// wsmod\ssao_off: nothing is darkened while it is there.
static WSModFileSwitch g_off_switch;

static ID3D11DeviceContext* g_context; // the game's immediate context, which it keeps for as long as it runs

static WSModGpuTimer* g_timer; // GPU time around our work, with debug_log_cost, and what is logged of it:
static WSModInterval g_interval;
static double g_total_ms;
static unsigned g_timed;
static unsigned g_frames;

// logged once, not every frame
static bool g_said_running;
static bool g_said_no_views;

// ---------------------------------------------------------------------------------------------------------------
// the GPU time our work takes (debug_log_cost)

/// Adds a timing the GPU has finished.
///
/// @param slot  The timer's slot (not used).
/// @param ms    The GPU time, in milliseconds.
/// @param user  Not used.
static void timed([[maybe_unused]] const int slot, const double ms, [[maybe_unused]] void* user) {
    g_total_ms += ms;
    g_timed++;
}

/// Once a frame: takes the timings that are ready, and logs what they come to a frame now and then.
///
/// @param now_ms  The time now, in milliseconds.
static void log_cost(const uint64_t now_ms) {
    if (!g_timer) {
        return;
    }
    wsmod_gpu_timer_collect(g_timer, g_context, timed, nullptr);
    g_frames++;
    uint64_t elapsed_ms = 0;
    if (!wsmod_interval_due(&g_interval, now_ms, WSMOD_LOG_INTERVAL_MS, &elapsed_ms)) {
        return;
    }
    wsmod_log("ssao: %.3f ms of the GPU a frame (%u frames, %u stretches timed; occlusion worked out %u times, used "
              "again %u times)", g_total_ms / g_frames, g_frames, g_timed, g_computed, g_reused);
    g_total_ms = 0;
    g_timed = 0;
    g_frames = 0;
    g_computed = 0;
    g_reused = 0;
}

// ---------------------------------------------------------------------------------------------------------------
// following the lighting rounds

/// Logs once that it works, and at what size.
///
/// @param width   The lit image's width in pixels.
/// @param height  Its height in pixels.
static void say_running(const UINT width, const UINT height) {
    if (!g_said_running) {
        g_said_running = true;
        wsmod_log("ssao: drawing occlusion, %ux%u, into the G-buffer's ambient occlusion%s", width, height,
                  g_show_ao ? " (debug_show_ao: the occlusion alone is shown)" : "");
    }
}

/// What rounds.c needs to know about a lighting draw: its target and the target's size, the viewport, and whether t3
/// holds a depth buffer.
///
/// @param context  The game's immediate context.
/// @param draw     Receives the facts; what is not there is left as it was.
/// @param lit      Receives the first render target, with a reference, or nullptr.
static void describe_draw(ID3D11DeviceContext* context, WSModRoundDraw* draw, ID3D11RenderTargetView** lit) {
    ID3D11RenderTargetView* view = nullptr;
    ID3D11DeviceContext_OMGetRenderTargets(context, 1, &view, nullptr);
    *lit = view;
    draw->target = (uintptr_t)view;
    if (view) {
        UINT width = 0;
        UINT height = 0;
        wsmod_d3d11_view_size((ID3D11View*)view, &width, &height);
        draw->target_width = width;
        draw->target_height = height;
    }
    D3D11_VIEWPORT viewport = {};
    UINT viewports = 1;
    ID3D11DeviceContext_RSGetViewports(context, &viewports, &viewport);
    if (viewports >= 1) {
        draw->viewport_x = viewport.TopLeftX;
        draw->viewport_y = viewport.TopLeftY;
        draw->viewport_width = viewport.Width;
        draw->viewport_height = viewport.Height;
    }
    ID3D11ShaderResourceView* depth = wsmod_lighting_draw_depth(context, nullptr);
    draw->reads_depth_buffer = depth != nullptr;
    WSMOD_RELEASE(depth);
}

/// Whether the draw about to be made leaves the color of its render target as it is: it has no pixel shader, or its
/// blend state does not write the first target.
///
/// @param context  The game's immediate context.
/// @return True if so.
static bool leaves_target(ID3D11DeviceContext* context) {
    ID3D11PixelShader* shader = nullptr;
    ID3D11DeviceContext_PSGetShader(context, &shader, nullptr, nullptr);
    if (!shader) {
        return true;
    }
    ID3D11PixelShader_Release(shader); // the context keeps it
    ID3D11BlendState* blend = nullptr;
    FLOAT factor[4];
    UINT samples = 0;
    ID3D11DeviceContext_OMGetBlendState(context, &blend, factor, &samples);
    if (!blend) {
        return false; // the default state writes everything
    }
    D3D11_BLEND_DESC desc;
    ID3D11BlendState_GetDesc(blend, &desc);
    ID3D11BlendState_Release(blend);
    return desc.RenderTarget[0].RenderTargetWriteMask == 0;
}

/// Puts the finished occlusion into a copy of the lighting's G-buffer texture, working it out first if g_put_in says
/// so.
///
/// @param context  The game's immediate context.
/// @param gbuffer  The copy, without it.
static void put_in(ID3D11DeviceContext* context, const WSModLightingGbuffer* gbuffer) {
    g_put_in.out = gbuffer->copy;
    wsmod_occlusion_passes_run(context, &g_put_in);
    g_put_in.depth = nullptr; // worked out now: from here on it is only put in
    g_in_version = gbuffer->version;
}

/// The copy was made again for the shadows' part (WSModLightingGbufferPutAgain): the occlusion is put in first, if this
/// round has any.
///
/// @param context  The game's immediate context.
/// @param gbuffer  The copy.
static void put_again(ID3D11DeviceContext* context, const WSModLightingGbuffer* gbuffer) {
    if (g_round.open && g_round.applied) {
        put_in(context, gbuffer);
    }
}

/// With the depth the draw reads: puts the occlusion into the copy of the G-buffer texture its
/// sky light reads (d3d11/lighting_gbuffer), unless it is in there from the round before.
///
/// @param context       The game's immediate context, at the draw that decides a round that lights the scene.
/// @param depth         The view the draw has in t3.
/// @param depth_width   Its size.
/// @param depth_height  The same.
/// @return true if it is in; false if the depth or normals do not fit the lit image, our objects could not be made or
///         the texture cannot be copied.
static bool apply_with_depth(ID3D11DeviceContext* context, ID3D11ShaderResourceView* depth, const UINT depth_width,
                             const UINT depth_height) {
    UINT width = 0;
    UINT height = 0;
    wsmod_d3d11_view_size((ID3D11View*)g_lit, &width, &height);
    WSModLightingGbuffer gbuffer;
    if (!wsmod_lighting_gbuffer_open(context, &gbuffer)) {
        return false;
    }
    // checked first: a round of another size that cannot be lit anyway must not remake our textures
    if (depth_width != width || depth_height != height || gbuffer.width != width || gbuffer.height != height) {
        if (!g_said_no_views) {
            g_said_no_views = true;
            wsmod_log("ssao: the depth or the normals are not the lit image's size, %ux%u; no occlusion there",
                      width, height);
        }
        return false;
    }
    bool renewed = false; // what our textures held is gone
    const bool ready = wsmod_occlusion_passes_ready(width, height, &renewed);
    if (renewed) {
        g_occlusion_fresh = false;
    }
    if (!ready) {
        return false;
    }
    if (gbuffer.changes != g_worked_out_from || (uintptr_t)depth != g_worked_out_depth) {
        g_worked_out_from = gbuffer.changes;
        g_worked_out_depth = (uintptr_t)depth;
        g_occlusion_fresh = false; // the game has drawn into the normals since, or reads another depth
    }
    const int timing = wsmod_gpu_timer_begin(g_timer, context);
    const bool fresh = g_occlusion_fresh;
    *(fresh ? &g_reused : &g_computed) += 1;
    g_lit_before = g_settings.direct > 0 ? wsmod_lit_copy_take(context, g_lit) : nullptr;
    WSMOD_RELEASE_CLEAR(g_surfaces);
    if (g_lit_before) {
        ID3D11DeviceContext_PSGetShaderResources(context, 0, 1, &g_surfaces);
        wsmod_occlusion_passes_light(context);
    }
    if (!g_first_lit) {
        g_first_lit = (uintptr_t)g_lit; // only its identity is kept
    }
    const bool in = gbuffer.version == g_in_version;
    if (!in || !fresh) {
        if (in) {
            wsmod_lighting_gbuffer_renew(context, false, &gbuffer); // what is in there is another
        }
        const WSModOcclusionRun run = {
                .depth = fresh ? nullptr : depth, .normals = gbuffer.game,
                .use = WSMOD_OCCLUSION_INTO_ALPHA, .plants = (uintptr_t)g_lit != g_first_lit,
            };
        g_put_in = run;
        put_in(context, &gbuffer);
    }
    g_occlusion_fresh = true;
    wsmod_gpu_timer_end(g_timer, context, timing);
    say_running(width, height);
    return true;
}

/// apply_with_depth with what the draw has in t3.
///
/// @param context  The game's immediate context, at the draw that decides a round that lights the scene.
/// @return true if the occlusion is in.
static bool apply_occlusion(ID3D11DeviceContext* context) {
    D3D11_TEXTURE2D_DESC desc;
    ID3D11ShaderResourceView* depth = wsmod_lighting_draw_depth(context, &desc);
    const bool applied = depth && apply_with_depth(context, depth, desc.Width, desc.Height);
    WSMOD_RELEASE(depth);
    return applied;
}

/// When a round ends: if it had the occlusion, the light the round added is darkened by DIRECT_LIGHT of the
/// occlusion, and with debug_show_ao the occlusion is drawn over the lit image instead. Gives back the reference to the
/// round's target.
///
/// @param context  The game's immediate context.
/// @param ended    The round that ended.
static void end_round(ID3D11DeviceContext* context, const WSModRound* ended) {
    if (ended->applied && !wsmod_occlusion_passes_broken()) {
        WSModOcclusionRun run = {.out = g_lit};
        const int timing = wsmod_gpu_timer_begin(g_timer, context);
        if (g_lit_before) {
            run.use = WSMOD_OCCLUSION_OVER_ADDED_LIGHT;
            run.before = g_lit_before;
            run.surfaces = g_surfaces;
            wsmod_occlusion_passes_run(context, &run);
        }
        if (g_show_ao) {
            run.use = WSMOD_OCCLUSION_SHOWN;
            wsmod_occlusion_passes_run(context, &run);
        }
        wsmod_gpu_timer_end(g_timer, context, timing);
    }
    g_lit_before = nullptr;
    WSMOD_RELEASE_CLEAR(g_surfaces);
    WSMOD_RELEASE(g_lit);
    g_lit = nullptr;
}

/// current_shader's cache: the last draw's pixel shader and the mark pixel_shader_made left on it (ROLE_GUID).
static WSModD3D11MarkCache g_role_cache;

/// Which lighting shader the draw binds, from the mark pixel_shader_made left on it (through g_role_cache: draws in
/// a row mostly share a shader).
///
/// @param context  The game's immediate context.
/// @return Its role and variant; role WSMOD_LIGHTING_NONE (variant -1) for any other shader, or none.
static WSModLightingShader current_shader(ID3D11DeviceContext* context) {
    WSModLightingShader shader = {.role = WSMOD_LIGHTING_NONE, .variant = -1};
    (void)wsmod_d3d11_mark_drawn(&g_role_cache, context, &ROLE_GUID, &shader, sizeof shader);
    return shader;
}

/// Before each of the game's draws: follows the lighting rounds (rounds.c decides, this does the work).
///
/// @param context  The game's immediate context (d3d11/hooks passes no other).
/// @return the shader to draw with in place of the game's (sky_variants), or nullptr.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* context) {
    if (g_off_switch.on || wsmod_occlusion_passes_broken()) {
        if (g_round.open) {
            const WSModRound ended = g_round;
            memset(&g_round, 0, sizeof g_round);
            end_round(context, &ended); // gives back the round's reference
        }
        return nullptr;
    }
    WSModRoundDraw draw = {.shader = current_shader(context)};
    ID3D11RenderTargetView* lit = nullptr;
    if (draw.shader.role != WSMOD_LIGHTING_NONE) {
        describe_draw(context, &draw, &lit);
    }
    else if (g_round.open && leaves_target(context)) {
        ID3D11RenderTargetView* target = nullptr;
        ID3D11DeviceContext_OMGetRenderTargets(context, 1, &target, nullptr);
        draw.leaves_target = true;
        draw.target = (uintptr_t)target;
        WSMOD_RELEASE(target); // only its identity is needed
    }
    const WSModRoundSteps steps = wsmod_round_step(&g_round, &draw);
    if (steps.end) {
        end_round(context, &steps.ended);
    }
    if (draw.shader.role == WSMOD_LIGHTING_NONE) {
        return nullptr;
    }
    if (!g_lit) {
        g_lit = lit; // keeps the reference for the round
    }
    else {
        WSMOD_RELEASE(lit);
    }
    if (steps.decide && steps.scene && apply_occlusion(context)) {
        wsmod_round_applied(&g_round);
    }
    const bool sky = draw.shader.role == WSMOD_LIGHTING_SUN || draw.shader.role == WSMOD_LIGHTING_SUN_DEPTH;
    if (g_round.applied && sky) {
        wsmod_lighting_gbuffer_bind(context);
    }
    return wsmod_round_swaps(&g_round, draw.shader) ? wsmod_sky_variants_partner(draw.shader.variant) : nullptr;
}

// ---------------------------------------------------------------------------------------------------------------
// the device

/// When the game makes a pixel shader: marks its lighting shaders (ROLE_GUID), so a draw can tell them apart without
/// a lookup table, and keeps or makes the LightSunSkyPS variants that apply the ambient occlusion.
///
/// @param device    The game's device.
/// @param bytecode  The bytecode the game passed to CreatePixelShader.
/// @param size      Its size in bytes.
/// @param shader    The shader the device made from it.
static void pixel_shader_made(ID3D11Device* device, const void* bytecode, const SIZE_T size,
                              ID3D11PixelShader* shader) {
    const WSModLightingShader found = wsmod_lighting_shader(bytecode, size);
    if (found.role == WSMOD_LIGHTING_NONE ||
        !wsmod_d3d11_mark_set((ID3D11DeviceChild*)shader, &ROLE_GUID, &found, sizeof found)) {
        return;
    }
    if (found.variant >= 0 && found.variant < WSMOD_SUN_VARIANTS) {
        wsmod_sky_variants_made(device, bytecode, size, found.variant, shader);
    }
}

/// When the game has made its device, and every hook is in place: hands it on, and makes the GPU timer for
/// debug_log_cost.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
static void device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_context = immediate;
    // kept, as the device and its immediate context are, for as long as the game runs
    ID3D11DeviceContext1* context1 = wsmod_d3d11_context1(immediate);
    wsmod_lit_copy_device_made(device);
    wsmod_occlusion_passes_device_made(device, context1, &g_settings);
    if (g_log_cost) {
        g_timer = wsmod_gpu_timer_create(device, TIMINGS, "ssao");
    }
    wsmod_log("ssao: the game made its D3D11 device; waiting for its lighting shaders");
}

/// At the end of each frame (before Present): the occlusion is worked out again for the next frame, even if no draw
/// into the normals was seen, so a round never applies an earlier frame's.
///
/// @param swap_chain  Unused.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    g_first_lit = 0;
    g_occlusion_fresh = false;
    const uint64_t now_ms = GetTickCount64();
    log_cost(now_ms);
    wsmod_file_switch_follow(&g_off_switch, now_ms, "ssao: off (wsmod\\ssao_off is there)", "ssao: on again");
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .pixel_shader_made = pixel_shader_made, .before_draw = before_draw,
        .before_present = before_present,
    };

/// Reads the settings and asks to be told about the game's device.
///
/// @param settings  The [ssao] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    WSModSsaoOptions options;
    char error[160];
    if (!wsmod_ssao_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("ssao: [ssao] rejected, nothing changed (%s)", error);
        return;
    }
    g_settings.strength = (float)options.strength / (float)WSMOD_SSAO_DEFAULT_STRENGTH;
    // debug_show_ao skips the direct passes, and with the share off it draws exactly what it drew before
    // there was one (the shown alpha is the occlusion too), so the two can be compared
    g_settings.direct = options.debug_show_ao ? 0.0f : DIRECT_LIGHT;
    g_show_ao = options.debug_show_ao;
    g_log_cost = options.debug_log_cost;

    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\ssao_off");
    wsmod_lighting_gbuffer_first(put_again);
    if (!wsmod_lighting_gbuffer_install() || !wsmod_d3d11_listen("ssao", &LISTENER)) {
        return;
    }
    if (g_log_cost) {
        wsmod_d3d11_log_cost();
    }
    wsmod_log("ssao: ASSAO, strength %u%%, radius %.0f cm to %.0f m, %u%% on direct light%s%s",
              options.strength, (double)WSMOD_ASSAO_RADIUS_M * 100.0, (double)WSMOD_ASSAO_FADE_TO_M,
              (unsigned)(g_settings.direct * 100.0f + 0.5f),
              options.debug_show_ao ? ", debug_show_ao" : "", options.debug_log_cost ? ", debug_log_cost" : "");
}

const WSModFeature wsmod_ssao_feature = {
        .name = "ssao",
        .enabled_by_default = true,
        .description = WSMOD_SSAO_DESCRIPTION,
        .default_settings = WSMOD_SSAO_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_SSAO_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_SSAO_KEYS,
        .apply = apply,
    };
