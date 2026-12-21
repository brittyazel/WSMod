// shadows - the game's sun shadows
//
// The game has one sun shadow map, 4096x4096 R16 depth at the highest setting, rendered before the lighting each
// frame and read only by the LightSunSkyPS variants that declare a comparison sampler (t9, s9): shadow uvz =
// cb1[11..13] . the view-space position; 3x3 sample_c_lz taps at the uv offsets in cb1[14].x/.y/.z (each pair of
// them), averaged; the shadow fades out as (|position|^2 * cb1[14].w)^2 nears 1; then cb1[8].w lifts it (shadow +
// cb1[8].w * (1 - shadow)). Every shadowed variant reads them the same way. In game the map spans about 218 m of ground
// while the shadow fades out by 45 m, so most of its texels are never read: the refit (below) fits the map to the
// ground the shadows reach.
//
// What this file does, in the order of its sections:
//   - the refit: each draw into the map gets a viewport zoomed around the camera's place in the map and a depth bias
//     divided by the zoom (map_draw, on the immediate context or a recording's deferred one), and each lighting draw
//     that reads the map gets a copy of its cb1 with the map rows changed to match (make_rows, refit_cs);
//   - our filter (shadow_filter): at the shadowed lighting draws that cover the screen, filter_ps works the shadow out
//     and compose_ps puts it into a copy of the G-buffer texture the draw reads instead of the game's own lookup;
//   - the character map (shadow_characters): the characters near the player drawn again into a map of their own, so
//     their shadows also darken the sky's light under a canopy;
//   - the blob shadow under each character, made from clear texels as the game makes its texture;
//   - with map_size, the game's map made larger, and with parallel_draws, the same done to recorded draws.
//
// The diagnostic, debug_log_shadow, is shadow_log; the GPU time, debug_log_cost, shadow_cost.
//
// The map is recognised when the game binds it as a depth target: an R16 depth texture, square, 1024 or larger.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadows.h"

#include "blob_shadow.h"
#include "options.h"
#include "shader_scan.h"
#include "shadow_characters.h"
#include "shadow_cost.h"
#include "shadow_filter.h"
#include "shadow_log.h"
#include "shadow_zoom.h"
#include "shadows_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/compute_state.h"
#include "../../platform/d3d11/constants.h"
#include "../../platform/d3d11/gpu_vendor.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/d3d11/readback.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/log.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SHADOW_ROWS 15 // cb1[0..14]; the rows buffer is SHADOW_ROWS * 16 bytes, a multiple of 16
#define MIN_MAP_SIZE 1024
// fixed: chosen in game (2026-12), no longer settings
// how far shadows reach: as far as the game's map's area allows (about 50-70 m), further than the game's 45
// (shadow_zoom cuts it there)
#define SHADOW_DISTANCE_M 100.0f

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

/// What the draws into the map are given instead of the game's, set once for the whole shadow pass: Direct3D keeps
/// state between draws, so each draw only checks whether the game has set its own since (swapping and putting back
/// around every one of its ~580 draws cost a dozen calls each). When the pass ends, the game's own state goes back,
/// exactly as it had it: its engine may skip setting what it thinks is still set. g_map_pass is the immediate
/// context's; each recording of the pass on another thread (parallel_draws) has its own, started from it.
typedef struct {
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
} MapPass;

static MapPass g_map_pass;

// with debug_log_recorded: how the map's draws recorded on other threads (parallel_draws) are given ours
static bool g_log_recorded;
static atomic_ullong g_rec_into_map; ///< Recordings begun while the map pass was on,
static atomic_ullong g_rec_sessions; ///< of them given a map pass of their own,
static atomic_ullong g_rec_draws; ///< and the draws they were given ours for.
static atomic_bool g_rec_sample_due; ///< Log the next recorded draw into the map in detail,
static atomic_bool g_imm_sample_due; ///< and the next one on the immediate context.
static ULONGLONG g_rec_next_log;

// ---------------------------------------------------------------------------------------------------------------
// reading constants back

/// Copies `bytes` of the constant buffer in a slot, from its row `row` (counted from the binding's first constant),
/// into a buffer at `at`; no more than the binding holds. Through d3d11/constants, which reads it as the game's shaders
/// do (a copy of the buffer itself took another version of it with NVIDIA's "Threaded optimization").
///
/// @param c          The immediate context.
/// @param vertex     True for the vertex shader's slot, false for the pixel shader's.
/// @param slot       The constant-buffer slot.
/// @param row        The first row copied, counted from the binding's first constant.
/// @param staging    The buffer copied into.
/// @param at         Where in `staging` the copy goes, in bytes.
/// @param bytes      The most bytes copied.
/// @param first_out  Receives the binding's first constant (0 without an offset). May be nullptr.
/// @return The bytes copied, 0 if nothing is bound.
static UINT copy_constants(ID3D11DeviceContext* c, const bool vertex, const UINT slot, const UINT row,
                           ID3D11Buffer* staging, const UINT at, const UINT bytes, UINT* first_out) {
    return wsmod_d3d11_constants_copy(g_constants, c, g_context1,
                                      vertex ? WSMOD_D3D11_CONSTANTS_VERTEX : WSMOD_D3D11_CONSTANTS_PIXEL, slot, row,
                                      staging, at, bytes, first_out);
}

// ---------------------------------------------------------------------------------------------------------------
// the refit
//
// The game spreads its map over about 218 m of ground while its shadows fade out by 45 m, so most texels are never
// read. While the game renders the map, its viewport is made `scale` times larger and placed so that the ground within
// reach of the camera fills the texture; at each lighting draw that reads the map, a compute pass (shadows.hlsl)
// copies the lighting's cb1 with its two map rows changed to match, and that draw gets the copy. The game's shaders,
// draws and constants are otherwise its own.
//
// Where the camera is in the map, and how many uv a metre is, come from the lighting's cb1 rows 11, 12 and 14 of a
// few frames before, read back each frame; the zoom is fixed ("latched") when the game binds the map to render it,
// and the lighting after that uses the same zoom, so the map and its lookup always agree.

#define READBACK_SLOTS 3 // frames of cb1 rows in flight
#define PROBE_POINTS 49 // probe_cs's PROBE_SIDE squared
#define READBACK_BYTES (4 * 16 + PROBE_POINTS * 4) // cb1 rows 11-14, then the probe's distances
#define REFIT_LOG_MS 10000

static struct {
    bool made;
    bool broken; // making something failed: no refit from then on
    ID3D11ComputeShader* shader;
    ID3D11Buffer* zoom; // Zoom, as a constant buffer
    ID3D11Buffer* raw; // what the compute pass writes
    ID3D11UnorderedAccessView* raw_view;
    ID3D11Buffer* rows; // the constant buffer the lighting draws get: the copy of raw
    ID3D11Buffer* unshadowed_raw; // the same with the game's own lookup left out (for the filter's draws)
    ID3D11UnorderedAccessView* unshadowed_view;
    ID3D11Buffer* unshadowed; // the constant buffer the filter's draws get: the copy of unshadowed_raw
    ID3D11Buffer* identity; // a Zoom that changes nothing, for the filter without the refit's zoom
    ID3D11ComputeShader* probe; // measures how far the camera is from what it looks at
    ID3D11Buffer* probe_raw; // its distances
    ID3D11UnorderedAccessView* probe_view;
    WSModD3D11Readback* readback; // cb1 rows 11-14 and the probe's distances, for the CPU
    bool readback_probed[READBACK_SLOTS]; // the slot's copy has the probe's distances too
} g_refit_res;

static float g_rows[4][4]; // cb1 rows 11-14 of the latest frame read back
static bool g_have_rows;
static float g_camera_m; // how far the camera is from what it looks at, from the latest probe read back; 0: unknown
#define LOGGED_BIASES 6
static int g_logged_bias[LOGGED_BIASES][2]; // the pairs of the game's depth bias and ours seen since the last log
static unsigned g_logged_biases;
static float g_reach_m; // the reach the zoom was last made for, followed toward the one wanted
static WSModShadowZoom g_zoom; // fixed when the game binds the map to render it
static bool g_zoom_on;
static bool g_lit_since_latch = true; // a lighting draw read the map since the zoom was fixed
static ULONGLONG g_refit_log_next;

// what before_draw changed for the draw, for after_draw to put back
static bool g_rows_swapped;
static WSModD3D11ConstantBinding g_saved_rows; // the game's cb1, its buffer with a reference

/// Gives back what make_refit_objects made before one of its steps failed.
static void release_refit_objects() {
    WSMOD_RELEASE(g_refit_res.shader);
    WSMOD_RELEASE(g_refit_res.zoom);
    WSMOD_RELEASE(g_refit_res.raw_view);
    WSMOD_RELEASE(g_refit_res.raw);
    WSMOD_RELEASE(g_refit_res.rows);
    WSMOD_RELEASE(g_refit_res.unshadowed_view);
    WSMOD_RELEASE(g_refit_res.unshadowed_raw);
    WSMOD_RELEASE(g_refit_res.unshadowed);
    WSMOD_RELEASE(g_refit_res.identity);
    WSMOD_RELEASE(g_refit_res.probe);
    WSMOD_RELEASE(g_refit_res.probe_view);
    WSMOD_RELEASE(g_refit_res.probe_raw);
    g_refit_res.shader = nullptr;
    g_refit_res.zoom = nullptr;
    g_refit_res.raw_view = nullptr;
    g_refit_res.raw = nullptr;
    g_refit_res.rows = nullptr;
    g_refit_res.unshadowed_view = nullptr;
    g_refit_res.unshadowed_raw = nullptr;
    g_refit_res.unshadowed = nullptr;
    g_refit_res.identity = nullptr;
    g_refit_res.probe = nullptr;
    g_refit_res.probe_view = nullptr;
    g_refit_res.probe_raw = nullptr;
    wsmod_d3d11_readback_destroy(g_refit_res.readback);
    g_refit_res.readback = nullptr;
}

/// Makes the refit's and the probe's compute shaders, their buffers and the readback slots, once. On failure (or below
/// feature level 11_0) the refit and the filter turn themselves off.
///
/// @return False if they could not be made, now or before.
static bool make_refit_objects() {
    if (g_refit_res.made) {
        return !g_refit_res.broken;
    }
    g_refit_res.made = true;
    if (ID3D11Device_GetFeatureLevel(g_device) < D3D_FEATURE_LEVEL_11_0) {
        wsmod_log("shadows: the device is below feature level 11_0 (no compute shaders); no refit");
        g_refit_res.broken = true;
        return false;
    }
    const D3D11_BUFFER_DESC zoom = {
            .ByteWidth = sizeof(WSModShadowZoom), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    const D3D11_BUFFER_DESC raw = {
            .ByteWidth = SHADOW_ROWS * 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
            .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,
        };
    const D3D11_UNORDERED_ACCESS_VIEW_DESC raw_view = {
            .Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
            .Buffer = {.FirstElement = 0, .NumElements = SHADOW_ROWS * 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW},
        };
    const D3D11_BUFFER_DESC rows = {
            .ByteWidth = SHADOW_ROWS * 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    const D3D11_BUFFER_DESC probe_raw = {
            .ByteWidth = PROBE_POINTS * 4, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
            .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,
        };
    const D3D11_UNORDERED_ACCESS_VIEW_DESC probe_view = {
            .Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
            .Buffer = {.FirstElement = 0, .NumElements = PROBE_POINTS, .Flags = D3D11_BUFFER_UAV_FLAG_RAW},
        };
    static const WSModShadowZoom identity = {.scale = 1.0f};
    const D3D11_SUBRESOURCE_DATA identity_data = {.pSysMem = &identity};
    bool made = SUCCEEDED(ID3D11Device_CreateComputeShader(g_device, shadows_refit_cs, sizeof shadows_refit_cs,
            nullptr, &g_refit_res.shader)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &zoom, nullptr, &g_refit_res.zoom)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &raw, nullptr, &g_refit_res.raw)) &&
        SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(g_device, (ID3D11Resource*)g_refit_res.raw, &raw_view,
            &g_refit_res.raw_view)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &rows, nullptr, &g_refit_res.rows)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &raw, nullptr, &g_refit_res.unshadowed_raw)) &&
        SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(g_device, (ID3D11Resource*)g_refit_res.unshadowed_raw,
            &raw_view, &g_refit_res.unshadowed_view)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &rows, nullptr, &g_refit_res.unshadowed)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &zoom, &identity_data, &g_refit_res.identity)) &&
        SUCCEEDED(ID3D11Device_CreateComputeShader(g_device, shadows_probe_cs, sizeof shadows_probe_cs, nullptr,
            &g_refit_res.probe)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &probe_raw, nullptr, &g_refit_res.probe_raw)) &&
        SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(g_device, (ID3D11Resource*)g_refit_res.probe_raw,
            &probe_view, &g_refit_res.probe_view));
    if (made) {
        g_refit_res.readback = wsmod_d3d11_readback_create_buffers(g_device, READBACK_BYTES, READBACK_SLOTS);
        made = g_refit_res.readback != nullptr;
    }
    if (!made) {
        wsmod_log("shadows: could not make the refit's shader or buffers; no refit and no filter");
        g_refit_res.broken = true;
        release_refit_objects();
    }
    return made;
}

/// The compute stage's slots the refit and probe passes bind their own objects in: b0-b1, t0 and u0-u1.
static const WSModD3D11ComputeSlots COMPUTE_SLOTS = {.constants = 2, .textures = 1, .views = 2};

/// Binds the lighting draw's pixel-shader constant buffer `slot` (with its offsets) to the compute stage's b0.
///
/// @param c     The immediate context.
/// @param slot  The pixel-shader slot.
/// @return False if nothing is bound there.
static bool bind_pixel_constants(ID3D11DeviceContext* c, const UINT slot) {
    WSModD3D11ConstantBinding game;
    wsmod_d3d11_constants_get(c, g_context1, WSMOD_D3D11_CONSTANTS_PIXEL, slot, &game);
    if (!game.buffer) {
        return false;
    }
    wsmod_d3d11_constants_set(c, g_context1, WSMOD_D3D11_CONSTANTS_COMPUTE, 0, &game);
    ID3D11Buffer_Release(game.buffer);
    return true;
}

/// The lighting draw's t3, if it is the hardware depth (the variants that read it there): a single-sample texture made
/// to be a depth target.
///
/// @param c  The immediate context.
/// @return Its view, with a reference; nullptr if t3 is empty or something else.
static ID3D11ShaderResourceView* hardware_depth(ID3D11DeviceContext* c) {
    ID3D11ShaderResourceView* depth = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(c, 3, 1, &depth);
    if (!depth) {
        return nullptr;
    }
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)depth, &desc);
    const bool is_depth = texture && (desc.BindFlags & D3D11_BIND_DEPTH_STENCIL) != 0 && desc.SampleDesc.Count == 1;
    WSMOD_RELEASE(texture);
    if (!is_depth) {
        ID3D11ShaderResourceView_Release(depth);
        return nullptr;
    }
    return depth;
}

/// Runs probe_cs on the lighting draw's depth (t3) and camera constants (cb0), which measures how far the camera is
/// from the scene around the middle of the screen, and copies the distances into `staging` after the rows. The compute
/// stage's state is put back.
///
/// @param c        The immediate context, at the lighting draw.
/// @param staging  The readback slot's buffer: the distances go after its 4 rows.
/// @return False if nothing was measured (no hardware depth, or no cb0).
static bool probe_camera(ID3D11DeviceContext* c, ID3D11Buffer* staging) {
    ID3D11ShaderResourceView* depth = hardware_depth(c);
    if (!depth) {
        return false;
    }
    WSModD3D11ComputeState saved;
    wsmod_d3d11_compute_state_save(c, g_context1, &COMPUTE_SLOTS, &saved);
    const bool bound = bind_pixel_constants(c, 0);
    if (bound) {
        ID3D11DeviceContext_CSSetShader(c, g_refit_res.probe, nullptr, 0);
        ID3D11DeviceContext_CSSetShaderResources(c, 0, 1, &depth);
        ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 1, &g_refit_res.probe_view, nullptr);
        ID3D11DeviceContext_Dispatch(c, 1, 1, 1);
    }
    wsmod_d3d11_compute_state_restore(c, g_context1, &saved);
    ID3D11ShaderResourceView_Release(depth);
    if (bound) {
        ID3D11DeviceContext_CopySubresourceRegion(c, (ID3D11Resource*)staging, 0, 4 * 16, 0, 0,
                                                  (ID3D11Resource*)g_refit_res.probe_raw, 0, nullptr);
    }
    return bound;
}

/// At the first lighting draw that reads the map after the zoom was fixed: copies its cb1 rows 11-14 for the CPU into
/// the next readback slot, and measures how far the camera is from what it looks at. Skipped while the slot is still on
/// its way.
///
/// @param c  The immediate context, at the lighting draw.
static void readback_rows(ID3D11DeviceContext* c) {
    const int slot = wsmod_d3d11_readback_begin(g_refit_res.readback);
    if (slot == WSMOD_D3D11_READBACK_NONE) {
        return; // the GPU is more than READBACK_SLOTS frames behind: skip a frame
    }
    ID3D11Buffer* staging = wsmod_d3d11_readback_buffer(g_refit_res.readback, slot);
    if (copy_constants(c, false, 1, 11, staging, 0, 4 * 16, nullptr) == 4 * 16) {
        g_refit_res.readback_probed[slot] = probe_camera(c, staging);
        wsmod_d3d11_readback_end(g_refit_res.readback, c, slot);
    }
}

/// Takes every copy that has reached the CPU, oldest first, without waiting: the newest is left in g_rows (and its
/// distance in g_camera_m, when probed).
///
/// @param c  The immediate context.
static void collect_rows(ID3D11DeviceContext* c) {
    for (unsigned n = 0; n < READBACK_SLOTS; n++) {
        D3D11_MAPPED_SUBRESOURCE mapped;
        const int slot = wsmod_d3d11_readback_map(g_refit_res.readback, c, &mapped); // oldest first
        if (slot == WSMOD_D3D11_READBACK_NONE) {
            return; // none on its way, or the oldest (and so the later ones) not there yet
        }
        memcpy(g_rows, mapped.pData, sizeof g_rows);
        if (g_refit_res.readback_probed[slot]) {
            float distances[PROBE_POINTS];
            memcpy(distances, (const BYTE*)mapped.pData + 4 * 16, sizeof distances);
            g_camera_m = wsmod_shadow_zoom_nearest(distances, PROBE_POINTS);
        }
        wsmod_d3d11_readback_unmap(g_refit_res.readback, c, slot);
        g_have_rows = true;
    }
}

/// The map's size as the game asked for it (it may have been made larger).
///
/// @return Its width in texels: what the game asked for, or g_map_size when it was not made larger.
static UINT game_map_size() {
    const UINT asked = atomic_load_explicit(&g_game_map_size, memory_order_relaxed);
    return asked && asked < g_map_size ? asked : g_map_size;
}

/// When the game binds the map to render it, the first time since its lighting last read it: fixes the zoom for this
/// rendering of the map and the lighting that reads it, from the rows read back.
///
/// @param c  The immediate context (the readback is mapped and the Zoom buffer updated on it).
static void latch_zoom(ID3D11DeviceContext* c) {
    if (!g_lit_since_latch || !make_refit_objects()) {
        return;
    }
    g_lit_since_latch = false;
    collect_rows(c);
    g_zoom_on = false;
    if (!g_have_rows) {
        return;
    }
    float reach = 0;
    float game_reach = 0;
    // further than the setting when the camera is zoomed out, so the character keeps its shadow
    g_reach_m = wsmod_shadow_zoom_reach(SHADOW_DISTANCE_M, g_camera_m, g_reach_m);
    const float max_scale = g_map_size ? WSMOD_SHADOW_MAX_VIEWPORT / (float)g_map_size : 1.0f;
    if (!wsmod_shadow_zoom_make(g_rows, g_reach_m, max_scale, &g_zoom, &reach, &game_reach)) {
        return; // nothing to change, or nothing usable read back
    }
    const float ground_m = fmaxf(wsmod_shadow_zoom_ground_span(g_rows[0], g_rows[2]),
                                 wsmod_shadow_zoom_ground_span(g_rows[1], g_rows[2]));
    ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource*)g_refit_res.zoom, 0, nullptr, &g_zoom, 0, 0);
    g_zoom_on = true;
    const ULONGLONG now = GetTickCount64();
    if (wsmod_shadow_log_on() && now >= g_refit_log_next) {
        g_refit_log_next = now + REFIT_LOG_MS;
        char biases[LOGGED_BIASES * 24 + 8] = "";
        for (unsigned i = 0; i < g_logged_biases; i++) {
            const size_t used = strlen(biases);
            snprintf(biases + used, sizeof biases - used, "%s %d to %d", i ? "," : "", g_logged_bias[i][0],
                     g_logged_bias[i][1]);
        }
        if (!g_logged_biases) {
            snprintf(biases, sizeof biases, " none seen");
        }
        wsmod_log("shadows: refit x%.2f around the camera at %.3f, %.3f of the map; shadows reach %.1f m (the game: "
                  "%.1f m; the camera is %.1f m from what it looks at); %.1f cm of ground a texel instead of %.1f; depth bias "
                  "(the game's to ours)%s",
                  (double)g_zoom.scale, (double)g_rows[0][3], (double)g_rows[1][3], (double)reach,
                  (double)game_reach, (double)g_camera_m,
                  (double)(100.0f * ground_m / ((float)g_map_size * g_zoom.scale)),
                  (double)(100.0f * ground_m / (float)game_map_size()), biases);
        g_logged_biases = 0;
    }
}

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
/// @return False if nothing changes (the map's size not known, or neither enlarged nor zoomed).
static bool map_viewport(const D3D11_VIEWPORT* game, D3D11_VIEWPORT* ours, float* texel_factor) {
    *texel_factor = 1.0f;
    if (!g_map_size || !(game->Width > 0)) {
        return false;
    }
    // how many times larger the map is than the game draws it (2 when map_size doubled it; 1 if the game sized its
    // viewport from the map itself)
    float enlarged = roundf((float)g_map_size / game->Width);
    enlarged = enlarged >= 2 ? enlarged : 1.0f;
    const bool zoom = g_zoom_on;
    if (!zoom && enlarged == 1) {
        return false;
    }
    const WSModShadowViewport filled = {
            .x = game->TopLeftX * enlarged, .y = game->TopLeftY * enlarged,
            .width = game->Width * enlarged, .height = game->Height * enlarged,
        };
    const WSModShadowViewport zoomed = zoom ? wsmod_shadow_zoom_viewport(&g_zoom, (float)g_map_size, filled) : filled;
    *ours = *game;
    ours->TopLeftX = zoomed.x;
    ours->TopLeftY = zoomed.y;
    ours->Width = zoomed.width;
    ours->Height = zoomed.height;
    *texel_factor = enlarged * (zoom ? g_zoom.scale : 1.0f);
    return true;
}

/// For the game's rasterizer state: the same with the depth bias as much smaller as our texels are, bound for the pass;
/// or, if nothing changes, the game's left bound. Notes whether the state clips to a scissor rectangle, which map_draw
/// then makes the whole of our map.
///
/// @param c     The context the draw is on.
/// @param game  The state bound now, with a reference, which this takes; nullptr for the default state.
/// @param pass  The context's map pass (its texel_factor sets the bias).
static void map_raster(ID3D11DeviceContext* c, ID3D11RasterizerState* game, MapPass* pass) {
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
/// @param c     The context the draw is on.
/// @param pass  The context's map pass, which keeps the game's rectangles to put back.
static void map_scissor(ID3D11DeviceContext* c, MapPass* pass) {
    D3D11_RECT rects[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DeviceContext_RSGetScissorRects(c, &count, rects);
    const D3D11_RECT whole = {.right = (LONG)g_map_size, .bottom = (LONG)g_map_size};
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
/// @param c     The context the draw is on: the immediate one, or a deferred one it is recorded on.
/// @param pass  The context's map pass: g_map_pass, or the recording's.
static void map_draw(ID3D11DeviceContext* c, MapPass* pass) {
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
        if (map_viewport(&viewports[0], &ours, &pass->texel_factor)) {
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
        map_scissor(c, pass);
    }
    pass->active = true;
}

/// map_draw, and with debug_log_recorded when a sample is due: the context's viewport and the pass before it, and the
/// viewport, rasterizer state and scissor bound after it, logged.
///
/// @param c      The context the draw is on.
/// @param pass   The context's map pass.
/// @param due    This kind of draw's sample flag (set by recorded_log), cleared when the sample is taken.
/// @param where  Which kind of draw it is, for the log.
static void map_draw_logged(ID3D11DeviceContext* c, MapPass* pass, atomic_bool* due, const char* where) {
    if (!g_log_recorded || !atomic_exchange_explicit(due, false, memory_order_relaxed)) {
        map_draw(c, pass);
        return;
    }
    D3D11_VIEWPORT before[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT before_count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DeviceContext_RSGetViewports(c, &before_count, before);
    const bool was_active = pass->active;
    const bool was_swapped = pass->viewport_swapped;
    const D3D11_VIEWPORT was_bound = pass->bound_viewport;
    map_draw(c, pass);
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

/// When the shadow pass ends: the game's own state back, exactly as it had it.
///
/// @param c  The immediate context.
static void end_map_pass(ID3D11DeviceContext* c) {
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

/// At a lighting draw that reads the map: makes the copies of its cb1 with the map rows changed to match the zoom (none
/// changed when the zoom is off): g_refit_res.rows with the game's own lookup, g_refit_res.unshadowed without.
///
/// @param c  The immediate context, at the lighting draw.
/// @return False if the draw has no cb1.
static bool make_rows(ID3D11DeviceContext* c) {
    WSModD3D11ConstantBinding game;
    wsmod_d3d11_constants_get(c, g_context1, WSMOD_D3D11_CONSTANTS_PIXEL, 1, &game);
    if (!game.buffer) {
        return false;
    }
    // the compute pass, with the compute stage's state put back after it
    WSModD3D11ComputeState saved;
    wsmod_d3d11_compute_state_save(c, g_context1, &COMPUTE_SLOTS, &saved);
    ID3D11DeviceContext_CSSetShader(c, g_refit_res.shader, nullptr, 0);
    wsmod_d3d11_constants_set(c, g_context1, WSMOD_D3D11_CONSTANTS_COMPUTE, 0, &game);
    ID3D11DeviceContext_CSSetConstantBuffers(c, 1, 1, g_zoom_on ? &g_refit_res.zoom : &g_refit_res.identity);
    ID3D11UnorderedAccessView* const views[2] = {g_refit_res.raw_view, g_refit_res.unshadowed_view};
    ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 2, views, nullptr);
    ID3D11DeviceContext_Dispatch(c, 1, 1, 1);
    wsmod_d3d11_compute_state_restore(c, g_context1, &saved);
    ID3D11Buffer_Release(game.buffer);

    ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g_refit_res.rows, (ID3D11Resource*)g_refit_res.raw);
    ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g_refit_res.unshadowed,
                                     (ID3D11Resource*)g_refit_res.unshadowed_raw);
    return true;
}

/// Gives the lighting draw `rows` as its cb1, keeping the game's for after_draw.
///
/// @param c     The immediate context.
/// @param rows  The copy to bind: g_refit_res.rows or g_refit_res.unshadowed.
static void bind_rows(ID3D11DeviceContext* c, ID3D11Buffer* rows) {
    wsmod_d3d11_constants_get(c, g_context1, WSMOD_D3D11_CONSTANTS_PIXEL, 1, &g_saved_rows); // kept until after_draw
    ID3D11DeviceContext_PSSetConstantBuffers(c, 1, 1, &rows);
    g_rows_swapped = true;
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
    end_map_pass(c); // whatever the game binds now, its own state goes back first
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
        latch_zoom(c);
        const WSModShadowCharactersPlace place = { // after latch_zoom: the window is placed in the zoomed map
                .rows = g_have_rows ? g_rows : nullptr, .camera_m = g_camera_m, .zoom = g_zoom_on ? &g_zoom : nullptr,
                .map_size = g_map_size,
            };
        wsmod_shadow_characters_map_bound(c, &place);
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
/// @return True if the draw now reads the filter's shadow: it must get g_refit_res.unshadowed as its cb1.
static bool filter_lighting(ID3D11DeviceContext* c) {
    if (!wsmod_shadow_filter_ready()) {
        return false;
    }
    const WSModShadowFilterCharacters with = wsmod_shadow_characters_for_filter(g_map_size);
    ID3D11ShaderResourceView* depth = hardware_depth(c);
    const bool filtered = wsmod_shadow_filter_draw(c, depth, g_refit_res.rows, &with);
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
        map_draw_logged(c, &g_map_pass, &g_imm_sample_due, "main thread");
        wsmod_shadow_characters_map_draw(c);
        return nullptr;
    }
    end_map_pass(c); // (the targets changed first, but in case)
    ID3D11PixelShader* shader = nullptr;
    if (!reads_shadow(c, &shader)) {
        wsmod_shadow_log_other_reader(c, shader, g_shadow_texture);
        return nullptr;
    }
    wsmod_shadow_log_lighting(c, shader, g_shadow_texture);
    wsmod_shadow_cost_lit();
    wsmod_shadow_characters_lit(c);
    (void)make_refit_objects(); // the refit makes them when the map is first rendered; the filter needs them too
    if (!g_refit_res.broken && g_refit_res.made) {
        if (!g_lit_since_latch) {
            g_lit_since_latch = true;
            readback_rows(c);
        }
        if (make_rows(c)) {
            const bool filtered = filter_lighting(c);
            if (filtered || g_zoom_on) {
                bind_rows(c, filtered ? g_refit_res.unshadowed : g_refit_res.rows);
            }
        }
    }
    else {
        g_lit_since_latch = true; // lets the first rendering of the map make the objects
    }
    return nullptr;
}

/// After a draw: a character's draw near the player drawn again into the character map; and the game's cb1 or t2 put
/// back, if before_draw changed them. (The map's viewport and rasterizer state stay for the whole shadow pass:
/// end_map_pass.)
///
/// @param c  The immediate context.
static void after_draw(ID3D11DeviceContext* c) {
    wsmod_shadow_characters_after_draw(c, g_map_size);
    wsmod_shadow_filter_after_draw(c);
    if (g_rows_swapped) {
        wsmod_d3d11_constants_set(c, g_context1, WSMOD_D3D11_CONSTANTS_PIXEL, 1, &g_saved_rows);
        WSMOD_RELEASE_CLEAR(g_saved_rows.buffer);
        g_rows_swapped = false;
    }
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
    return g_clear_levels;
}

/// debug_log_shadow's WSModShadowLogGameMapState: the game's own rasterizer state and first viewport, from g_map_pass
/// when ours are bound in their place.
///
/// @param c            The immediate context, before a draw into the map.
/// @param raster       Receives the game's rasterizer state's description, when it has one.
/// @param have_raster  Receives whether it has one.
/// @param viewport     Receives the game's first viewport.
static void game_map_state(ID3D11DeviceContext* c, D3D11_RASTERIZER_DESC* raster, bool* have_raster,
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

static const WSModShadowLogHooks LOG_HOOKS = {
        .game_map_state = game_map_state, .is_character = wsmod_shadow_characters_is_draw,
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
    wsmod_gpu_note_threaded_optimization(device, "shadows");
    wsmod_shadow_cost_device_made(device);
    wsmod_shadow_filter_device_made(device, g_context1, g_ambient);
    wsmod_shadow_log_device_made(device, g_context1, g_constants, &LOG_HOOKS);
    wsmod_shadow_characters_device_made(device, g_context1, g_constants);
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
    MapPass pass; // its game_raster, when swapped, with a reference of its own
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

/// For a recording of draws into the map: the map pass so far (the deferred context starts with what is bound). With
/// debug_log_recorded, also logs the recordings' counts every 10 seconds (recorded_log).
///
/// @param immediate  Unused.
/// @param deferred   The deferred context the recording is on (its ID3D11DeviceContext1 is kept).
/// @return The recording's MapRecording, or nullptr when the draws are not into the map (or it could not be made).
static void* recording_begin([[maybe_unused]] ID3D11DeviceContext* immediate, ID3D11DeviceContext* deferred) {
    recorded_log();
    if (!g_into_map) {
        return nullptr;
    }
    atomic_fetch_add_explicit(&g_rec_into_map, 1, memory_order_relaxed);
    MapRecording* recording = calloc(1, sizeof *recording);
    if (!recording) {
        return nullptr; // its draws keep the game's state: the shadows are as without the refit for a frame
    }
    recording->pass = g_map_pass;
    atomic_fetch_add_explicit(&g_rec_sessions, 1, memory_order_relaxed);
    if (recording->pass.raster_swapped && recording->pass.game_raster) {
        ID3D11RasterizerState_AddRef(recording->pass.game_raster);
    }
    recording->characters = wsmod_shadow_characters_recording_begin(deferred, g_map_size);
    return recording;
}

/// A recording's draws are given what the immediate context's would be: nothing to put back (its command list leaves
/// the deferred context, and the immediate context's state is kept when it is played back). Ends the character map's
/// part, and frees it.
///
/// @param immediate  Unused.
/// @param session    What recording_begin returned. May be nullptr.
static void recording_end([[maybe_unused]] ID3D11DeviceContext* immediate, void* session) {
    MapRecording* recording = session;
    if (!recording) {
        return;
    }
    if (recording->pass.raster_swapped) {
        WSMOD_RELEASE(recording->pass.game_raster);
    }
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
    map_draw_logged(c, &recording->pass, &g_rec_sample_due, "recorded");
    atomic_fetch_add_explicit(&g_rec_draws, 1, memory_order_relaxed);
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

/// At the end of each frame (before Present): the filter's shadow and copy are worked out again for the next frame.
///
/// @param swap_chain  Unused.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    wsmod_shadow_filter_frame_end();
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .pixel_shader_made = pixel_shader_made,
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
    g_log_recorded = options.debug_log_recorded;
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
