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
// The diagnostic, debug_log_shadow: every 10 seconds it reads back and logs the lighting's cb1 and cb0
// (cb0 rows 10-12 turn view-space directions into world space) with what they mean, and every minute it catches the
// first draws that render the map (the game renders it before the lighting, so in a later frame) and logs their
// vertex shaders' constants (where the matrix that renders the map must be), depth bias and viewport.
//
// The map is recognised when the game binds it as a depth target: an R16 depth texture, square, 1024 or larger.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadows.h"

#include "shader_scan.h"
#include "shadow_zoom.h"
#include "shadows_shaders.h"

#include "../../platform/d3d11_hooks.h"
#include "../../platform/log.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static const char* const KEYS[] = {"refit", "shadow_distance_m", "debug_log_shadow", nullptr};

#define SHADOW_ROWS 15 // cb1[0..14]
#define CAMERA_ROWS 17 // cb0[0..16]
#define SHADOW_LOG_MS 10000 // how often, at most
#define PASS_DRAWS 3 // shadow-map draws caught, each with another vertex shader
#define PASS_SLOTS 4 // vertex-shader constant buffers read from each
#define PASS_BYTES 512 // bytes read from each
#define PASS_LOG_MS 60000 // how often the shadow-map draws are caught, at most
#define MIN_MAP_SIZE 1024
#define DEFAULT_DISTANCE_M 30
#define MAX_DISTANCE_M 60 // the game's map covers about 60 m around the camera at least

#define RELEASE(object) do { if (object) { (object)->lpVtbl->Release(object); } } while (0)

// marks a pixel shader that reads a shadow map (ID3D11DeviceChild private data; its value is unused)
static const GUID READS_SHADOW_GUID = {
        .Data1 = 0x7c3e81d2, .Data2 = 0x51a4, .Data3 = 0x4f0b, .Data4 = {0x8e, 0x26, 0x9d, 0x13, 0x47, 0xb5, 0xc0, 0x6a}
    };
// with debug_log_shadow: every pixel shader's DXBC checksum, to name one in the log (tools/frame_map.py's way)
static const GUID CHECKSUM_GUID = {
        .Data1 = 0x2f9b6d40, .Data2 = 0x8c17, .Data3 = 0x4e53, .Data4 = {0xb1, 0x0a, 0x64, 0x5e, 0xd2, 0x39, 0x7f, 0x18}
    };
// IID_ID3D11DeviceContext1, written out so the loader needs no GUID library
static const GUID CONTEXT1_IID = {
        .Data1 = 0xbb2c6faa, .Data2 = 0xb5fb, .Data3 = 0x4082, .Data4 = {0x8e, 0x6b, 0x38, 0x8b, 0x8c, 0xfa, 0x90, 0xe1}
    };

// settings, fixed after apply
static bool g_refit;
static float g_distance_m; // how far shadows reach; 0: as far as the game has them
static bool g_log_shadow;

static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1; // for constant buffers bound with an offset; NULL if there is none
static atomic_uint g_shadow_shaders; // how many pixel shaders that read a shadow map the game made (for the log)

// only touched by the thread that renders
static ID3D11Resource* g_shadow_texture; // the map, with a reference
static UINT g_map_size; // its width and height, in texels
static bool g_into_map; // the game's depth target now is the map

static ID3D11Buffer* g_shadow_staging; // copies of cb1, then cb0, the CPU can read
static bool g_shadow_pending; // a copy is on its way
static ULONGLONG g_shadow_next; // tick count from which the next copy may be taken
static ID3D11PixelShader* g_shadow_shader; // the lighting shader the copy came from (identity only)
static D3D11_TEXTURE2D_DESC g_shadow_map;
static UINT g_camera_rows; // of cb0, copied after cb1

/// One of the shadow-map draws caught.
typedef struct {
    ID3D11VertexShader* vertex; // identity only
    UINT bytes[PASS_SLOTS]; // read from each slot (0: nothing bound)
    UINT first[PASS_SLOTS]; // the slot's first constant, with a constant offset
    D3D11_RASTERIZER_DESC raster;
    bool have_raster;
    D3D11_VIEWPORT viewport;
} PassDraw;

static PassDraw g_pass[PASS_DRAWS];
static UINT g_pass_count;
static ID3D11Buffer* g_pass_staging;
static bool g_pass_armed; // catch the next shadow-map draws
static bool g_pass_pending; // their constants are on their way
static ULONGLONG g_pass_next;

// with debug_log_shadow: pixel shaders seen with the map bound that are not marked as reading it (identity only)
#define OTHER_READERS 16
static ID3D11PixelShader* g_other_readers[OTHER_READERS];
static UINT g_other_reader_count;

// ---------------------------------------------------------------------------------------------------------------
// reading constants back

/// Copies `bytes` of the constant buffer in a slot, from its row `row` (counted from the binding's first constant),
/// into a buffer at `at`.
/// @return the bytes copied, 0 if nothing is bound.
static UINT copy_constants(ID3D11DeviceContext* c, const bool vertex, const UINT slot, const UINT row,
                           ID3D11Buffer* staging, const UINT at, const UINT bytes, UINT* first_out) {
    ID3D11Buffer* buffer = nullptr;
    UINT first = 0;
    UINT count = 0;
    if (g_context1) {
        if (vertex) {
            ID3D11DeviceContext1_VSGetConstantBuffers1(g_context1, slot, 1, &buffer, &first, &count);
        }
        else {
            ID3D11DeviceContext1_PSGetConstantBuffers1(g_context1, slot, 1, &buffer, &first, &count);
        }
    }
    else if (vertex) {
        ID3D11DeviceContext_VSGetConstantBuffers(c, slot, 1, &buffer);
    }
    else {
        ID3D11DeviceContext_PSGetConstantBuffers(c, slot, 1, &buffer);
    }
    if (first_out) {
        *first_out = first;
    }
    if (!buffer) {
        return 0;
    }
    D3D11_BUFFER_DESC desc;
    ID3D11Buffer_GetDesc(buffer, &desc);
    const UINT offset = (first + row) * 16;
    UINT size = offset < desc.ByteWidth ? desc.ByteWidth - offset : 0;
    if (count && (count <= row || (count - row) * 16 < size)) {
        size = count > row ? (count - row) * 16 : 0;
    }
    if (size > bytes) {
        size = bytes;
    }
    if (size) {
        const D3D11_BOX box = {.left = offset, .right = offset + size, .bottom = 1, .back = 1};
        ID3D11DeviceContext_CopySubresourceRegion(c, (ID3D11Resource*)staging, 0, at, 0, 0, (ID3D11Resource*)buffer,
                                                  0, &box);
    }
    ID3D11Buffer_Release(buffer);
    return size;
}

static bool make_staging(ID3D11Buffer** buffer, const UINT bytes) {
    if (*buffer) {
        return true;
    }
    const D3D11_BUFFER_DESC desc = {
            .ByteWidth = bytes, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ,
        };
    if (SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &desc, nullptr, buffer))) {
        return true;
    }
    wsmod_log("shadows: could not make a buffer to read the constants into; debug_log_shadow is off");
    g_log_shadow = false;
    return false;
}

/// At each draw while armed: if it renders into the shadow map with a vertex shader not caught yet, copies its
/// constants and notes its state. Ends when PASS_DRAWS are caught, or at the first draw elsewhere after one was.
static void pass_capture(ID3D11DeviceContext* c) {
    if (!g_pass_armed) {
        return;
    }
    if (!g_into_map) {
        if (g_pass_count) {
            g_pass_armed = false;
            g_pass_pending = true;
        }
        return;
    }
    ID3D11VertexShader* vertex = nullptr;
    ID3D11DeviceContext_VSGetShader(c, &vertex, nullptr, nullptr);
    RELEASE(vertex); // only its identity is kept
    for (UINT i = 0; i < g_pass_count; i++) {
        if (g_pass[i].vertex == vertex) {
            return;
        }
    }
    if (!make_staging(&g_pass_staging, PASS_DRAWS * PASS_SLOTS * PASS_BYTES)) {
        return;
    }
    PassDraw* draw = &g_pass[g_pass_count];
    *draw = (PassDraw){.vertex = vertex};
    for (UINT slot = 0; slot < PASS_SLOTS; slot++) {
        draw->bytes[slot] = copy_constants(c, true, slot, 0, g_pass_staging,
                                           (g_pass_count * PASS_SLOTS + slot) * PASS_BYTES, PASS_BYTES,
                                           &draw->first[slot]);
    }
    ID3D11RasterizerState* raster = nullptr;
    ID3D11DeviceContext_RSGetState(c, &raster);
    if (raster) {
        ID3D11RasterizerState_GetDesc(raster, &draw->raster);
        draw->have_raster = true;
        ID3D11RasterizerState_Release(raster);
    }
    UINT viewports = 1;
    ID3D11DeviceContext_RSGetViewports(c, &viewports, &draw->viewport);
    if (++g_pass_count == PASS_DRAWS) {
        g_pass_armed = false;
        g_pass_pending = true;
    }
}

/// If the shadow-map draws' constants have reached the CPU: logs them.
static void pass_read(ID3D11DeviceContext* c) {
    if (!g_pass_pending) {
        return;
    }
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(ID3D11DeviceContext_Map(c, (ID3D11Resource*)g_pass_staging, 0, D3D11_MAP_READ,
        D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped))) {
        return;
    }
    g_pass_pending = false;
    for (UINT i = 0; i < g_pass_count; i++) {
        const PassDraw* d = &g_pass[i];
        wsmod_log("shadows pass: draw %u, vertex shader %p, viewport %.1f,%.1f %.1fx%.1f depth %.2f-%.2f", i,
                  (void*)d->vertex, (double)d->viewport.TopLeftX, (double)d->viewport.TopLeftY,
                  (double)d->viewport.Width, (double)d->viewport.Height, (double)d->viewport.MinDepth,
                  (double)d->viewport.MaxDepth);
        if (d->have_raster) {
            wsmod_log("shadows pass: draw %u, cull %d, depth bias %d, clamp %g, slope-scaled %g, depth clip %d", i,
                      (int)d->raster.CullMode, d->raster.DepthBias, (double)d->raster.DepthBiasClamp,
                      (double)d->raster.SlopeScaledDepthBias, (int)d->raster.DepthClipEnable);
        }
        for (UINT slot = 0; slot < PASS_SLOTS; slot++) {
            const float* rows = (const float*)((const char*)mapped.pData + (i * PASS_SLOTS + slot) * PASS_BYTES);
            for (UINT row = 0; row < d->bytes[slot] / 16; row++) {
                wsmod_log("shadows pass: draw %u, vs cb%u[%u] = %g %g %g %g", i, slot, d->first[slot] + row,
                          (double)rows[row * 4], (double)rows[row * 4 + 1], (double)rows[row * 4 + 2],
                          (double)rows[row * 4 + 3]);
            }
        }
    }
    ID3D11DeviceContext_Unmap(c, (ID3D11Resource*)g_pass_staging, 0);
    g_pass_count = 0;
}

/// At a draw with a shadow-reading pixel shader: copies its cb1 and cb0 on the GPU, to be read a few draws later.
static void shadow_capture(ID3D11DeviceContext* c, ID3D11PixelShader* shader) {
    const ULONGLONG now = GetTickCount64();
    if (g_shadow_pending || now < g_shadow_next) {
        return;
    }
    if (!make_staging(&g_shadow_staging, (SHADOW_ROWS + CAMERA_ROWS) * 16)) {
        return;
    }
    if (copy_constants(c, false, 1, 0, g_shadow_staging, 0, SHADOW_ROWS * 16, nullptr) < SHADOW_ROWS * 16) {
        return;
    }
    g_camera_rows = copy_constants(c, false, 0, 0, g_shadow_staging, SHADOW_ROWS * 16, CAMERA_ROWS * 16, nullptr) / 16;
    g_shadow_pending = true;
    g_shadow_next = now + SHADOW_LOG_MS;
    g_shadow_shader = shader;
    g_shadow_map = (D3D11_TEXTURE2D_DESC){0};
    if (g_shadow_texture) {
        ID3D11Texture2D_GetDesc((ID3D11Texture2D*)g_shadow_texture, &g_shadow_map);
    }
}

static float length3(const float* v) {
    return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

/// If the copy has reached the CPU: logs it, and what it means.
static void shadow_read(ID3D11DeviceContext* c) {
    if (!g_shadow_pending) {
        return;
    }
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(ID3D11DeviceContext_Map(c, (ID3D11Resource*)g_shadow_staging, 0, D3D11_MAP_READ,
        D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped))) {
        return; // still on its way
    }
    float cb[SHADOW_ROWS][4];
    memcpy(cb, mapped.pData, sizeof cb);
    float camera[CAMERA_ROWS][4];
    memcpy(camera, (const char*)mapped.pData + sizeof cb, sizeof camera);
    ID3D11DeviceContext_Unmap(c, (ID3D11Resource*)g_shadow_staging, 0);
    g_shadow_pending = false;

    wsmod_log("shadows: the lighting's pixel shader %p, shadow map %ux%u, format %u", (void*)g_shadow_shader,
              g_shadow_map.Width, g_shadow_map.Height, (unsigned)g_shadow_map.Format);
    for (int row = 0; row < SHADOW_ROWS; row++) {
        wsmod_log("shadows: cb1[%d] = %g %g %g %g", row, (double)cb[row][0], (double)cb[row][1],
                  (double)cb[row][2], (double)cb[row][3]);
    }
    for (UINT row = 0; row < g_camera_rows && row < CAMERA_ROWS; row++) {
        wsmod_log("shadows: cb0[%u] = %g %g %g %g", row, (double)camera[row][0], (double)camera[row][1],
                  (double)camera[row][2], (double)camera[row][3]);
    }
    // the draws that render the map come before the lighting: catch them in a later frame
    const ULONGLONG now = GetTickCount64();
    if (!g_pass_armed && !g_pass_pending && now >= g_pass_next) {
        g_pass_armed = true;
        g_pass_count = 0;
        g_pass_next = now + PASS_LOG_MS;
    }
    // the matrix's rows turn view-space metres into uv (x, y) and depth (z); the depth row points straight up, so
    // the ground spans along the uv rows less their upward part
    const float across = wsmod_shadow_zoom_ground_span(cb[11], cb[13]);
    const float down = wsmod_shadow_zoom_ground_span(cb[12], cb[13]);
    const float deep = length3(cb[13]) > 0 ? 1.0f / length3(cb[13]) : 0.0f;
    const float texels = (float)g_shadow_map.Width;
    wsmod_log("shadows: the map spans %.1f x %.1f m of ground (%.1f x %.1f cm a texel) and %.1f m of depth; "
              "tap offsets %.2f, %.2f, %.2f texels; the shadow fades out by %.1f m; it is lifted by %.0f%%",
              (double)across, (double)down, texels > 0 ? (double)(across / texels * 100) : 0.0,
              texels > 0 ? (double)(down / texels * 100) : 0.0, (double)deep, (double)(cb[14][0] * texels),
              (double)(cb[14][1] * texels), (double)(cb[14][2] * texels),
              cb[14][3] > 0 ? (double)(1.0f / sqrtf(cb[14][3])) : 0.0, (double)(cb[8][3] * 100));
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
    ID3D11ComputeShader* probe; // measures how far the camera is from what it looks at
    ID3D11Buffer* probe_raw; // its distances
    ID3D11UnorderedAccessView* probe_view;
    ID3D11Buffer* readback[READBACK_SLOTS]; // cb1 rows 11-14 and the probe's distances, for the CPU
    bool readback_pending[READBACK_SLOTS];
    bool readback_probed[READBACK_SLOTS]; // the slot's copy has the probe's distances too
    unsigned readback_next; // the slot the next copy goes into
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
static bool g_viewport_swapped;
static ID3D11RasterizerState* g_saved_raster; // the game's, with a reference; swapped when it is set
static bool g_raster_swapped;
static D3D11_VIEWPORT g_saved_viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
static UINT g_saved_viewport_count;
static bool g_rows_swapped;
static ID3D11Buffer* g_saved_rows; // the game's cb1, with a reference
static UINT g_saved_rows_first;
static UINT g_saved_rows_count;

/// Makes the compute shader and buffers, once. On failure the refit turns itself off.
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
    const D3D11_BUFFER_DESC readback = {
            .ByteWidth = READBACK_BYTES, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ,
        };
    const D3D11_BUFFER_DESC probe_raw = {
            .ByteWidth = PROBE_POINTS * 4, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
            .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,
        };
    const D3D11_UNORDERED_ACCESS_VIEW_DESC probe_view = {
            .Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
            .Buffer = {.FirstElement = 0, .NumElements = PROBE_POINTS, .Flags = D3D11_BUFFER_UAV_FLAG_RAW},
        };
    bool made = SUCCEEDED(ID3D11Device_CreateComputeShader(g_device, shadows_refit_cs, sizeof shadows_refit_cs,
            nullptr, &g_refit_res.shader)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &zoom, nullptr, &g_refit_res.zoom)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &raw, nullptr, &g_refit_res.raw)) &&
        SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(g_device, (ID3D11Resource*)g_refit_res.raw, &raw_view,
            &g_refit_res.raw_view)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &rows, nullptr, &g_refit_res.rows)) &&
        SUCCEEDED(ID3D11Device_CreateComputeShader(g_device, shadows_probe_cs, sizeof shadows_probe_cs, nullptr,
            &g_refit_res.probe)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &probe_raw, nullptr, &g_refit_res.probe_raw)) &&
        SUCCEEDED(ID3D11Device_CreateUnorderedAccessView(g_device, (ID3D11Resource*)g_refit_res.probe_raw,
            &probe_view, &g_refit_res.probe_view));
    for (int i = 0; made && i < READBACK_SLOTS; i++) {
        made = SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &readback, nullptr, &g_refit_res.readback[i]));
    }
    if (!made) {
        wsmod_log("shadows: could not make the refit's shader or buffers; no refit");
        g_refit_res.broken = true;
    }
    return made;
}

/// The compute stage's state our passes change (shader, b0-b1, t0, u0), to put back after them.
typedef struct {
    ID3D11ComputeShader* shader;
    ID3D11Buffer* constants[2];
    UINT first[2];
    UINT count[2];
    ID3D11ShaderResourceView* texture;
    ID3D11UnorderedAccessView* view;
} ComputeState;

static void save_compute(ID3D11DeviceContext* c, ComputeState* s) {
    *s = (ComputeState){};
    ID3D11DeviceContext_CSGetShader(c, &s->shader, nullptr, nullptr);
    if (g_context1) {
        ID3D11DeviceContext1_CSGetConstantBuffers1(g_context1, 0, 2, s->constants, s->first, s->count);
    }
    else {
        ID3D11DeviceContext_CSGetConstantBuffers(c, 0, 2, s->constants);
    }
    ID3D11DeviceContext_CSGetShaderResources(c, 0, 1, &s->texture);
    ID3D11DeviceContext_CSGetUnorderedAccessViews(c, 0, 1, &s->view);
}

static void restore_compute(ID3D11DeviceContext* c, ComputeState* s) {
    ID3D11UnorderedAccessView* const no_view = nullptr;
    ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 1, &no_view, nullptr);
    ID3D11DeviceContext_CSSetShader(c, s->shader, nullptr, 0);
    if (g_context1 && (s->count[0] || s->count[1])) {
        ID3D11DeviceContext1_CSSetConstantBuffers1(g_context1, 0, 2, s->constants, s->first, s->count);
    }
    else {
        ID3D11DeviceContext_CSSetConstantBuffers(c, 0, 2, s->constants);
    }
    ID3D11DeviceContext_CSSetShaderResources(c, 0, 1, &s->texture);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 1, &s->view, nullptr);
    RELEASE(s->shader);
    RELEASE(s->constants[0]);
    RELEASE(s->constants[1]);
    RELEASE(s->texture);
    RELEASE(s->view);
}

/// The lighting draw's pixel-shader buffer `slot` (with its offsets), bound to the compute stage's b0.
static bool bind_pixel_constants(ID3D11DeviceContext* c, const UINT slot) {
    ID3D11Buffer* buffer = nullptr;
    UINT first = 0;
    UINT count = 0;
    if (g_context1) {
        ID3D11DeviceContext1_PSGetConstantBuffers1(g_context1, slot, 1, &buffer, &first, &count);
    }
    else {
        ID3D11DeviceContext_PSGetConstantBuffers(c, slot, 1, &buffer);
    }
    if (!buffer) {
        return false;
    }
    if (g_context1 && count) {
        ID3D11DeviceContext1_CSSetConstantBuffers1(g_context1, 0, 1, &buffer, &first, &count);
    }
    else {
        ID3D11DeviceContext_CSSetConstantBuffers(c, 0, 1, &buffer);
    }
    ID3D11Buffer_Release(buffer);
    return true;
}

/// The lighting draw's t3, if it is the hardware depth (the variants that read it there), with a reference.
static ID3D11ShaderResourceView* hardware_depth(ID3D11DeviceContext* c) {
    ID3D11ShaderResourceView* depth = nullptr;
    ID3D11DeviceContext_PSGetShaderResources(c, 3, 1, &depth);
    if (!depth) {
        return nullptr;
    }
    ID3D11Resource* resource = nullptr;
    ID3D11ShaderResourceView_GetResource(depth, &resource);
    D3D11_RESOURCE_DIMENSION dimension = D3D11_RESOURCE_DIMENSION_UNKNOWN;
    ID3D11Resource_GetType(resource, &dimension);
    bool is_depth = false;
    if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
        D3D11_TEXTURE2D_DESC desc;
        ID3D11Texture2D_GetDesc((ID3D11Texture2D*)resource, &desc);
        is_depth = (desc.BindFlags & D3D11_BIND_DEPTH_STENCIL) != 0 && desc.SampleDesc.Count == 1;
    }
    RELEASE(resource);
    if (!is_depth) {
        ID3D11ShaderResourceView_Release(depth);
        return nullptr;
    }
    return depth;
}

/// Measures, from the lighting draw's depth and camera constants, how far the camera is from the scene around the
/// middle of the screen, into the staging buffer after the rows.
static bool probe_camera(ID3D11DeviceContext* c, ID3D11Buffer* staging) {
    ID3D11ShaderResourceView* depth = hardware_depth(c);
    if (!depth) {
        return false;
    }
    ComputeState saved;
    save_compute(c, &saved);
    const bool bound = bind_pixel_constants(c, 0);
    if (bound) {
        ID3D11DeviceContext_CSSetShader(c, g_refit_res.probe, nullptr, 0);
        ID3D11DeviceContext_CSSetShaderResources(c, 0, 1, &depth);
        ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 1, &g_refit_res.probe_view, nullptr);
        ID3D11DeviceContext_Dispatch(c, 1, 1, 1);
    }
    restore_compute(c, &saved);
    ID3D11ShaderResourceView_Release(depth);
    if (bound) {
        ID3D11DeviceContext_CopySubresourceRegion(c, (ID3D11Resource*)staging, 0, 4 * 16, 0, 0,
                                                  (ID3D11Resource*)g_refit_res.probe_raw, 0, nullptr);
    }
    return bound;
}

/// At the first lighting draw that reads the map after the zoom was fixed: copies its cb1 rows 11-14 for the CPU,
/// and measures how far the camera is from what it looks at.
static void readback_rows(ID3D11DeviceContext* c) {
    const unsigned slot = g_refit_res.readback_next;
    if (g_refit_res.readback_pending[slot]) {
        return; // the GPU is more than READBACK_SLOTS frames behind: skip a frame
    }
    if (copy_constants(c, false, 1, 11, g_refit_res.readback[slot], 0, 4 * 16, nullptr) == 4 * 16) {
        g_refit_res.readback_probed[slot] = probe_camera(c, g_refit_res.readback[slot]);
        g_refit_res.readback_pending[slot] = true;
        g_refit_res.readback_next = (slot + 1) % READBACK_SLOTS;
    }
}

/// Takes the newest copy that has reached the CPU, without waiting.
static void collect_rows(ID3D11DeviceContext* c) {
    for (unsigned n = 0; n < READBACK_SLOTS; n++) {
        const unsigned slot = (g_refit_res.readback_next + n) % READBACK_SLOTS; // oldest first
        if (!g_refit_res.readback_pending[slot]) {
            continue;
        }
        D3D11_MAPPED_SUBRESOURCE mapped;
        if (FAILED(ID3D11DeviceContext_Map(c, (ID3D11Resource*)g_refit_res.readback[slot], 0, D3D11_MAP_READ,
            D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped))) {
            return; // the later ones are not there either
        }
        memcpy(g_rows, mapped.pData, sizeof g_rows);
        if (g_refit_res.readback_probed[slot]) {
            float distances[PROBE_POINTS];
            memcpy(distances, (const BYTE*)mapped.pData + 4 * 16, sizeof distances);
            g_camera_m = wsmod_shadow_zoom_nearest(distances, PROBE_POINTS);
        }
        ID3D11DeviceContext_Unmap(c, (ID3D11Resource*)g_refit_res.readback[slot], 0);
        g_refit_res.readback_pending[slot] = false;
        g_have_rows = true;
    }
}

/// When the game binds the map to render it, the first time since its lighting last read it: fixes the zoom for this
/// rendering of the map and the lighting that reads it.
static void latch_zoom(ID3D11DeviceContext* c) {
    if (!g_refit || !g_lit_since_latch || !make_refit_objects()) {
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
    g_reach_m = wsmod_shadow_zoom_reach(g_distance_m, g_camera_m, g_reach_m);
    if (!wsmod_shadow_zoom_make(g_rows, g_reach_m, &g_zoom, &reach, &game_reach)) {
        return; // nothing to change, or nothing usable read back
    }
    const float ground_m = fmaxf(wsmod_shadow_zoom_ground_span(g_rows[0], g_rows[2]),
                                 wsmod_shadow_zoom_ground_span(g_rows[1], g_rows[2]));
    ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource*)g_refit_res.zoom, 0, nullptr, &g_zoom, 0, 0);
    g_zoom_on = true;
    const ULONGLONG now = GetTickCount64();
    if (g_log_shadow && now >= g_refit_log_next) {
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
                  (double)(100.0f * ground_m / (float)g_map_size), biases);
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

/// The game's rasterizer state with the depth bias `bias`, made once.
static ID3D11RasterizerState* biased_state(ID3D11RasterizerState* game, const int bias) {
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
    RELEASE(g_biased[slot].game);
    RELEASE(g_biased[slot].ours);
    ID3D11RasterizerState_AddRef(game);
    g_biased[slot].game = game;
    g_biased[slot].bias = bias;
    g_biased[slot].ours = ours;
    return ours;
}

/// At a draw into the map: the game's rasterizer state with a depth bias as much smaller as the map's texels are.
static void zoom_depth_bias(ID3D11DeviceContext* c) {
    ID3D11RasterizerState* game = nullptr;
    ID3D11DeviceContext_RSGetState(c, &game);
    if (!game) {
        return; // the default state: no bias to make smaller
    }
    D3D11_RASTERIZER_DESC desc;
    ID3D11RasterizerState_GetDesc(game, &desc);
    const int bias = wsmod_shadow_zoom_depth_bias(desc.DepthBias, g_zoom.scale);
    if (g_log_shadow) {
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
    g_saved_raster = game; // keeps the reference until after_draw
    g_raster_swapped = true;
}

/// At a draw into the map: the zoomed viewport instead of the game's, for this draw.
static void zoom_viewport(ID3D11DeviceContext* c) {
    if (!g_zoom_on || g_zoom.scale == 1.0f || !g_map_size) {
        return;
    }
    g_saved_viewport_count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DeviceContext_RSGetViewports(c, &g_saved_viewport_count, g_saved_viewports);
    if (!g_saved_viewport_count) {
        return;
    }
    const D3D11_VIEWPORT* game = &g_saved_viewports[0];
    const WSModShadowViewport zoomed = wsmod_shadow_zoom_viewport(&g_zoom, (float)g_map_size, (WSModShadowViewport){
                                                                      .x = game->TopLeftX, .y = game->TopLeftY,
                                                                      .width = game->Width, .height = game->Height,
                                                                  });
    D3D11_VIEWPORT viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    memcpy(viewports, g_saved_viewports, g_saved_viewport_count * sizeof viewports[0]);
    viewports[0].TopLeftX = zoomed.x;
    viewports[0].TopLeftY = zoomed.y;
    viewports[0].Width = zoomed.width;
    viewports[0].Height = zoomed.height;
    ID3D11DeviceContext_RSSetViewports(c, g_saved_viewport_count, viewports);
    g_viewport_swapped = true;
    zoom_depth_bias(c);
}

/// At a lighting draw that reads the map: gives it the game's cb1 with the map rows changed to match the zoom.
static void refit_rows(ID3D11DeviceContext* c) {
    if (!g_zoom_on) {
        return;
    }
    ID3D11Buffer* game = nullptr;
    UINT first = 0;
    UINT count = 0;
    if (g_context1) {
        ID3D11DeviceContext1_PSGetConstantBuffers1(g_context1, 1, 1, &game, &first, &count);
    }
    else {
        ID3D11DeviceContext_PSGetConstantBuffers(c, 1, 1, &game);
    }
    if (!game) {
        return;
    }
    // the compute pass, with the compute stage's state put back after it
    ComputeState saved;
    save_compute(c, &saved);
    ID3D11DeviceContext_CSSetShader(c, g_refit_res.shader, nullptr, 0);
    if (g_context1 && count) {
        ID3D11DeviceContext1_CSSetConstantBuffers1(g_context1, 0, 1, &game, &first, &count);
    }
    else {
        ID3D11DeviceContext_CSSetConstantBuffers(c, 0, 1, &game);
    }
    ID3D11DeviceContext_CSSetConstantBuffers(c, 1, 1, &g_refit_res.zoom);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 1, &g_refit_res.raw_view, nullptr);
    ID3D11DeviceContext_Dispatch(c, 1, 1, 1);
    restore_compute(c, &saved);

    ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g_refit_res.rows, (ID3D11Resource*)g_refit_res.raw);
    ID3D11DeviceContext_PSSetConstantBuffers(c, 1, 1, &g_refit_res.rows);
    g_rows_swapped = true;
    g_saved_rows = game; // keeps the reference until after_draw
    g_saved_rows_first = first;
    g_saved_rows_count = count;
}

// ---------------------------------------------------------------------------------------------------------------
// following the game's draws

/// When the game makes a pixel shader: marks the ones that read a shadow map.
static void pixel_shader_made(ID3D11Device* device, const void* bytecode, const SIZE_T size,
                              ID3D11PixelShader* shader) {
    (void)device;
    if (g_log_shadow && size >= 20) {
        (void)ID3D11PixelShader_SetPrivateData(shader, &CHECKSUM_GUID, 16, (const unsigned char*)bytecode + 4);
    }
    if (!wsmod_shader_scan_compares(bytecode, size)) {
        return;
    }
    const BYTE mark = 1;
    if (SUCCEEDED(ID3D11PixelShader_SetPrivateData(shader, &READS_SHADOW_GUID, sizeof mark, &mark)) &&
        atomic_fetch_add(&g_shadow_shaders, 1) == 0) {
        wsmod_log("shadows: the game made its first pixel shader that reads a shadow map");
    }
}

/// When the game sets its targets: notes whether the depth target is the shadow map, recognising it the first time.
static void before_set_targets(ID3D11DeviceContext* c, const UINT count, ID3D11RenderTargetView* const* targets,
                               ID3D11DepthStencilView* depth) {
    (void)targets;
    if (count == D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL) {
        return; // the depth target stays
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
        D3D11_RESOURCE_DIMENSION dimension;
        ID3D11Resource_GetType(resource, &dimension);
        if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
            D3D11_TEXTURE2D_DESC desc;
            ID3D11Texture2D_GetDesc((ID3D11Texture2D*)resource, &desc);
            if (desc.Format == DXGI_FORMAT_R16_TYPELESS && desc.Width == desc.Height && desc.Width >= MIN_MAP_SIZE) {
                if (!g_shadow_texture) {
                    wsmod_log("shadows: found the shadow map, %ux%u", desc.Width, desc.Height);
                }
                RELEASE(g_shadow_texture);
                ID3D11Resource_AddRef(resource);
                g_shadow_texture = resource;
                g_map_size = desc.Width;
                g_into_map = true;
            }
        }
    }
    ID3D11Resource_Release(resource);
    if (g_into_map) {
        latch_zoom(c);
    }
}

/// With debug_log_shadow, at a draw whose pixel shader is not marked as reading a shadow map: if the map is bound to
/// it anyway, logs the shader once (by checksum) and the slot. The refit zooms the map, so a shader that read it
/// without the lookup the refit corrects would see it wrong. A slot can also hold the map left over from an earlier
/// draw without the shader reading it: tools/frame_map.py names the shader, its disassembly says whether it does.
static void check_other_reader(ID3D11DeviceContext* c, ID3D11PixelShader* shader) {
    if (!g_shadow_texture || !shader || g_other_reader_count == OTHER_READERS) {
        return;
    }
    for (UINT i = 0; i < g_other_reader_count; i++) {
        if (g_other_readers[i] == shader) {
            return;
        }
    }
    ID3D11ShaderResourceView* views[D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT] = {0};
    ID3D11DeviceContext_PSGetShaderResources(c, 0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT, views);
    int slot = -1;
    for (int i = 0; i < D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT; i++) {
        if (!views[i]) {
            continue;
        }
        if (slot < 0) {
            ID3D11Resource* resource = nullptr;
            ID3D11ShaderResourceView_GetResource(views[i], &resource);
            if (resource == g_shadow_texture) {
                slot = i;
            }
            RELEASE(resource);
        }
        ID3D11ShaderResourceView_Release(views[i]);
    }
    if (slot < 0) {
        return;
    }
    g_other_readers[g_other_reader_count++] = shader;
    unsigned char checksum[16] = {0};
    UINT size = sizeof checksum;
    char hex[33] = "unknown";
    if (SUCCEEDED(ID3D11PixelShader_GetPrivateData(shader, &CHECKSUM_GUID, &size, checksum)) &&
        size == sizeof checksum) {
        for (int i = 0; i < 16; i++) {
            snprintf(hex + i * 2, 3, "%02x", checksum[i]);
        }
    }
    wsmod_log("shadows: the map is bound (t%d) to a draw whose pixel shader does not compare: shader %p, checksum %s",
              slot, (void*)shader, hex);
}

/// Whether the bound pixel shader reads a shadow map; returns it (identity only) in `shader`.
static bool reads_shadow(ID3D11DeviceContext* c, ID3D11PixelShader** shader) {
    *shader = nullptr;
    ID3D11DeviceContext_PSGetShader(c, shader, nullptr, nullptr);
    if (!*shader) {
        return false;
    }
    BYTE mark = 0;
    UINT size = sizeof mark;
    const bool marked = SUCCEEDED(ID3D11PixelShader_GetPrivateData(*shader, &READS_SHADOW_GUID, &size, &mark)) &&
        size == sizeof mark;
    ID3D11PixelShader_Release(*shader); // the context keeps it
    return marked;
}

static ID3D11PixelShader* before_draw(ID3D11DeviceContext* c) {
    if (!g_refit && !g_log_shadow) {
        return nullptr;
    }
    // the diagnostic first: it logs what the game bound, not what the refit gives the draw
    if (g_log_shadow) {
        shadow_read(c);
        pass_read(c);
        pass_capture(c);
    }
    if (g_into_map) {
        if (g_refit) {
            zoom_viewport(c);
        }
        return nullptr;
    }
    ID3D11PixelShader* shader = nullptr;
    if (!reads_shadow(c, &shader)) {
        if (g_log_shadow) {
            check_other_reader(c, shader);
        }
        return nullptr;
    }
    if (g_log_shadow) {
        shadow_capture(c, shader);
    }
    if (g_refit && !g_refit_res.broken && g_refit_res.made) {
        if (!g_lit_since_latch) {
            g_lit_since_latch = true;
            readback_rows(c);
        }
        refit_rows(c);
    }
    else if (g_refit) {
        g_lit_since_latch = true; // lets the first rendering of the map make the objects
    }
    return nullptr;
}

/// After a draw: puts back the game's viewport or cb1, if before_draw changed them.
static void after_draw(ID3D11DeviceContext* c) {
    if (g_raster_swapped) {
        ID3D11DeviceContext_RSSetState(c, g_saved_raster);
        RELEASE(g_saved_raster);
        g_saved_raster = nullptr;
        g_raster_swapped = false;
    }
    if (g_viewport_swapped) {
        ID3D11DeviceContext_RSSetViewports(c, g_saved_viewport_count, g_saved_viewports);
        g_viewport_swapped = false;
    }
    if (g_rows_swapped) {
        if (g_context1 && g_saved_rows_count) {
            ID3D11DeviceContext1_PSSetConstantBuffers1(g_context1, 1, 1, &g_saved_rows, &g_saved_rows_first,
                                                       &g_saved_rows_count);
        }
        else {
            ID3D11DeviceContext_PSSetConstantBuffers(c, 1, 1, &g_saved_rows);
        }
        RELEASE(g_saved_rows);
        g_saved_rows = nullptr;
        g_rows_swapped = false;
    }
}

static void device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_device = device; // the game keeps it for as long as it runs
    ID3D11DeviceContext1* context1 = nullptr;
    if (SUCCEEDED(ID3D11DeviceContext_QueryInterface(immediate, &CONTEXT1_IID, (void**)&context1)) && context1) {
        g_context1 = context1;
        ID3D11DeviceContext1_Release(context1); // the same object as the immediate context, which the device keeps
    }
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .pixel_shader_made = pixel_shader_made, .before_draw = before_draw,
        .after_draw = after_draw, .before_set_targets = before_set_targets,
    };

/// Reads the settings and asks to be told about the game's device.
///
/// @param settings  The [shadows] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    bool refit = true;
    uint32_t distance_m = DEFAULT_DISTANCE_M;
    bool log_shadow = false;
    char error[160];
    if (!wsmod_ini_section_flag(settings, "refit", &refit, error, sizeof error) ||
        !wsmod_ini_section_uint(settings, "shadow_distance_m", 0, MAX_DISTANCE_M, &distance_m, error, sizeof error) ||
        !wsmod_ini_section_flag(settings, "debug_log_shadow", &log_shadow, error, sizeof error)) {
        wsmod_log("shadows: [shadows] rejected, nothing changed (%s)", error);
        return;
    }
    g_refit = refit;
    g_distance_m = (float)distance_m;
    g_log_shadow = log_shadow;
    if (!wsmod_d3d11_listen("shadows", &LISTENER)) {
        return;
    }
    char reach[64] = "as far as the game has them";
    if (distance_m) {
        snprintf(reach, sizeof reach, "%u m, further when the camera is zoomed out", distance_m);
    }
    wsmod_log("shadows: %s, shadows reach %s%s", refit ? "refit" : "no refit", reach,
              log_shadow ? ", debug_log_shadow" : "");
}

const WSModFeature wsmod_shadows_feature = {
        .name = "shadows",
        .enabled_by_default = false,
        .description =
        "# Off by default. Sharper sun shadows: the game spreads its one shadow map over far more ground than its\n"
        "# shadows reach, so they come out soft. This fits the map to where shadows are drawn. Cannot be on together\n"
        "# with frame_probe.\n",
        .default_settings =
        "# yes = fit the shadow map to the ground within the shadows' reach: sharper shadows\n"
        "# refit = yes\n"
        "# how far from the camera shadows are drawn, in metres: shorter is sharper (30: about 2.5 times the game's\n"
        "# sharpness, 20: about 3.5 times), but shadows end sooner. Never further than the game draws them (about 45 m;\n"
        "# 0 = that far, about 1.7 times as sharp). 0-60\n"
        "# shadow_distance_m = 30\n"
        "#\n"
        "# for debugging only: these fill the log, leave them off to play\n"
        "# yes = log the shadow constants (the area the map spans, its filter, how far shadows reach) every 10 seconds,\n"
        "# and the constants and depth bias of the draws that render the shadow map every minute\n"
        "# debug_log_shadow = no\n",
        .keys = KEYS,
        .apply = apply,
    };
