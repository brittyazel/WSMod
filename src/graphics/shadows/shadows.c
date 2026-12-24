// shadows - the game's sun shadows
//
// The game has one sun shadow map, 4096x4096 R16 depth at the highest setting, rendered before the lighting each
// frame and read only by the LightSunSkyPS variants that declare a comparison sampler (t9, s9): shadow uvz =
// cb1[11..13] . the view-space position; 3x3 sample_c_lz taps at the uv offsets in cb1[14].x/.y/.z (each pair of
// them), averaged; the shadow fades out as (|position|^2 * cb1[14].w)^2 nears 1; then cb1[8].w lifts it (shadow +
// cb1[8].w * (1 - shadow)). Every shadowed variant reads them the same way. In game the map spans about 218 m of ground
// while the shadow fades out by 45 m, so shadows can show further with the map as it is: shadow_distance_m.
//
// This file follows the game's shaders, targets and draws (d3d11/hooks), recognises the map, and hands each event to
// the modules that do the work:
//   - the filter (shadow_filter): at the shadowed lighting draws that cover the screen, filter_ps works the shadow
//     out and compose_ps puts it into the copy of the G-buffer texture the draw is given (d3d11/lighting_gbuffer); the
//     draw's constants are changed so that it leaves its own lookup out (shadow_lighting);
//   - the character map (shadow_characters): the characters around the player taken out of the map and drawn into one
//     of their own, close up, so their shadows are crisp, and darken the sky's light under a canopy too; and the
//     scenery around the player drawn into another;
//   - the map drawn every second frame only, and used again in the one between (shadow_reuse), when just those
//     two maps are drawn;
//   - the GPU time, debug_log_cost (shadow_cost).
// Here too: the blob shadow under each character, left out while the map is drawn (blob_draws); and how far shadows
// show, told to game/scene_view, so that what casts only farther off is left out of the map.
//
// The map is recognised when the game binds it as a depth target: an R16 depth texture, square, 1024 or larger.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadows.h"

#include "blob_draws.h"
#include "options.h"
#include "../../utils/shader_scan.h"
#include "shadow_characters.h"
#include "shadow_cost.h"
#include "shadow_filter.h"
#include "shadow_lighting.h"
#include "shadow_reuse.h"
#include "shadow_switch.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/lighting_gbuffer.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/files.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/game/sky_light.h"
#include "../../platform/log.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MIN_MAP_SIZE 1024

// marks a pixel shader that reads a shadow map (ID3D11DeviceChild private data; its value is unused)
static constexpr GUID READS_SHADOW_GUID = {
        .Data1 = 0x7c3e81d2, .Data2 = 0x51a4, .Data3 = 0x4f0b, .Data4 = {0x8e, 0x26, 0x9d, 0x13, 0x47, 0xb5, 0xc0, 0x6a}
    };

/// How much of the sky's light a shadow takes away, 0 to 1.
static constexpr float AMBIENT = WSMOD_SHADOWS_DARKNESS_PERCENT / 100.0f;
/// How much a character's takes where it stands in the shade.
static constexpr float AMBIENT_IN_SHADE = WSMOD_SHADOWS_SHADE_DARKNESS_PERCENT / 100.0f;

// settings, fixed after apply
static float g_distance_m; // shadow_distance_m: how far from the camera shadows show

static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1; // for constant buffers bound with an offset; nullptr if there is none
static atomic_flag g_said_shader = ATOMIC_FLAG_INIT; // logged once: the game made a shader that reads a shadow map

// only touched by the thread that renders
static ID3D11Resource* g_shadow_texture; // the map, with a reference
static bool g_into_map; // the game's depth target now is the map

// ---------------------------------------------------------------------------------------------------------------
// following the game's draws

/// When the game makes a pixel shader: marks the ones that read a shadow map.
///
/// @param device    Unused.
/// @param bytecode  Its DXBC bytecode.
/// @param size      Its size in bytes.
/// @param shader    The shader made.
static void pixel_shader_made([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                              ID3D11PixelShader* shader) {
    if (!wsmod_shader_scan_compares(bytecode, size)) {
        return;
    }
    const BYTE mark = 1;
    if (wsmod_d3d11_mark_set((ID3D11DeviceChild*)shader, &READS_SHADOW_GUID, &mark, sizeof mark) &&
        !atomic_flag_test_and_set(&g_said_shader)) {
        wsmod_log("shadows: the game made its first pixel shader that reads a shadow map");
    }
}

/// wsmod\skip_far_shadows_off: everything is drawn into the map, however far its shadow falls, while it is there.
static WSModFileSwitch g_far_shadows_switch;

/// At the end of each frame: tells game/scene_view how far shadows show, for the next map.
static void tell_shadow_distance() {
    if (wsmod_file_switch_changed(&g_far_shadows_switch, GetTickCount64())) {
        wsmod_log("shadows: what casts only past where shadows show is %s",
                  g_far_shadows_switch.on ? "drawn into the map" : "left out of the map again");
    }
    const bool limited = !g_far_shadows_switch.on && !wsmod_shadow_switch_off();
    wsmod_scene_view_set_shadow_distance(limited ? g_distance_m : 0.0f);
}

/// When the game sets its targets: notes whether the depth target is the shadow map (recognising a new one by its
/// format and size). When it is, a new shadow is worked out from it, and unless only what is around the player is
/// rendered, the character map is no longer used until its characters are drawn.
///
/// @param c        The immediate context.
/// @param count    How many render targets, or D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL (nothing done).
/// @param targets  Unused.
/// @param depth    The depth target. May be nullptr.
static void before_set_targets(ID3D11DeviceContext* c, const UINT count,
                               [[maybe_unused]] ID3D11RenderTargetView* const* targets,
                               ID3D11DepthStencilView* depth) {
    if (count == D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL) {
        return; // the depth target stays
    }
    wsmod_shadow_filter_targets_set(depth);
    if (wsmod_shadow_filter_in_passes()) {
        return; // our own passes, at a lighting draw
    }
    g_into_map = false;
    if (!depth) {
        return;
    }
    ID3D11Resource* resource = nullptr;
    ID3D11DepthStencilView_GetResource(depth, &resource);
    if (!resource) {
        return;
    }
    if (resource == g_shadow_texture) {
        g_into_map = true;
    }
    else {
        D3D11_TEXTURE2D_DESC desc;
        if (wsmod_d3d11_texture_desc(resource, &desc) && desc.Format == DXGI_FORMAT_R16_TYPELESS &&
            desc.Width == desc.Height && desc.Width >= MIN_MAP_SIZE) {
            if (!g_shadow_texture) {
                wsmod_log("shadows: found the shadow map, %ux%u", desc.Width, desc.Height);
            }
            WSMOD_RELEASE(g_shadow_texture);
            ID3D11Resource_AddRef(resource);
            g_shadow_texture = resource;
            g_into_map = true;
        }
    }
    ID3D11Resource_Release(resource);
    if (g_into_map) {
        wsmod_blob_draws_map_bound(GetTickCount64());
        wsmod_shadow_cost_map_bound(c);
        wsmod_shadow_filter_map_new();
        if (wsmod_shadow_characters_alone()) {
            return; // the map stays as it was drawn
        }
        wsmod_shadow_characters_map_bound();
    }
}

/// Before a depth target is cleared: the map keeps what it holds while the characters alone are rendered.
///
/// @param c       Unused.
/// @param target  The depth target.
/// @return True to leave the clear out.
static bool leave_out_clear_depth([[maybe_unused]] ID3D11DeviceContext* c, ID3D11DepthStencilView* target) {
    return wsmod_shadow_characters_alone() && wsmod_d3d11_view_is_of((ID3D11View*)target, g_shadow_texture);
}

// reads_shadow's cache: the last draw's pixel shader and its READS_SHADOW_GUID mark
static WSModD3D11MarkCache g_reads_shadow_cache;

/// Whether the draw's pixel shader reads a shadow map (marked by pixel_shader_made when the game made it), through
/// g_reads_shadow_cache: draws in a row mostly share a shader.
///
/// @param c  The immediate context.
/// @return True if it is marked.
static bool reads_shadow(ID3D11DeviceContext* c) {
    ID3D11PixelShader* shader = nullptr;
    ID3D11DeviceContext_PSGetShader(c, &shader, nullptr, nullptr);
    BYTE mark = 0;
    const bool marked = wsmod_d3d11_mark_cached(&g_reads_shadow_cache, (ID3D11DeviceChild*)shader,
                                                &READS_SHADOW_GUID, &mark, sizeof mark);
    WSMOD_RELEASE(shader); // the context keeps it, and the cache holds a reference of its own
    return marked;
}

/// Before each of the game's draws on the immediate context: into one of our maps, the map's own state; at a lighting
/// draw that reads the game's map, the filter's shadow.
///
/// @param c  The immediate context.
/// @return nullptr: the game's pixel shader is kept.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* c) {
    wsmod_shadow_cost_draw_seen(c, g_into_map);
    wsmod_shadow_filter_draw_seen(c);
    if (wsmod_shadow_characters_drawing()) {
        wsmod_shadow_characters_before_draw(c);
        return nullptr;
    }
    if (g_into_map || !reads_shadow(c)) {
        return nullptr;
    }
    wsmod_shadow_cost_lit();
    if (wsmod_shadow_switch_off() || !wsmod_shadow_lighting_make(c)) {
        return nullptr;
    }
    const WSModShadowFilterMaps maps = wsmod_shadow_characters_for_filter();
    if (wsmod_shadow_filter_draw(c, &maps)) {
        wsmod_shadow_lighting_bind(c);
    }
    return nullptr;
}

/// After a draw: the game's cb1 put back, if before_draw changed it.
///
/// @param c  The immediate context.
static void after_draw(ID3D11DeviceContext* c) {
    wsmod_shadow_lighting_after_draw(c);
}

// ---------------------------------------------------------------------------------------------------------------
// the game's textures and device

/// When the game makes its device: kept, with its immediate context's ID3D11DeviceContext1, and passed to the filter;
/// the GPU timer made for debug_log_cost.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
static void device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_device = device; // the game keeps it for as long as it runs
    g_context1 = wsmod_d3d11_context1(immediate); // kept, as the immediate context is, for as long as the game runs
    wsmod_shadow_cost_device_made(device);
    wsmod_shadow_filter_device_made(device, g_context1, AMBIENT, AMBIENT_IN_SHADE, g_distance_m);
    wsmod_shadow_characters_device_made(device, immediate);
    wsmod_shadow_lighting_device_made(device, g_context1);
}

/// When the game replaces its device: from then on it draws as without WSMod, its shadows only as far as the game shows
/// them.
static void device_lost() {
    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_SHADOWS, false);
    wsmod_scene_view_set_shadow_distance(0.0f);
    wsmod_scene_view_forget_shadow_map();
    wsmod_shadow_characters_device_lost();
}

/// After the game's draws recorded on other threads were played back (parallel_draws): they wrote the targets bound
/// now, so the filtered shadow is no longer fresh if those include the depth or the G-buffer, as at a draw seen by
/// before_draw. With the map bound, the
/// filter's shadow and the shadow pass's timing are left as they are.
///
/// @param c  The immediate context.
static void after_played_back(ID3D11DeviceContext* c) {
    wsmod_shadow_cost_draw_seen(c, g_into_map);
    wsmod_shadow_filter_draw_seen(c);
}

/// When draws are recorded on another thread: into one of our maps, the recording needs room for the rasterizer state
/// of ours it has bound (wsmod_shadow_characters_before_recorded_draw).
///
/// @param immediate  Unused.
/// @param deferred   Unused.
/// @return That room, or nullptr: the draws are the game's own, or there is no memory (they work it out at each).
static void* recording_begin([[maybe_unused]] ID3D11DeviceContext* immediate,
                             [[maybe_unused]] ID3D11DeviceContext* deferred) {
    return wsmod_shadow_characters_drawing() ? calloc(1, sizeof(ID3D11RasterizerState*)) : nullptr;
}

/// Nothing to put back: the state ends with the recording. Frees the room.
///
/// @param immediate  Unused.
/// @param session    What recording_begin returned. May be nullptr.
static void recording_end([[maybe_unused]] ID3D11DeviceContext* immediate, void* session) {
    free(session);
}

/// Before a recorded draw: into one of our maps, the map's own state.
///
/// @param c        The deferred context.
/// @param session  What recording_begin returned. May be nullptr.
/// @param draw     Unused.
/// @return nullptr: the game's pixel shader is kept.
static ID3D11PixelShader* before_recorded_draw(ID3D11DeviceContext* c, void* session,
                                               [[maybe_unused]] const WSModD3D11Draw* draw) {
    if (wsmod_shadow_characters_drawing()) {
        wsmod_shadow_characters_before_recorded_draw(c, session);
    }
    return nullptr;
}

/// At the end of each frame (before Present): the filter's shadow and copy are worked out again for the next frame, and
/// the frame's timing ends.
///
/// @param swap_chain  Unused.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    wsmod_shadow_filter_frame_end();
    wsmod_shadow_cost_frame_end();
    wsmod_shadow_switch_frame_end();
    tell_shadow_distance();
    wsmod_sky_light_follow(WSMOD_SKY_LIGHT_SHADOWS, !wsmod_shadow_switch_off());
    wsmod_shadow_filter_set_sunlight(wsmod_sky_light_share());
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .device_lost = device_lost, .pixel_shader_made = pixel_shader_made,
        .before_draw = before_draw,
        .after_draw = after_draw, .before_set_targets = before_set_targets,
        .leave_out_clear_depth = leave_out_clear_depth, .after_played_back = after_played_back,
        .recording_begin = recording_begin, .recording_end = recording_end,
        .before_recorded_draw = before_recorded_draw,
        .before_present = before_present,
    };

/// Reads the settings and asks to be told about the game's device.
///
/// @param settings  The [shadows] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    WSModShadowsOptions options;
    char error[160];
    if (!wsmod_shadows_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("shadows: [shadows] rejected, nothing changed (%s)", error);
        return;
    }
    const bool log_cost = options.debug_log_cost;
    const uint32_t distance_m = options.shadow_distance_m;
    wsmod_shadow_characters_install();
    g_distance_m = (float)distance_m;
    if (!wsmod_lighting_gbuffer_install() || !wsmod_d3d11_listen("shadows", &LISTENER)) {
        return;
    }
    wsmod_shadow_switch_install();
    wsmod_blob_draws_install();
    wsmod_shadow_reuse_install(log_cost);
    (void)wsmod_file_switch_init(&g_far_shadows_switch, "wsmod\\skip_far_shadows_off", 1000);
    if (log_cost) {
        wsmod_shadow_cost_enable();
        wsmod_d3d11_log_cost();
    }
    wsmod_log("shadows: to %u m, %d%% dark%s", distance_m, WSMOD_SHADOWS_DARKNESS_PERCENT,
              log_cost ? ", debug_log_cost" : "");
}

const WSModFeature wsmod_shadows_feature = {
        .name = "shadows",
        .enabled_by_default = true,
        .description = WSMOD_SHADOWS_DESCRIPTION,
        .default_settings = WSMOD_SHADOWS_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_SHADOWS_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_SHADOWS_KEYS,
        .apply = apply,
    };
