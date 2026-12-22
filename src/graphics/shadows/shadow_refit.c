// shadow_refit - the shadow map fitted to the ground the shadows reach, and the lighting's lookup changed to match
// (see shadow_refit.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_refit.h"

#include "shadow_log.h"
#include "shadow_map_pass.h"
#include "shadows_shaders.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/compute_state.h"
#include "../../platform/d3d11/readback.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/log.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define SHADOW_ROWS 15 // cb1[0..14]; the rows buffer is SHADOW_ROWS * 16 bytes, a multiple of 16
// how far shadows reach: as far as the game's map's area allows (about 50-70 m), further than the game's 45
// (shadow_zoom cuts it there)
#define SHADOW_DISTANCE_M 100.0f

static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1; // for constant buffers bound with an offset; nullptr if there is none
static WSModD3D11Constants* g_constants; // reads the game's constants; nullptr: copied directly

/// Copies `bytes` of the constant buffer in one of the pixel shader's slots, from its row `row` (counted from the
/// binding's first constant), into a buffer at `at`; no more than the binding holds. Through d3d11/constants, which
/// reads it as the game's shaders do (a copy of the buffer itself took another version of it with NVIDIA's "Threaded
/// optimization").
///
/// @param c        The immediate context.
/// @param slot     The pixel shader's constant-buffer slot.
/// @param row      The first row copied, counted from the binding's first constant.
/// @param staging  The buffer copied into.
/// @param at       Where in `staging` the copy goes, in bytes.
/// @param bytes    The most bytes copied.
/// @return The bytes copied, 0 if nothing is bound.
static UINT copy_pixel_constants(ID3D11DeviceContext* c, const UINT slot, const UINT row, ID3D11Buffer* staging,
                                 const UINT at, const UINT bytes) {
    return wsmod_d3d11_constants_copy(g_constants, c, g_context1, WSMOD_D3D11_CONSTANTS_PIXEL, slot, row, staging,
                                      at, bytes, nullptr);
}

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
} g_res;

static float g_rows[4][4]; // cb1 rows 11-14 of the latest frame read back
static bool g_have_rows;
static float g_camera_m; // how far the camera is from what it looks at, from the latest probe read back; 0: unknown
static float g_distance_m; // where shadows have faded out with the zoom fixed last; 0: not known
static float g_reach_m; // the reach the zoom was last made for, followed toward the one wanted
static WSModShadowZoom g_zoom; // fixed when the game binds the map to render it
static bool g_zoom_on;
static bool g_lit_since_latch = true; // a lighting draw read the map since the zoom was fixed
static ULONGLONG g_refit_log_next;

// what wsmod_shadow_refit_bind changed for the draw, for wsmod_shadow_refit_after_draw to put back
static bool g_rows_swapped;
static WSModD3D11ConstantBinding g_saved_rows; // the game's cb1, its buffer with a reference

/// Gives back what make_objects made before one of its steps failed.
static void release_objects() {
    WSMOD_RELEASE(g_res.shader);
    WSMOD_RELEASE(g_res.zoom);
    WSMOD_RELEASE(g_res.raw_view);
    WSMOD_RELEASE(g_res.raw);
    WSMOD_RELEASE(g_res.rows);
    WSMOD_RELEASE(g_res.unshadowed_view);
    WSMOD_RELEASE(g_res.unshadowed_raw);
    WSMOD_RELEASE(g_res.unshadowed);
    WSMOD_RELEASE(g_res.identity);
    WSMOD_RELEASE(g_res.probe);
    WSMOD_RELEASE(g_res.probe_view);
    WSMOD_RELEASE(g_res.probe_raw);
    g_res.shader = nullptr;
    g_res.zoom = nullptr;
    g_res.raw_view = nullptr;
    g_res.raw = nullptr;
    g_res.rows = nullptr;
    g_res.unshadowed_view = nullptr;
    g_res.unshadowed_raw = nullptr;
    g_res.unshadowed = nullptr;
    g_res.identity = nullptr;
    g_res.probe = nullptr;
    g_res.probe_view = nullptr;
    g_res.probe_raw = nullptr;
    wsmod_d3d11_readback_destroy(g_res.readback);
    g_res.readback = nullptr;
}

/// Makes the refit's and the probe's compute shaders, their buffers and the readback slots, once. On failure (or below
/// feature level 11_0) the refit and the filter turn themselves off.
///
/// @return False if they could not be made, now or before.
static bool make_objects() {
    if (g_res.made) {
        return !g_res.broken;
    }
    g_res.made = true;
    if (ID3D11Device_GetFeatureLevel(g_device) < D3D_FEATURE_LEVEL_11_0) {
        wsmod_log("shadows: the device is below feature level 11_0 (no compute shaders); no refit");
        g_res.broken = true;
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
            nullptr, &g_res.shader)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &zoom, nullptr, &g_res.zoom)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &raw, nullptr, &g_res.raw)) &&
        SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(g_device, (ID3D11Resource*)g_res.raw, &raw_view,
            &g_res.raw_view)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &rows, nullptr, &g_res.rows)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &raw, nullptr, &g_res.unshadowed_raw)) &&
        SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(g_device, (ID3D11Resource*)g_res.unshadowed_raw,
            &raw_view, &g_res.unshadowed_view)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &rows, nullptr, &g_res.unshadowed)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &zoom, &identity_data, &g_res.identity)) &&
        SUCCEEDED(ID3D11Device_CreateComputeShader(g_device, shadows_probe_cs, sizeof shadows_probe_cs, nullptr,
            &g_res.probe)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &probe_raw, nullptr, &g_res.probe_raw)) &&
        SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(g_device, (ID3D11Resource*)g_res.probe_raw,
            &probe_view, &g_res.probe_view));
    if (made) {
        g_res.readback = wsmod_d3d11_readback_create_buffers(g_device, READBACK_BYTES, READBACK_SLOTS);
        made = g_res.readback != nullptr;
    }
    if (!made) {
        wsmod_log("shadows: could not make the refit's shader or buffers; no refit and no filter");
        g_res.broken = true;
        release_objects();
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

/// t3, if it is a single-sample depth texture.
ID3D11ShaderResourceView* wsmod_shadow_refit_hardware_depth(ID3D11DeviceContext* c) {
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
    ID3D11ShaderResourceView* depth = wsmod_shadow_refit_hardware_depth(c);
    if (!depth) {
        return false;
    }
    WSModD3D11ComputeState saved;
    wsmod_d3d11_compute_state_save(c, g_context1, &COMPUTE_SLOTS, &saved);
    const bool bound = bind_pixel_constants(c, 0);
    if (bound) {
        ID3D11DeviceContext_CSSetShader(c, g_res.probe, nullptr, 0);
        ID3D11DeviceContext_CSSetShaderResources(c, 0, 1, &depth);
        ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 1, &g_res.probe_view, nullptr);
        ID3D11DeviceContext_Dispatch(c, 1, 1, 1);
    }
    wsmod_d3d11_compute_state_restore(c, g_context1, &saved);
    ID3D11ShaderResourceView_Release(depth);
    if (bound) {
        ID3D11DeviceContext_CopySubresourceRegion(c, (ID3D11Resource*)staging, 0, 4 * 16, 0, 0,
                                                  (ID3D11Resource*)g_res.probe_raw, 0, nullptr);
    }
    return bound;
}

/// At the first lighting draw that reads the map after the zoom was fixed: copies its cb1 rows 11-14 for the CPU into
/// the next readback slot, and measures how far the camera is from what it looks at. Skipped while the slot is still on
/// its way.
///
/// @param c  The immediate context, at the lighting draw.
static void readback_rows(ID3D11DeviceContext* c) {
    const int slot = wsmod_d3d11_readback_begin(g_res.readback);
    if (slot == WSMOD_D3D11_READBACK_NONE) {
        return; // the GPU is more than READBACK_SLOTS frames behind: skip a frame
    }
    ID3D11Buffer* staging = wsmod_d3d11_readback_buffer(g_res.readback, slot);
    if (copy_pixel_constants(c, 1, 11, staging, 0, 4 * 16) == 4 * 16) {
        g_res.readback_probed[slot] = probe_camera(c, staging);
        wsmod_d3d11_readback_end(g_res.readback, c, slot);
    }
}

/// Takes every copy that has reached the CPU, oldest first, without waiting: the newest is left in g_rows (and its
/// distance in g_camera_m, when probed).
///
/// @param c  The immediate context.
static void collect_rows(ID3D11DeviceContext* c) {
    for (unsigned n = 0; n < READBACK_SLOTS; n++) {
        D3D11_MAPPED_SUBRESOURCE mapped;
        const int slot = wsmod_d3d11_readback_map(g_res.readback, c, &mapped); // oldest first
        if (slot == WSMOD_D3D11_READBACK_NONE) {
            return; // none on its way, or the oldest (and so the later ones) not there yet
        }
        memcpy(g_rows, mapped.pData, sizeof g_rows);
        if (g_res.readback_probed[slot]) {
            float distances[PROBE_POINTS];
            memcpy(distances, (const BYTE*)mapped.pData + 4 * 16, sizeof distances);
            g_camera_m = wsmod_shadow_zoom_nearest(distances, PROBE_POINTS);
        }
        wsmod_d3d11_readback_unmap(g_res.readback, c, slot);
        g_have_rows = true;
    }
}

/// The zoom fixed from the newest rows read back.
void wsmod_shadow_refit_map_bound(ID3D11DeviceContext* c, const UINT map_size, const UINT game_map_size) {
    if (!g_lit_since_latch || !make_objects()) {
        return;
    }
    g_lit_since_latch = false;
    collect_rows(c);
    g_zoom_on = false;
    g_distance_m = 0;
    if (!g_have_rows) {
        return;
    }
    float reach = 0;
    float game_reach = 0;
    // further than the setting when the camera is zoomed out, so the character keeps its shadow
    g_reach_m = wsmod_shadow_zoom_reach(SHADOW_DISTANCE_M, g_camera_m, g_reach_m);
    const float max_scale = map_size ? WSMOD_SHADOW_MAX_VIEWPORT / (float)map_size : 1.0f;
    if (!wsmod_shadow_zoom_make(g_rows, g_reach_m, max_scale, &g_zoom, &reach, &game_reach)) {
        return; // nothing to change, or nothing usable read back
    }
    g_distance_m = reach;
    const float ground_m = fmaxf(wsmod_shadow_zoom_ground_span(g_rows[0], g_rows[2]),
                                 wsmod_shadow_zoom_ground_span(g_rows[1], g_rows[2]));
    ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource*)g_res.zoom, 0, nullptr, &g_zoom, 0, 0);
    g_zoom_on = true;
    const ULONGLONG now = GetTickCount64();
    if (wsmod_shadow_log_on() && now >= g_refit_log_next) {
        g_refit_log_next = now + REFIT_LOG_MS;
        char biases[WSMOD_SHADOW_MAP_PASS_BIASES_SIZE];
        wsmod_shadow_map_pass_take_biases(biases, sizeof biases);
        wsmod_log("shadows: refit x%.2f around the camera at %.3f, %.3f of the map; shadows reach %.1f m (the game: "
                  "%.1f m; the camera is %.1f m from what it looks at); %.1f cm of ground a texel instead of %.1f; "
                  "depth bias (the game's to ours)%s",
                  (double)g_zoom.scale, (double)g_rows[0][3], (double)g_rows[1][3], (double)reach,
                  (double)game_reach, (double)g_camera_m,
                  (double)(100.0f * ground_m / ((float)map_size * g_zoom.scale)),
                  (double)(100.0f * ground_m / (float)game_map_size), biases);
    }
}

/// Set with the zoom.
float wsmod_shadow_refit_distance() {
    return g_distance_m;
}

/// At a lighting draw that reads the map: makes the copies of its cb1 with the map rows changed to match the zoom (none
/// changed when the zoom is off): g_res.rows with the game's own lookup, g_res.unshadowed without.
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
    ID3D11DeviceContext_CSSetShader(c, g_res.shader, nullptr, 0);
    wsmod_d3d11_constants_set(c, g_context1, WSMOD_D3D11_CONSTANTS_COMPUTE, 0, &game);
    ID3D11DeviceContext_CSSetConstantBuffers(c, 1, 1, g_zoom_on ? &g_res.zoom : &g_res.identity);
    ID3D11UnorderedAccessView* const views[2] = {g_res.raw_view, g_res.unshadowed_view};
    ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 2, views, nullptr);
    ID3D11DeviceContext_Dispatch(c, 1, 1, 1);
    wsmod_d3d11_compute_state_restore(c, g_context1, &saved);
    ID3D11Buffer_Release(game.buffer);

    ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g_res.rows, (ID3D11Resource*)g_res.raw);
    ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g_res.unshadowed,
                                     (ID3D11Resource*)g_res.unshadowed_raw);
    return true;
}

/// Gives the lighting draw `rows` as its cb1, keeping the game's for wsmod_shadow_refit_after_draw.
///
/// @param c     The immediate context.
/// @param rows  The copy to bind: g_res.rows or g_res.unshadowed.
static void bind_rows(ID3D11DeviceContext* c, ID3D11Buffer* rows) {
    // kept until wsmod_shadow_refit_after_draw
    wsmod_d3d11_constants_get(c, g_context1, WSMOD_D3D11_CONSTANTS_PIXEL, 1, &g_saved_rows);
    ID3D11DeviceContext_PSSetConstantBuffers(c, 1, 1, &rows);
    g_rows_swapped = true;
}

/// Keeps what it is given.
void wsmod_shadow_refit_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1,
                                    WSModD3D11Constants* constants) {
    g_device = device;
    g_context1 = context1;
    g_constants = constants;
}

/// g_zoom while it is on.
const WSModShadowZoom* wsmod_shadow_refit_zoom() {
    return g_zoom_on ? &g_zoom : nullptr;
}

/// The rows once any are read back, the camera's distance, and the zoom.
WSModShadowRefitView wsmod_shadow_refit_view() {
    const WSModShadowRefitView view = {
            .rows = g_have_rows ? g_rows : nullptr, .camera_m = g_camera_m, .zoom = wsmod_shadow_refit_zoom(),
        };
    return view;
}

/// The objects are made here too: the refit makes them when the map is first rendered, and the filter needs them.
bool wsmod_shadow_refit_lighting(ID3D11DeviceContext* c) {
    if (!make_objects()) {
        g_lit_since_latch = true; // lets the first rendering of the map make the objects
        return false;
    }
    if (!g_lit_since_latch) {
        g_lit_since_latch = true;
        readback_rows(c);
    }
    return make_rows(c);
}

/// g_res.rows.
ID3D11Buffer* wsmod_shadow_refit_rows() {
    return g_res.rows;
}

/// The unshadowed copy for a filtered draw, the zoomed one while zoomed, else nothing.
void wsmod_shadow_refit_bind(ID3D11DeviceContext* c, const bool filtered) {
    if (filtered || g_zoom_on) {
        bind_rows(c, filtered ? g_res.unshadowed : g_res.rows);
    }
}

/// Puts the game's cb1 back.
void wsmod_shadow_refit_after_draw(ID3D11DeviceContext* c) {
    if (g_rows_swapped) {
        wsmod_d3d11_constants_set(c, g_context1, WSMOD_D3D11_CONSTANTS_PIXEL, 1, &g_saved_rows);
        WSMOD_RELEASE_CLEAR(g_saved_rows.buffer);
        g_rows_swapped = false;
    }
}
