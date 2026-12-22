// shadows - the game's sun shadows
//
// The game has one sun shadow map, 4096x4096 R16 depth at the highest setting, rendered before the lighting each
// frame and read only by the LightSunSkyPS variants that declare a comparison sampler (t9, s9): shadow uvz =
// cb1[11..13] . the view-space position; 3x3 sample_c_lz taps at the uv offsets in cb1[14].x/.y/.z (each pair of
// them), averaged; the shadow fades out as (|position|^2 * cb1[14].w)^2 nears 1; then cb1[8].w lifts it (shadow +
// cb1[8].w * (1 - shadow)). Every shadowed variant reads them the same way. In game the map spans about 218 m of ground
// while the shadow fades out by 45 m, so most of its texels are never read: the refit fits the map to the ground the
// shadows reach.
//
// This file follows the game's shaders, targets and draws (d3d11/hooks), recognises the map, and hands each event to
// the modules that do the work:
//   - the refit (shadow_refit): the zoom, fixed when the map is bound, and each lighting draw that reads the map given
//     a copy of its cb1 with the map rows changed to match (refit_cs);
//   - the map pass (shadow_map_pass): each draw into the map, on the immediate context or a recording's deferred one,
//     given a viewport zoomed around the camera's place in the map and a depth bias divided by the zoom;
//   - the filter (shadow_filter): at the shadowed lighting draws that cover the screen, filter_ps works the shadow out
//     and compose_ps puts it into a copy of the G-buffer texture the draw reads instead of the game's own lookup;
//   - the character map (shadow_characters): the characters near the player drawn again into a map of their own, so
//     their shadows also darken the sky's light under a canopy;
//   - the map drawn every second frame only, and used again in the one between (shadow_reuse);
//   - the diagnostic, debug_log_shadow (shadow_log), and the GPU time, debug_log_cost (shadow_cost).
// Here too: the blob shadow under each character, made from clear texels as the game makes its texture (its draws are
// then left out, blob_draws); with map_size, the game's map made larger; and how far shadows show, told to
// game/scene_view, so that what casts only farther off is left out of the map.
//
// The map is recognised when the game binds it as a depth target: an R16 depth texture, square, 1024 or larger.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadows.h"

#include "blob_draws.h"
#include "blob_shadow.h"
#include "options.h"
#include "shader_scan.h"
#include "shadow_characters.h"
#include "shadow_cost.h"
#include "shadow_filter.h"
#include "shadow_log.h"
#include "shadow_map_pass.h"
#include "shadow_refit.h"
#include "shadow_reuse.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/constants.h"
#include "../../platform/d3d11/gpu_vendor.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/files.h"
#include "../../platform/game/scene_view.h"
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

// settings, fixed after apply
static float g_ambient; // shadow_darkness_percent / 100: how much of the sky's light a shadow takes away
static UINT g_map_wanted; // map_size: the shadow map's texels across, when larger than the game's; 0: the game's
static atomic_uint g_game_map_size; // what the game asked for, when the map was made larger

static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1; // for constant buffers bound with an offset; nullptr if there is none
static WSModD3D11Constants* g_constants; // reads the game's constants; nullptr: copied directly
static atomic_uint g_shadow_shaders; // how many pixel shaders that read a shadow map the game made (for the log)

// only touched by the thread that renders
static ID3D11Resource* g_shadow_texture; // the map, with a reference
static UINT g_map_size; // its width and height, in texels
static bool g_into_map; // the game's depth target now is the map

/// The map's size as the game asked for it (it may have been made larger).
///
/// @return Its width in texels: what the game asked for, or g_map_size when it was not made larger.
static UINT game_map_size() {
    const UINT asked = atomic_load_explicit(&g_game_map_size, memory_order_relaxed);
    return asked && asked < g_map_size ? asked : g_map_size;
}

// ---------------------------------------------------------------------------------------------------------------
// following the game's draws

/// When the game makes a pixel shader: marks the ones that read a shadow map, and with debug_log_shadow notes its
/// checksum, to name it in the log.
///
/// @param device    Unused.
/// @param bytecode  Its DXBC bytecode.
/// @param size      Its size in bytes.
/// @param shader    The shader made.
static void pixel_shader_made([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                              ID3D11PixelShader* shader) {
    wsmod_shadow_log_shader_made((ID3D11DeviceChild*)shader, bytecode, size);
    if (!wsmod_shader_scan_compares(bytecode, size)) {
        return;
    }
    const BYTE mark = 1;
    if (wsmod_d3d11_mark_set((ID3D11DeviceChild*)shader, &READS_SHADOW_GUID, &mark, sizeof mark) &&
        atomic_fetch_add(&g_shadow_shaders, 1) == 0) {
        wsmod_log("shadows: the game made its first pixel shader that reads a shadow map");
    }
}

/// When the game makes a vertex shader: marks the ones that take a character's input, and with debug_log_shadow notes
/// its checksum, to name it in the census.
///
/// @param device    Unused.
/// @param bytecode  Its DXBC bytecode.
/// @param size      Its size in bytes.
/// @param shader    The shader made.
static void vertex_shader_made([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                               ID3D11VertexShader* shader) {
    wsmod_shadow_log_shader_made((ID3D11DeviceChild*)shader, bytecode, size);
    wsmod_shadow_characters_vertex_shader_made(shader, bytecode, size);
}

/// wsmod\skip_far_shadows_off: everything is drawn into the map, however far its shadow falls, while it is there.
static WSModFileSwitch g_far_shadows_switch;

/// Once the zoom is fixed for a pass: tells game/scene_view how far its shadows show, for the next pass.
static void tell_shadow_distance() {
    static bool said;
    if (wsmod_file_switch_changed(&g_far_shadows_switch, GetTickCount64())) {
        wsmod_log("shadows: what casts only past where shadows show is %s",
                  g_far_shadows_switch.on ? "drawn into the map" : "left out of the map again");
    }
    const float distance = wsmod_shadow_refit_distance();
    if (distance > 0.0f && !said) {
        said = true;
        wsmod_log("shadows: they show to %.0f m from the camera now; what casts only past that can be left out of "
                  "the map", (double)distance);
    }
    wsmod_scene_view_set_shadow_distance(g_far_shadows_switch.on ? 0.0f : distance);
}

/// When the game sets its targets: puts its own state back if the map pass was on, and notes whether the depth target
/// is the shadow map (recognising a new one by its format and size). When it is: the census check, the timings, the
/// zoom fixed, and the character map placed and cleared.
///
/// @param c        The immediate context.
/// @param count    How many render targets, or D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL (nothing done).
/// @param targets  The render targets.
/// @param depth    The depth target. May be nullptr.
static void before_set_targets(ID3D11DeviceContext* c, const UINT count, ID3D11RenderTargetView* const* targets,
                               ID3D11DepthStencilView* depth) {
    if (count == D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL) {
        return; // the depth target stays
    }
    wsmod_shadow_filter_targets_set(count, targets, depth);
    if (wsmod_shadow_filter_in_passes()) {
        return; // our own passes, at a lighting draw
    }
    wsmod_shadow_map_pass_end(c); // whatever the game binds now, its own state goes back first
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
            g_map_size = desc.Width;
            g_into_map = true;
        }
    }
    ID3D11Resource_Release(resource);
    if (g_into_map) {
        wsmod_shadow_log_map_bound();
        wsmod_shadow_cost_map_bound(c);
        wsmod_shadow_filter_map_new();
        wsmod_shadow_refit_map_bound(c, g_map_size, game_map_size());
        const WSModShadowRefitView refit = wsmod_shadow_refit_view(); // the zoom just fixed
        const WSModShadowCharactersPlace place = { // the window is placed in the zoomed map
                .rows = refit.rows, .camera_m = refit.camera_m, .zoom = refit.zoom, .map_size = g_map_size,
            };
        wsmod_shadow_characters_map_bound(c, &place);
        tell_shadow_distance();
    }
}

// reads_shadow's cache: the last draw's pixel shader and its READS_SHADOW_GUID mark
static WSModD3D11MarkCache g_reads_shadow_cache;

/// Whether the draw's pixel shader reads a shadow map (marked by pixel_shader_made when the game made it), through
/// g_reads_shadow_cache: draws in a row mostly share a shader.
///
/// @param c       The immediate context.
/// @param shader  Receives the bound pixel shader, identity only (the cache keeps a reference); nullptr if none.
/// @return True if it is marked.
static bool reads_shadow(ID3D11DeviceContext* c, ID3D11PixelShader** shader) {
    *shader = nullptr;
    ID3D11DeviceContext_PSGetShader(c, shader, nullptr, nullptr);
    BYTE mark = 0;
    const bool marked = wsmod_d3d11_mark_cached(&g_reads_shadow_cache, (ID3D11DeviceChild*)*shader,
                                                &READS_SHADOW_GUID, &mark, sizeof mark);
    WSMOD_RELEASE(*shader); // the context keeps it, and the cache holds a reference of its own
    return marked;
}

/// At a lighting draw that reads the map, once the refit's rows are made: the filter's shadow, with the character map
/// if it is made.
///
/// @param c  The immediate context, at the lighting draw.
/// @return True if the draw now reads the filter's shadow (wsmod_shadow_refit_bind gives it the cb1 for that).
static bool filter_lighting(ID3D11DeviceContext* c) {
    if (!wsmod_shadow_filter_ready()) {
        return false;
    }
    const WSModShadowFilterCharacters with = wsmod_shadow_characters_for_filter(g_map_size);
    ID3D11ShaderResourceView* depth = wsmod_shadow_refit_hardware_depth(c);
    const bool filtered = wsmod_shadow_filter_draw(c, depth, wsmod_shadow_refit_rows(), &with);
    WSMOD_RELEASE(depth);
    return filtered;
}

/// Before each of the game's draws on the immediate context: the diagnostics, then, into the map, our viewport, depth
/// bias and scissor (and whether the character map's redraw follows it); at a lighting draw that reads the map, the
/// refit's rows and the filter's shadow.
///
/// @param c  The immediate context.
/// @return nullptr: the game's pixel shader is kept.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* c) {
    wsmod_shadow_cost_draw_seen(c, g_into_map);
    wsmod_shadow_filter_draw_seen(c);
    // the diagnostic first: it logs what the game bound, not what the refit gives the draw
    wsmod_shadow_log_before_draw(c, g_into_map);
    if (g_into_map) {
        wsmod_shadow_map_pass_draw(c, g_map_size, wsmod_shadow_refit_zoom());
        wsmod_shadow_characters_map_draw(c);
        return nullptr;
    }
    wsmod_shadow_map_pass_end(c); // (the targets changed first, but in case)
    ID3D11PixelShader* shader = nullptr;
    if (!reads_shadow(c, &shader)) {
        wsmod_shadow_log_other_reader(c, shader, g_shadow_texture);
        return nullptr;
    }
    wsmod_shadow_log_lighting(c, shader, g_shadow_texture);
    wsmod_shadow_cost_lit();
    wsmod_shadow_characters_lit(c);
    if (wsmod_shadow_refit_lighting(c)) {
        const bool filtered = filter_lighting(c);
        wsmod_shadow_refit_bind(c, filtered);
    }
    return nullptr;
}

/// After a draw: a character's draw near the player drawn again into the character map; and the game's cb1 or t2 put
/// back, if before_draw changed them. (The map's viewport and rasterizer state stay for the whole shadow pass:
/// wsmod_shadow_map_pass_end.)
///
/// @param c  The immediate context.
static void after_draw(ID3D11DeviceContext* c) {
    wsmod_shadow_characters_after_draw(c, g_map_size);
    wsmod_shadow_filter_after_draw(c);
    wsmod_shadow_refit_after_draw(c);
}

// ---------------------------------------------------------------------------------------------------------------
// the game's blob shadow (see blob_shadow.h)

static unsigned char g_clear_texels[WSMOD_BLOB_SHADOW_SIZE * WSMOD_BLOB_SHADOW_SIZE * 4]; // all 0
static D3D11_SUBRESOURCE_DATA g_clear_levels[WSMOD_BLOB_SHADOW_MIPS];
static atomic_uint g_blobs_hidden;
static atomic_uint g_blob_lookalikes; // with debug_log_shadow: 128x128 textures that were not it, logged

/// Whether a format has four bytes a texel (the RGBA8 and BGRA8 kinds), as the blob shadow's does.
///
/// @param format  The texture's format.
/// @return True for those formats.
static bool four_bytes(const DXGI_FORMAT format) {
    return format == DXGI_FORMAT_R8G8B8A8_TYPELESS || format == DXGI_FORMAT_R8G8B8A8_UNORM ||
        format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || format == DXGI_FORMAT_B8G8R8A8_TYPELESS ||
        format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
}

/// When the game makes a texture: the shadow map is made map_size texels across; the blob shadow is made from clear
/// texels: all 0, as the corners of the game's own disc are, which never show. (White with alpha 0 drew the whole
/// square black: the game darkens more where the texture is brighter.) Our own textures never come here: they are made
/// with wsmod_d3d11_create_texture_2d, without the hook.
///
/// @param desc     The texture's description, which this may change (the map's size).
/// @param initial  The data it is made from; nullptr if none.
/// @return g_clear_levels for the blob shadow, else nullptr (the game's own data).
static const D3D11_SUBRESOURCE_DATA* texture_making(D3D11_TEXTURE2D_DESC* desc,
                                                    const D3D11_SUBRESOURCE_DATA* initial) {
    if (g_map_wanted && !initial && desc->Format == DXGI_FORMAT_R16_TYPELESS &&
        (desc->BindFlags & D3D11_BIND_DEPTH_STENCIL) && desc->Width == desc->Height && desc->Width >= MIN_MAP_SIZE &&
        desc->Width < g_map_wanted && desc->ArraySize == 1 && desc->MipLevels <= 1 && desc->SampleDesc.Count == 1) {
        if (atomic_exchange(&g_game_map_size, desc->Width) == 0) {
            wsmod_log("shadows: the game is making its shadow map, %ux%u; it is made %ux%u", desc->Width,
                      desc->Height, g_map_wanted, g_map_wanted);
        }
        desc->Width = g_map_wanted;
        desc->Height = g_map_wanted;
        return nullptr;
    }
    if (!initial || desc->Width != WSMOD_BLOB_SHADOW_SIZE || desc->Height != WSMOD_BLOB_SHADOW_SIZE ||
        desc->ArraySize != 1 || desc->MipLevels > WSMOD_BLOB_SHADOW_MIPS || !four_bytes(desc->Format)) {
        return nullptr;
    }
    if (!wsmod_blob_shadow_is(desc->Width, desc->Height, initial[0].pSysMem, initial[0].SysMemPitch)) {
        if (wsmod_shadow_log_on() && atomic_fetch_add(&g_blob_lookalikes, 1) < 8) {
            wsmod_log("shadows: a 128x128 texture (format %u, %u mip levels) that is not the blob shadow: hash 0x%08x",
                      (unsigned)desc->Format, desc->MipLevels,
                      initial[0].pSysMem && initial[0].SysMemPitch >= 512
                          ? wsmod_blob_shadow_hash(initial[0].pSysMem, 512, 128, initial[0].SysMemPitch)
                          : 0u);
        }
        return nullptr;
    }
    if (atomic_fetch_add(&g_blobs_hidden, 1) == 0) {
        wsmod_log("shadows: the game made its blob shadow texture (format %u); it is made clear, so characters keep "
                  "only their real shadow", (unsigned)desc->Format);
    }
    wsmod_blob_draws_set_clear(true);
    return g_clear_levels;
}

static const WSModShadowLogHooks LOG_HOOKS = {
        .game_map_state = wsmod_shadow_map_pass_game_state, .is_character = wsmod_shadow_characters_is_draw,
    };

/// When the game makes its device: kept, with its immediate context's ID3D11DeviceContext1, and passed to the filter;
/// the GPU timer made for debug_log_cost.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
static void device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_device = device; // the game keeps it for as long as it runs
    g_context1 = wsmod_d3d11_context1(immediate); // kept, as the immediate context is, for as long as the game runs
    g_constants = wsmod_d3d11_constants_create(device);
    if (!g_constants) {
        wsmod_log("shadows: could not make the shader that reads the game's constants; copying them directly");
    }
    wsmod_gpu_note_ghost(device, "shadows");
    wsmod_shadow_cost_device_made(device);
    wsmod_shadow_filter_device_made(device, g_context1, g_ambient);
    wsmod_shadow_log_device_made(device, g_context1, g_constants, &LOG_HOOKS);
    wsmod_shadow_characters_device_made(device, g_context1, g_constants);
    wsmod_shadow_refit_device_made(device, g_context1, g_constants);
    wsmod_shadow_map_pass_device_made(device);
}

/// When the game replaces its device: from then on it draws as without WSMod. It makes the blob's texture again, from
/// its own data, so the blobs are drawn again; and how far its shadows show is not known.
static void device_lost() {
    wsmod_blob_draws_set_clear(false);
    wsmod_scene_view_set_shadow_distance(0.0f);
    wsmod_scene_view_forget_shadow_map();
}

/// After the game's draws recorded on other threads were played back (parallel_draws): they wrote the targets bound
/// now, so the filtered shadow is no longer fresh if those include the depth or the G-buffer, as at a draw seen by
/// before_draw. Recorded draws into the map were given our state in before_recorded_draw; with the map bound, the
/// filter's shadow and the shadow pass's timing are left as they are.
///
/// @param c  The immediate context.
static void after_played_back(ID3D11DeviceContext* c) {
    wsmod_shadow_cost_draw_seen(c, g_into_map);
    wsmod_shadow_filter_draw_seen(c);
}

/// The state of one recording of the game's draws on another thread (parallel_draws): when they go into the map,
/// the map pass as on the immediate context, started from it.
typedef struct {
    WSModShadowMapPass* pass; // the map pass as on the immediate context, started from it
    WSModShadowCharactersRecording* characters; // the character map's part; nullptr: none drawn into it
} MapRecording;

/// While debug_log_shadow is on, every draw of a shadow pass is read on the immediate context; and a pass whose
/// characters' places are being copied is drawn there too (the copies are made in its order). Then none is recorded.
///
/// @param immediate  Unused.
/// @return False while debug_log_shadow is on, or while the map pass's characters' places are being copied.
static bool recording_allowed([[maybe_unused]] ID3D11DeviceContext* immediate) {
    return !wsmod_shadow_log_on() && !(g_into_map && wsmod_shadow_characters_capturing());
}

/// For a recording of draws into the map: the map pass so far (the deferred context starts with what is bound), and
/// the character map's part. With debug_log_recorded, also logs the recordings' counts every 10 seconds.
///
/// @param immediate  Unused.
/// @param deferred   The deferred context the recording is on (its ID3D11DeviceContext1 is kept).
/// @return The recording's MapRecording, or nullptr when the draws are not into the map (or it could not be made).
static void* recording_begin([[maybe_unused]] ID3D11DeviceContext* immediate, ID3D11DeviceContext* deferred) {
    WSModShadowMapPass* pass = wsmod_shadow_map_pass_recording_begin(g_into_map);
    if (!pass) {
        return nullptr; // not into the map; or its draws keep the game's state, as without the refit, for a frame
    }
    MapRecording* recording = calloc(1, sizeof *recording);
    if (!recording) {
        wsmod_shadow_map_pass_recording_end(pass);
        return nullptr;
    }
    recording->pass = pass;
    recording->characters = wsmod_shadow_characters_recording_begin(deferred, g_map_size);
    return recording;
}

/// A recording's draws are given what the immediate context's would be: nothing to put back (its command list leaves
/// the deferred context, and the immediate context's state is kept when it is played back). Ends its map pass and the
/// character map's part, and frees it.
///
/// @param immediate  Unused.
/// @param session    What recording_begin returned. May be nullptr.
static void recording_end([[maybe_unused]] ID3D11DeviceContext* immediate, void* session) {
    MapRecording* recording = session;
    if (!recording) {
        return;
    }
    wsmod_shadow_map_pass_recording_end(recording->pass);
    wsmod_shadow_characters_recording_end(recording->characters);
    free(recording);
}

/// Before a recorded draw into the map: our viewport, rasterizer state and scissor, as at a draw on the immediate
/// context; and whether it is a character's near the player, to be drawn into the character map after it.
///
/// @param c        The deferred context.
/// @param session  The recording's MapRecording; nullptr (not into the map): nothing is done.
/// @param draw     The draw's call and arguments.
/// @return nullptr: the game's pixel shader is kept.
static ID3D11PixelShader* before_recorded_draw(ID3D11DeviceContext* c, void* session, const WSModD3D11Draw* draw) {
    MapRecording* recording = session;
    if (!recording) {
        return nullptr;
    }
    wsmod_shadow_map_pass_recorded_draw(recording->pass, c, g_map_size, wsmod_shadow_refit_zoom());
    wsmod_shadow_characters_recorded_draw(recording->characters, c, draw);
    return nullptr;
}

/// After a recorded character's draw near the player: the same draw into the character map, as on the immediate
/// context.
///
/// @param c        The deferred context.
/// @param session  The recording's MapRecording. May be nullptr.
/// @param draw     The draw's call and arguments.
static void after_recorded_draw(ID3D11DeviceContext* c, void* session, const WSModD3D11Draw* draw) {
    MapRecording* recording = session;
    if (recording) {
        wsmod_shadow_characters_after_recorded_draw(recording->characters, c, draw);
    }
}

/// At the end of each frame (before Present): the filter's shadow and copy are worked out again for the next frame, and
/// the frame's timing ends.
///
/// @param swap_chain  Unused.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    wsmod_shadow_filter_frame_end();
    wsmod_shadow_cost_frame_end();
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .device_lost = device_lost, .pixel_shader_made = pixel_shader_made,
        .vertex_shader_made = vertex_shader_made, .texture_making = texture_making,
        .before_draw = before_draw,
        .after_draw = after_draw, .before_set_targets = before_set_targets, .after_played_back = after_played_back,
        .recording_allowed = recording_allowed, .recording_begin = recording_begin, .recording_end = recording_end,
        .before_recorded_draw = before_recorded_draw, .after_recorded_draw = after_recorded_draw,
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
    const bool log_shadow = options.debug_log_shadow;
    const bool log_cost = options.debug_log_cost;
    const uint32_t darkness_percent = options.shadow_darkness_percent;
    const uint32_t map_size = options.map_size;
    if (options.debug_log_recorded) {
        wsmod_shadow_map_pass_log_recorded();
    }
    g_ambient = (float)darkness_percent / 100.0f;
    if (darkness_percent > 0) {
        wsmod_shadow_characters_enable();
    }
    if (options.map_size_ignored) {
        wsmod_log("shadows: map_size %u is not 0, 4096, 8192 or 16384; the game's size is kept",
                  options.map_size_ignored);
    }
    g_map_wanted = map_size;
    if (log_shadow) {
        wsmod_shadow_log_enable();
    }
    for (UINT level = 0; level < WSMOD_BLOB_SHADOW_MIPS; level++) {
        const D3D11_SUBRESOURCE_DATA clear_level = {
                .pSysMem = g_clear_texels, .SysMemPitch = (WSMOD_BLOB_SHADOW_SIZE >> level) * 4,
            };
        g_clear_levels[level] = clear_level;
    }
    if (!wsmod_d3d11_listen("shadows", &LISTENER)) {
        return;
    }
    wsmod_blob_draws_install();
    wsmod_shadow_reuse_install(log_cost);
    (void)wsmod_file_switch_init(&g_far_shadows_switch, "wsmod\\skip_far_shadows_off", 1000);
    if (log_cost) {
        wsmod_shadow_cost_enable(wsmod_shadow_characters_on());
        wsmod_d3d11_log_cost();
    }
    char map[48] = "the game's map";
    if (map_size) {
        snprintf(map, sizeof map, "a map of %ux%u", map_size, map_size);
    }
    wsmod_log("shadows: %s, shadows %u%% dark%s%s", map, darkness_percent, log_shadow ? ", debug_log_shadow" : "",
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
