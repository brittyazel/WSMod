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
// alpha when a round starts, and the game's own lighting applies it to ambient light only. It stays there for the
// rounds after it, and the alpha is put back from a copy before the game reads it itself or draws into it
// (g_in_alpha).
//
// That darkens the sky's light only, which is a small part of a sunlit scene. With direct_light_percent the rest of
// the light gets part of the occlusion too: the lit image is copied when the occlusion goes in, and when the round ends
// the light it added is multiplied by m = lerp(1, ao, direct) (what was there before the round, such as the sky and
// the round's first half, is kept from the copy). The alpha then gets ao / m, so the sky's light still ends at ao.
//
// The sky light is drawn by pairs of shaders, of which only one applies that alpha: while the occlusion is in it, a
// draw with the other gets its partner (sky_variants). The depth, normals and camera the passes need are taken from
// the game's own lighting draws (scene_images); the passes are occlusion_passes, which draws make a round is rounds,
// and the log of what came of each is round_trace. What is here ties them together: it follows the game's draws,
// decides when the occlusion is worked out again, and puts it in and takes it out around each round.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "ssao.h"

#include "assao.h"
#include "lighting_shaders.h"
#include "occlusion_passes.h"
#include "options.h"
#include "round_trace.h"
#include "rounds.h"
#include "scene_images.h"
#include "sky_variants.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/constants.h"
#include "../../platform/d3d11/gpu_vendor.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/d3d11/timer.h"
#include "../../platform/files.h"
#include "../../platform/log.h"
#include "../../utils/frame_fresh.h"

#include <string.h>

// with debug_log_cost: GPU timings in flight (read back a few frames later), and how many go into each logged average
#define TIMINGS 8
#define TIMINGS_PER_LOG 600

// marks a pixel shader with its WSModLightingRole (ID3D11DeviceChild private data)
static constexpr GUID ROLE_GUID = {
        .Data1 = 0x5e1d0a0c, .Data2 = 0x2b6f, .Data3 = 0x4c9e, .Data4 = {0x9a, 0x51, 0x3d, 0x7c, 0x11, 0xa4, 0x6b, 0x02}
    };

// settings, fixed after apply
static WSModOcclusionSettings g_settings;
static bool g_show_ao;
static bool g_log_cost;
static bool g_trace;

// ---------------------------------------------------------------------------------------------------------------
// what is only touched by the thread that renders (all the draws are on the immediate context)

/// The lighting round in progress (see rounds.h), and its lit-image target, with a reference.
static WSModRound g_round;
static ID3D11RenderTargetView* g_lit;
static bool g_lit_saved; // the round's lit image was copied before its light (direct_light_percent)

// Whether our textures hold the finished occlusion of the G-buffer as it is now. Made when it is worked out;
// lost when the game draws into the G-buffer's normal texture (the clutter round and the next frame do), and when the
// views or the size change; not fresh after the end of every frame. While fresh, a round only applies it: one cheap
// pass instead of 18. A round that works the occlusion out only because of the frame's end is counted
// (g_stale_reuses).
static WSModFrameFresh g_occlusion;
static unsigned g_stale_reuses;
// Whether the game's render targets now include the G-buffer's normal texture (followed while g_occlusion is fresh
// or carried). The occlusion stops being fresh at the game's next draw into it, not at the bind: the game binds it
// between the two halves of a round in some scenes without drawing into it.
static bool g_normal_bound;
// Whether the occlusion is in the alpha of the game's normal texture now, and with which share (WSModOcclusionRun's
// sky_only). It stays in after a round, for the next one, until the game reads the texture in a draw that is not its
// lighting, or binds it to draw into it (or clear it): putting it back and in again at every round cost more than
// working it out.
static bool g_in_alpha;
static bool g_in_alpha_sky_only;
static uintptr_t g_first_lit; // this frame's first lit image with occlusion; the grass and shrubs have another
static unsigned g_computed; // rounds since the last cost line that worked the occlusion out, and that reused it
static unsigned g_reused;

/// wsmod\ssao_off: nothing is darkened while it is there.
static WSModFileSwitch g_off_switch;

static WSModGpuTimer* g_timer; // GPU time around our work, with debug_log_cost
static double g_timing_total_ms;
static double g_timing_max_ms;
static unsigned g_timing_count;

static UINT g_width; // the size the occlusion was last drawn at
static UINT g_height;

// the trace (debug_ao_trace): what came of the round in progress, and whether the views its deciding draw reads (t2,
// t3) are the ones the occlusion is worked out from
static WSModRoundOutcome g_outcome;
static bool g_views_match = true;

// logged once, not every frame
static bool g_said_running;
static bool g_said_no_views;
static bool g_said_given_back;

// ---------------------------------------------------------------------------------------------------------------
// the GPU time our work takes (debug_log_cost)

/// One lighting round's GPU time, from the timer: added up, and logged as an average every TIMINGS_PER_LOG rounds.
///
/// @param slot  The timer's slot (not used).
/// @param ms    The GPU time, in milliseconds.
/// @param user  Not used.
static void timed([[maybe_unused]] const int slot, const double ms, [[maybe_unused]] void* user) {
    g_timing_total_ms += ms;
    g_timing_max_ms = ms > g_timing_max_ms ? ms : g_timing_max_ms;
    if (++g_timing_count == TIMINGS_PER_LOG) {
        wsmod_log("ssao: GPU time per lighting round %.3f ms on average, %.3f ms at most (%u rounds, %ux%u; "
                  "occlusion worked out %u times, reused %u times)",
                  g_timing_total_ms / g_timing_count, g_timing_max_ms, g_timing_count, g_width, g_height,
                  g_computed, g_reused);
        g_computed = 0;
        g_reused = 0;
        g_timing_total_ms = 0;
        g_timing_max_ms = 0;
        g_timing_count = 0;
    }
}

// ---------------------------------------------------------------------------------------------------------------
// following the lighting rounds

/// Notes the size the occlusion is drawn at, for debug_log_cost, and logs it once.
///
/// @param width   The lit image's width in pixels.
/// @param height  Its height in pixels.
static void say_running(const UINT width, const UINT height) {
    g_width = width;
    g_height = height;
    if (!g_said_running) {
        g_said_running = true;
        wsmod_log("ssao: drawing occlusion, %ux%u, into the G-buffer's ambient occlusion%s", width, height,
                  g_show_ao ? " (debug_show_ao: the occlusion alone is shown)" : "");
    }
}

/// What rounds.c needs to know about a lighting draw: its target and the target's size, the viewport, whether t3
/// holds a depth buffer, and (for the trace) which view t2 holds.
///
/// @param c     The game's immediate context.
/// @param draw  Receives the facts; what is not there is left as it was.
/// @param lit   Receives the first render target, with a reference, or nullptr.
static void describe_draw(ID3D11DeviceContext* c, WSModRoundDraw* draw, ID3D11RenderTargetView** lit) {
    ID3D11RenderTargetView* view = nullptr;
    ID3D11DeviceContext_OMGetRenderTargets(c, 1, &view, nullptr);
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
    ID3D11DeviceContext_RSGetViewports(c, &viewports, &viewport);
    if (viewports >= 1) {
        draw->viewport_x = viewport.TopLeftX;
        draw->viewport_y = viewport.TopLeftY;
        draw->viewport_width = viewport.Width;
        draw->viewport_height = viewport.Height;
    }
    ID3D11ShaderResourceView* normals = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(c, 2, 1, &normals);
    draw->normals = (uintptr_t)normals;
    WSMOD_RELEASE(normals); // only its identity is kept
    ID3D11ShaderResourceView* depth = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(c, 3, 1, &depth);
    if (!depth) {
        return;
    }
    draw->depth_bound = true;
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)depth, &desc);
    ID3D11ShaderResourceView_Release(depth);
    if (texture) {
        draw->depth_is_buffer = (desc.BindFlags & D3D11_BIND_DEPTH_STENCIL) != 0;
        ID3D11Texture2D_Release(texture);
    }
}

/// Puts the alpha of the game's normal texture back, if the occlusion is in it.
///
/// @param c  The game's immediate context.
static void take_out_of_alpha(ID3D11DeviceContext* c) {
    if (g_in_alpha) {
        g_in_alpha = false;
        wsmod_scene_images_restore_normals(c);
    }
}

/// Whether the draw about to be made leaves the colour of its render target as it is: it has no pixel shader, or its
/// blend state does not write the first target.
///
/// @param c  The game's immediate context.
/// @return True if so.
static bool leaves_target(ID3D11DeviceContext* c) {
    ID3D11PixelShader* shader = nullptr;
    ID3D11DeviceContext_PSGetShader(c, &shader, nullptr, nullptr);
    if (!shader) {
        return true;
    }
    ID3D11PixelShader_Release(shader); // the context keeps it
    ID3D11BlendState* blend = nullptr;
    FLOAT factor[4];
    UINT samples = 0;
    ID3D11DeviceContext_OMGetBlendState(c, &blend, factor, &samples);
    if (!blend) {
        return false; // the default state writes everything
    }
    D3D11_BLEND_DESC desc;
    ID3D11BlendState_GetDesc(blend, &desc);
    ID3D11BlendState_Release(blend);
    return desc.RenderTarget[0].RenderTargetWriteMask == 0;
}

/// At the draw that decides a round that lights the scene: puts the occlusion into the G-buffer's alpha, before any
/// of the round's sky light reads it.
///
/// @param c  The game's immediate context, at that draw.
/// @return true if it did; false if the views do not fit, our objects could not be made or the normal texture cannot be
///         written (g_outcome says which).
static bool apply_occlusion(ID3D11DeviceContext* c) {
    UINT width = 0;
    UINT height = 0;
    wsmod_d3d11_view_size((ID3D11View*)g_lit, &width, &height);
    if (g_trace) {
        g_views_match = wsmod_scene_images_bound(c);
    }
    // the views are checked first: a round of another size that cannot be lit anyway must not remake our textures
    if (!wsmod_scene_images_fit(width, height)) {
        g_outcome = WSMOD_ROUND_NO_FIT;
        // the first round: the camera and views come from its lighting, for the next one
        if (wsmod_scene_images()->have_camera && !g_said_no_views) {
            g_said_no_views = true;
            wsmod_log("ssao: the depth or normal views do not match the %ux%u target; waiting for new ones",
                      width, height);
        }
        return false;
    }
    bool renewed = false; // what our textures held is gone
    const bool ready = wsmod_occlusion_passes_ready(width, height, &renewed);
    if (renewed) {
        wsmod_frame_fresh_lost(&g_occlusion);
    }
    if (!ready) {
        g_outcome = WSMOD_ROUND_NOT_READY;
        return false;
    }
    renewed = false; // the copy of the normals holds nothing yet
    const bool writable = wsmod_scene_images_normal_target(&renewed);
    if (renewed) {
        g_in_alpha = false; // it was in another texture's
        wsmod_frame_fresh_lost(&g_occlusion);
    }
    if (!writable) {
        g_outcome = WSMOD_ROUND_NO_NORMAL_TARGET;
        return false;
    }
    g_outcome = WSMOD_ROUND_APPLIED;
    const int timing = wsmod_gpu_timer_begin(g_timer, c);
    if (wsmod_frame_fresh_take_stale(&g_occlusion)) {
        const unsigned count = ++g_stale_reuses;
        if (count == 1 || count % 600 == 0) {
            wsmod_log("ssao: a lighting round would have reused an earlier frame's occlusion (%u times so far); "
                      "worked out again", count);
        }
    }
    const bool fresh = g_occlusion.fresh;
    if (!fresh) {
        take_out_of_alpha(c); // an earlier frame's, if the game has not drawn over it
        // while fresh, the game has not drawn into the normals since the last round put their alpha back from the
        // copy, so the copy still holds them
        wsmod_scene_images_save_normals(c);
    }
    *(fresh ? &g_reused : &g_computed) += 1;
    // the copy first: whether there is one decides how much of the occlusion the G-buffer's alpha gets
    g_lit_saved = g_settings.direct > 0 && !g_show_ao && wsmod_scene_images_save_lit(c, g_lit);
    const WSModSceneImages* images = wsmod_scene_images();
    const bool sky_only = !g_lit_saved;
    if (g_in_alpha && g_in_alpha_sky_only != sky_only) {
        take_out_of_alpha(c);
    }
    if (!g_first_lit) {
        g_first_lit = (uintptr_t)g_lit; // only its identity is kept
    }
    const WSModOcclusionRun run = {
            .camera = images->camera, .depth = fresh ? nullptr : images->depth,
            .normals = images->normal, .use = WSMOD_OCCLUSION_INTO_ALPHA, .out = images->normal_target,
            .plants = (uintptr_t)g_lit != g_first_lit, .sky_only = sky_only,
        };
    if (!g_in_alpha) {
        wsmod_occlusion_passes_run(c, &run);
        g_in_alpha = true;
        g_in_alpha_sky_only = sky_only;
    }
    if (!fresh) {
        wsmod_frame_fresh_made(&g_occlusion);
        g_normal_bound = false; // the game's lighting reads the normals, so they are not one of its targets now
    }
    wsmod_gpu_timer_end(g_timer, c, timing);
    say_running(width, height);
    return true;
}

/// When a round ends: if its occlusion went into the G-buffer's alpha (where it stays: g_in_alpha), the light the round
/// added is darkened by direct_light_percent of the occlusion, and with debug_show_ao the occlusion is drawn over the
/// lit image instead. Gives back the reference to the round's target.
///
/// @param c      The game's immediate context.
/// @param ended  The round that ended.
static void end_round(ID3D11DeviceContext* c, const WSModRound* ended) {
    if (g_trace) {
        wsmod_round_trace(ended, g_outcome, g_views_match, (uintptr_t)wsmod_scene_images()->normal);
    }
    g_outcome = WSMOD_ROUND_NOT_SCENE;
    g_views_match = true;
    if (ended->applied && !wsmod_occlusion_passes_broken()) {
        const WSModSceneImages* images = wsmod_scene_images();
        WSModOcclusionRun run = {.out = g_lit, .sky_only = !g_lit_saved};
        if (g_lit_saved) {
            // not timed: debug_log_cost averages one timing a round, the one that puts the occlusion in
            run.use = WSMOD_OCCLUSION_OVER_ADDED_LIGHT;
            run.before = images->lit_before;
            wsmod_occlusion_passes_run(c, &run);
        }
        if (g_show_ao) {
            run.use = WSMOD_OCCLUSION_SHOWN;
            wsmod_occlusion_passes_run(c, &run);
        }
    }
    g_lit_saved = false;
    WSMOD_RELEASE(g_lit);
    g_lit = nullptr;
}

/// current_shader's cache: the last draw's pixel shader and the mark pixel_shader_made left on it (ROLE_GUID).
static WSModD3D11MarkCache g_role_cache;

/// Which lighting shader the draw binds, from the mark pixel_shader_made left on it (through g_role_cache: draws in
/// a row mostly share a shader).
///
/// @param c  The game's immediate context.
/// @return Its role and variant; role WSMOD_LIGHTING_NONE (variant -1) for any other shader, or none.
static WSModLightingShader current_shader(ID3D11DeviceContext* c) {
    WSModLightingShader shader = {.role = WSMOD_LIGHTING_NONE, .variant = -1};
    ID3D11PixelShader* bound = nullptr;
    ID3D11DeviceContext_PSGetShader(c, &bound, nullptr, nullptr);
    (void)wsmod_d3d11_mark_cached(&g_role_cache, (ID3D11DeviceChild*)bound, &ROLE_GUID, &shader, sizeof shader);
    WSMOD_RELEASE(bound); // the context keeps it, and the cache holds a reference of its own
    return shader;
}

/// Before each of the game's draws: follows the lighting rounds (rounds.c decides, this does the work).
///
/// @param c  The game's immediate context (d3d11/hooks passes no other).
/// @return the shader to draw with in place of the game's (sky_variants), or nullptr.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* c) {
    if (g_off_switch.on || wsmod_occlusion_passes_broken()) {
        if (g_round.open) {
            const WSModRound ended = g_round;
            memset(&g_round, 0, sizeof g_round);
            end_round(c, &ended); // gives back the round's reference
        }
        take_out_of_alpha(c);
        return nullptr;
    }
    if (g_normal_bound) {
        wsmod_frame_fresh_lost(&g_occlusion); // the game draws into the normal texture
        g_normal_bound = false;
    }
    WSModRoundDraw draw = {.shader = current_shader(c)};
    ID3D11RenderTargetView* lit = nullptr;
    if (draw.shader.role != WSMOD_LIGHTING_NONE) {
        describe_draw(c, &draw, &lit);
    }
    else if (g_round.open && leaves_target(c)) {
        ID3D11RenderTargetView* target = nullptr;
        ID3D11DeviceContext_OMGetRenderTargets(c, 1, &target, nullptr);
        draw.leaves_target = true;
        draw.target = (uintptr_t)target;
        WSMOD_RELEASE(target); // only its identity is needed
    }
    const WSModRoundSteps steps = wsmod_round_step(&g_round, &draw);
    if (steps.end) {
        end_round(c, &steps.ended);
        if (g_log_cost && draw.shader.role == WSMOD_LIGHTING_NONE) {
            wsmod_gpu_timer_collect(g_timer, c, timed, nullptr);
        }
    }
    if (draw.shader.role == WSMOD_LIGHTING_NONE) {
        if (g_in_alpha && !g_round.open && wsmod_scene_images_normals_bound(c)) {
            // CompositePS lays the grass and shrubs, lit in a target of their own, over the scene by this alpha: with
            // the occlusion in it they could be seen through
            take_out_of_alpha(c);
            if (!g_said_given_back) {
                g_said_given_back = true;
                wsmod_log("ssao: the game reads the normals' alpha itself after its lighting; given back before that");
            }
        }
        return nullptr;
    }
    if (!g_lit) {
        g_lit = lit; // keeps the reference for the round
    }
    else {
        WSMOD_RELEASE(lit);
    }
    if (steps.decide) {
        if (steps.scene && apply_occlusion(c)) {
            wsmod_round_applied(&g_round);
        }
        else {
            take_out_of_alpha(c); // a round without it (the water's) reads the alpha as the game left it
        }
    }
    if (steps.take_camera && wsmod_scene_images_take(c)) {
        wsmod_frame_fresh_lost(&g_occlusion);
    }
    return wsmod_round_swaps(&g_round, draw.shader) ? wsmod_sky_variants_partner(draw.shader.variant) : nullptr;
}

/// Follows whether the game's render targets include the G-buffer's normal texture, while the occlusion is fresh: the
/// game's next draw into it makes it stale (before_draw). Its alpha is put back first, before the game can draw into
/// it, clear it, or have draws into it recorded.
///
/// @param c        The game's immediate context (d3d11/hooks passes no other).
/// @param count    How many targets, or D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL (ignored).
/// @param targets  The render-target views.
/// @param depth    The depth-stencil view (not used).
static void before_set_targets(ID3D11DeviceContext* c, const UINT count,
                               ID3D11RenderTargetView* const* targets,
                               [[maybe_unused]] ID3D11DepthStencilView* depth) {
    const bool followed = wsmod_frame_fresh_followed(&g_occlusion);
    if ((!followed && !g_in_alpha) || wsmod_occlusion_passes_running() ||
        count == D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL || !wsmod_scene_images()->normal_texture) {
        return;
    }
    g_normal_bound = false;
    for (UINT i = 0; targets && i < count && i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; i++) {
        if (!targets[i]) {
            continue;
        }
        ID3D11Resource* resource = nullptr;
        ID3D11RenderTargetView_GetResource(targets[i], &resource);
        const bool normals = resource == (ID3D11Resource*)wsmod_scene_images()->normal_texture;
        WSMOD_RELEASE(resource);
        if (normals) {
            take_out_of_alpha(c);
            g_normal_bound = followed;
            return;
        }
    }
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

/// When the game has made its device, and every hook is in place: hands it on, with what reads the game's
/// constants, and makes the GPU timer for debug_log_cost.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
static void device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    // kept, as the device and its immediate context are, for as long as the game runs
    ID3D11DeviceContext1* context1 = wsmod_d3d11_context1(immediate);
    WSModD3D11Constants* constants = wsmod_d3d11_constants_create(device);
    if (!constants) {
        wsmod_log("ssao: could not make the shader that reads the game's camera; copying it directly");
    }
    wsmod_scene_images_device_made(device, context1, constants, g_trace);
    wsmod_occlusion_passes_device_made(device, context1, &g_settings);
    wsmod_gpu_note_ghost(device, "ssao");
    if (g_log_cost) {
        g_timer = wsmod_gpu_timer_create(device, TIMINGS, "ssao");
        g_log_cost = g_timer != nullptr;
    }
    wsmod_log("ssao: the game made its D3D11 device; waiting for its lighting shaders");
}

/// After the game's draws recorded on other threads were played back (parallel_draws): if the normal texture was
/// bound, they drew into it, so the occlusion is no longer fresh, as at a draw seen by before_draw.
///
/// @param c  The immediate context they were played back on (not used).
static void after_played_back([[maybe_unused]] ID3D11DeviceContext* c) {
    if (g_normal_bound) {
        wsmod_frame_fresh_lost(&g_occlusion);
        g_normal_bound = false;
    }
}

/// At the end of each frame (before Present): the occlusion is worked out again for the next frame, even if no draw
/// into the normals was seen, so a round never applies an earlier frame's.
///
/// @param swap_chain  Unused.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    g_first_lit = 0;
    wsmod_frame_fresh_frame_end(&g_occlusion);
    if (wsmod_file_switch_changed(&g_off_switch, GetTickCount64())) {
        wsmod_log("ssao: %s", g_off_switch.on ? "off (wsmod\\ssao_off is there)" : "on again");
    }
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .pixel_shader_made = pixel_shader_made, .before_draw = before_draw,
        .before_set_targets = before_set_targets, .after_played_back = after_played_back,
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
    // direct_light_percent (the shown alpha is the occlusion too), so the two can be compared
    g_settings.direct = options.debug_show_ao ? 0.0f : (float)options.direct_light_percent / 100.0f;
    g_show_ao = options.debug_show_ao;
    g_log_cost = options.debug_log_cost;
    g_trace = options.debug_ao_trace;

    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\ssao_off", 250);
    if (!wsmod_d3d11_listen("ssao", &LISTENER)) {
        return;
    }
    if (g_log_cost) {
        wsmod_d3d11_log_cost();
    }
    wsmod_log("ssao: ASSAO, strength %u%%, radius %.0f cm to %.0f m, %u%% on direct light%s%s%s",
              options.strength, (double)WSMOD_ASSAO_RADIUS_M * 100.0, (double)WSMOD_ASSAO_FADE_TO_M,
              (unsigned)(g_settings.direct * 100.0f + 0.5f),
              options.debug_show_ao ? ", debug_show_ao" : "", options.debug_log_cost ? ", debug_log_cost" : "",
              options.debug_ao_trace ? ", debug_ao_trace" : "");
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
