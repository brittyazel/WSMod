// shadow_log - the shadows' diagnostic, debug_log_shadow (see shadow_log.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_log.h"

#include "shadow_filter.h"
#include "shadow_zoom.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/d3d11/readback.h"
#include "../../platform/files.h"
#include "../../platform/log.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define SHADOW_ROWS 15 // cb1[0..14]
#define CAMERA_ROWS 17 // cb0[0..16]
#define SHADOW_LOG_MS 10000 // how often, at most
#define PASS_DRAWS 3 // shadow-map draws caught, each with another vertex shader
#define PASS_SLOTS 4 // vertex-shader constant buffers read from each
#define PASS_BYTES 512 // bytes read from each
#define PASS_LOG_MS 60000 // how often the shadow-map draws are caught, at most
#define CENSUS_TRIGGER "wsmod\\dump_shadow_draws" // log every draw of the next shadow pass
#define CENSUS_CHECK_MS 1000 // how often the trigger file is looked for, at most
#define CENSUS_DRAWS 2048 // the most draws logged from one pass
#define CENSUS_SLOTS 4 // the vertex-shader constant buffers whose binding is logged
#define CENSUS_CB1_ROWS 8 // rows of the vertex shader's cb1 read back (the game's are at most 8)
#define CENSUS_CB2_ROWS 3 // and of its cb2 (the bone palette: its first bone)
#define CENSUS_BYTES ((CENSUS_CB1_ROWS + CENSUS_CB2_ROWS) * 16)

// every shader's DXBC checksum, to name one in the log (tools/frame_map.py's way)
static constexpr GUID CHECKSUM_GUID = {
        .Data1 = 0x2f9b6d40, .Data2 = 0x8c17, .Data3 = 0x4e53, .Data4 = {0xb1, 0x0a, 0x64, 0x5e, 0xd2, 0x39, 0x7f, 0x18}
    };

static bool g_on;
static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1; // for constant buffers bound with an offset; nullptr if there is none
static WSModD3D11Constants* g_constants; // reads the game's constants; nullptr: copied directly
static WSModShadowLogHooks g_hooks;
static unsigned g_character_draws; // characters' draws drawn into the character map since the last log

static WSModD3D11Readback* g_shadow_readback; // copies of cb1, then cb0, the CPU can read (one slot)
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
static WSModD3D11Readback* g_pass_readback; // their constants, for the CPU (one slot)
static int g_pass_slot = WSMOD_D3D11_READBACK_NONE; // the slot the draws caught so far are copied into
static bool g_pass_armed; // catch the next shadow-map draws
static ULONGLONG g_pass_next;

// the census: every draw of one shadow pass, when the file CENSUS_TRIGGER is made. Which of the
// draws are characters, by what they bind (how much of the bone palette, cb2) and where they are (cb1, cb2's first
// bone)
typedef struct {
    WSModD3D11Draw call;
    ID3D11VertexShader* vertex; // with a reference, for its checksum when logged
    ID3D11PixelShader* pixel; // the same
    UINT first[CENSUS_SLOTS]; // each slot's first constant and how many are bound (0: the whole buffer)
    UINT count[CENSUS_SLOTS];
    UINT width[CENSUS_SLOTS]; // the buffer's size in bytes; 0: nothing bound
    UINT cb1_bytes; // read back
    UINT cb2_bytes;
    UINT stride; // vertex buffer 0's
    bool character; // drawn into the character map too
} CensusDraw;

static WSModFileSwitch g_census_switch;
static bool g_census_armed; // the next shadow pass is logged
static int g_census_slot = WSMOD_D3D11_READBACK_NONE; // the readback slot its constants are copied into
static CensusDraw g_census[CENSUS_DRAWS];
static UINT g_census_count;
static UINT g_census_seen; // draws in the pass, also those past CENSUS_DRAWS
static WSModD3D11Readback* g_census_readback; // its constants, for the CPU (one slot)

// pixel shaders seen with the map bound that are not marked as reading it, logged (at most
// OTHER_READERS)
#define OTHER_READERS 16
#define CHECKED_SHADERS 1024 // shaders already looked at (identity only)
#define CHECKED_SLOTS 16 // the texture slots looked at: the game uses t0-t15
static ID3D11PixelShader* g_checked_shaders[CHECKED_SHADERS];
static UINT g_other_reader_count;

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

/// Makes a readback of one staging buffer for debug_log_shadow, unless `*readback` already exists. If it cannot,
/// debug_log_shadow is turned off (logged).
///
/// @param readback  The readback, made here if it is nullptr.
/// @param bytes     Its buffer's size, in bytes.
/// @return False if it could not be made.
static bool have_readback(WSModD3D11Readback** readback, const UINT bytes) {
    if (*readback) {
        return true;
    }
    *readback = wsmod_d3d11_readback_create_buffers(g_device, bytes, 1);
    if (*readback) {
        return true;
    }
    wsmod_log("shadows: could not make a buffer to read the constants into; debug_log_shadow is off");
    g_on = false;
    return false;
}

/// When the shadow-map draws caught are all copied: their constants are sent on their way to the CPU, and no more are
/// caught.
///
/// @param c  The immediate context.
static void pass_sent(ID3D11DeviceContext* c) {
    g_pass_armed = false;
    wsmod_d3d11_readback_end(g_pass_readback, c, g_pass_slot);
    g_pass_slot = WSMOD_D3D11_READBACK_NONE;
}

/// At each draw while armed: if it renders into the shadow map with a vertex shader not caught yet, copies its
/// constants and notes its state. Ends when PASS_DRAWS are caught, or at the first draw elsewhere after one was.
///
/// @param c         The immediate context, before one of the game's draws.
/// @param into_map  Whether the game's depth target now is the map.
static void pass_capture(ID3D11DeviceContext* c, const bool into_map) {
    if (!g_pass_armed) {
        return;
    }
    if (!into_map) {
        if (g_pass_count) {
            pass_sent(c);
        }
        return;
    }
    ID3D11VertexShader* vertex = nullptr;
    ID3D11DeviceContext_VSGetShader(c, &vertex, nullptr, nullptr);
    WSMOD_RELEASE(vertex); // only its identity is kept
    for (UINT i = 0; i < g_pass_count; i++) {
        if (g_pass[i].vertex == vertex) {
            return;
        }
    }
    if (g_pass_slot == WSMOD_D3D11_READBACK_NONE) {
        if (!have_readback(&g_pass_readback, PASS_DRAWS * PASS_SLOTS * PASS_BYTES)) {
            return;
        }
        g_pass_slot = wsmod_d3d11_readback_begin(g_pass_readback);
        if (g_pass_slot == WSMOD_D3D11_READBACK_NONE) {
            return;
        }
    }
    ID3D11Buffer* staging = wsmod_d3d11_readback_buffer(g_pass_readback, g_pass_slot);
    PassDraw* draw = &g_pass[g_pass_count];
    const PassDraw fresh = {.vertex = vertex};
    *draw = fresh;
    for (UINT slot = 0; slot < PASS_SLOTS; slot++) {
        draw->bytes[slot] = copy_constants(c, true, slot, 0, staging,
                                           (g_pass_count * PASS_SLOTS + slot) * PASS_BYTES, PASS_BYTES,
                                           &draw->first[slot]);
    }
    g_hooks.game_map_state(c, &draw->raster, &draw->have_raster, &draw->viewport);
    if (++g_pass_count == PASS_DRAWS) {
        pass_sent(c);
    }
}

/// If the shadow-map draws' constants have reached the CPU: logs them.
///
/// @param c  The immediate context, to map the staging buffer on.
static void pass_read(ID3D11DeviceContext* c) {
    D3D11_MAPPED_SUBRESOURCE mapped;
    const int readback_slot = wsmod_d3d11_readback_map(g_pass_readback, c, &mapped);
    if (readback_slot == WSMOD_D3D11_READBACK_NONE) {
        return;
    }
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
    wsmod_d3d11_readback_unmap(g_pass_readback, c, readback_slot);
    g_pass_count = 0;
}

/// When the game binds the map to render it, with debug_log_shadow: if the trigger file is there, deletes it and logs
/// every draw of this pass.
static void census_check() {
    if (g_census_armed || wsmod_d3d11_readback_pending(g_census_readback) ||
        !wsmod_file_switch_triggered(&g_census_switch, GetTickCount64())) {
        return;
    }
    if (!have_readback(&g_census_readback, CENSUS_DRAWS * CENSUS_BYTES)) {
        return;
    }
    g_census_slot = wsmod_d3d11_readback_begin(g_census_readback);
    if (g_census_slot == WSMOD_D3D11_READBACK_NONE) {
        return;
    }
    g_census_armed = true;
    g_census_count = 0;
    g_census_seen = 0;
    g_shadow_next = 0; // and the lighting's constants (the camera's place) as soon as they can be
    wsmod_log("shadows census: logging every draw of this shadow pass");
}

/// Copies at most `rows` rows of the vertex shader's constant-buffer binding in `slot` into the census's staging
/// buffer at `at` (copy_constants).
///
/// @param c     The immediate context.
/// @param slot  The vertex shader's constant-buffer slot; nothing bound there: nothing is copied.
/// @param rows  The most rows copied.
/// @param at    Where in the staging buffer the copy goes, in bytes.
/// @return The bytes copied.
static UINT census_copy(ID3D11DeviceContext* c, const UINT slot, const UINT rows, const UINT at) {
    ID3D11Buffer* staging = wsmod_d3d11_readback_buffer(g_census_readback, g_census_slot);
    return copy_constants(c, true, slot, 0, staging, at, rows * 16, nullptr);
}

/// At each draw while armed: notes a draw into the map. The first draw elsewhere after some ends the census.
///
/// @param c         The immediate context, before one of the game's draws.
/// @param into_map  Whether the game's depth target now is the map.
static void census_capture(ID3D11DeviceContext* c, const bool into_map) {
    if (!g_census_armed) {
        return;
    }
    if (!into_map) {
        if (g_census_seen) {
            g_census_armed = false;
            wsmod_d3d11_readback_end(g_census_readback, c, g_census_slot);
            g_census_slot = WSMOD_D3D11_READBACK_NONE;
        }
        return;
    }
    if (g_census_seen++ >= CENSUS_DRAWS) {
        return;
    }
    CensusDraw* d = &g_census[g_census_count];
    const CensusDraw fresh = {.call = *wsmod_d3d11_current_draw(), .character = g_hooks.is_character(c)};
    *d = fresh;
    ID3D11DeviceContext_VSGetShader(c, &d->vertex, nullptr, nullptr); // keeps the reference
    ID3D11DeviceContext_PSGetShader(c, &d->pixel, nullptr, nullptr);
    ID3D11Buffer* buffers[CENSUS_SLOTS] = {};
    if (g_context1) {
        ID3D11DeviceContext1_VSGetConstantBuffers1(g_context1, 0, CENSUS_SLOTS, buffers, d->first, d->count);
    }
    else {
        ID3D11DeviceContext_VSGetConstantBuffers(c, 0, CENSUS_SLOTS, buffers);
    }
    for (UINT slot = 0; slot < CENSUS_SLOTS; slot++) {
        if (buffers[slot]) {
            D3D11_BUFFER_DESC desc;
            ID3D11Buffer_GetDesc(buffers[slot], &desc);
            d->width[slot] = desc.ByteWidth;
        }
    }
    const UINT at = g_census_count * CENSUS_BYTES;
    d->cb1_bytes = census_copy(c, 1, CENSUS_CB1_ROWS, at);
    d->cb2_bytes = census_copy(c, 2, CENSUS_CB2_ROWS, at + CENSUS_CB1_ROWS * 16);
    for (UINT slot = 0; slot < CENSUS_SLOTS; slot++) {
        WSMOD_RELEASE(buffers[slot]);
    }
    ID3D11Buffer* vertices = nullptr;
    UINT offset = 0;
    ID3D11DeviceContext_IAGetVertexBuffers(c, 0, 1, &vertices, &d->stride, &offset);
    WSMOD_RELEASE(vertices);
    g_census_count++;
}

/// A shader's checksum as hex, from what wsmod_shadow_log_shader_made noted; "unknown" without one.
///
/// @param shader  The shader. May be nullptr.
/// @param hex     Receives the 32 hex digits and a terminator, or "unknown".
static void checksum_hex(ID3D11DeviceChild* shader, char hex[33]) {
    snprintf(hex, 33, "unknown");
    unsigned char checksum[16];
    if (wsmod_d3d11_mark_get(shader, &CHECKSUM_GUID, checksum, sizeof checksum)) {
        for (int i = 0; i < 16; i++) {
            snprintf(hex + i * 2, 3, "%02x", checksum[i]);
        }
    }
}

/// If the census's constants have reached the CPU: logs every draw, one line each.
///
/// @param c  The immediate context, to map the staging buffer on.
static void census_read(ID3D11DeviceContext* c) {
    D3D11_MAPPED_SUBRESOURCE mapped;
    const int readback_slot = wsmod_d3d11_readback_map(g_census_readback, c, &mapped);
    if (readback_slot == WSMOD_D3D11_READBACK_NONE) {
        return;
    }
    static const char* const KINDS[] = {"draw", "indexed", "instanced", "indexed-instanced"};
    wsmod_log("shadows census: %u draws into the map%s; each: call, count, instances, vertex stride, vertex shader, "
              "pixel shader (and 'character' if it is drawn into the character map too), vs cb0-3 as "
              "first+count/buffer bytes, cb1 rows, cb2's first 3 rows", g_census_seen,
              g_census_seen > g_census_count ? " (only the first logged)" : "");
    for (UINT i = 0; i < g_census_count; i++) {
        CensusDraw* d = &g_census[i];
        char vs[33];
        char ps[33];
        checksum_hex((ID3D11DeviceChild*)d->vertex, vs);
        checksum_hex((ID3D11DeviceChild*)d->pixel, ps);
        char line[1024];
        int used = snprintf(line, sizeof line, "%u %s %u x%u s%u vs %s ps %s%s", i, KINDS[d->call.kind],
                            d->call.count, d->call.instances, d->stride, vs, d->pixel ? ps : "none",
                            d->character ? " character" : "");
        for (UINT slot = 0; slot < CENSUS_SLOTS && used > 0 && (size_t)used < sizeof line; slot++) {
            used += snprintf(line + used, sizeof line - (size_t)used, " cb%u %u+%u/%u", slot, d->first[slot],
                             d->count[slot], d->width[slot]);
        }
        const float* rows = (const float*)((const char*)mapped.pData + i * CENSUS_BYTES);
        for (UINT row = 0; row < CENSUS_CB1_ROWS + CENSUS_CB2_ROWS && used > 0 && (size_t)used < sizeof line; row++) {
            const bool cb1 = row < CENSUS_CB1_ROWS;
            if (cb1 ? row * 16 >= d->cb1_bytes : (row - CENSUS_CB1_ROWS) * 16 >= d->cb2_bytes) {
                continue;
            }
            used += snprintf(line + used, sizeof line - (size_t)used, "%s %.4g %.4g %.4g %.4g",
                             row == 0 ? " | cb1" : row == CENSUS_CB1_ROWS ? " | cb2" : " /",
                             (double)rows[row * 4], (double)rows[row * 4 + 1], (double)rows[row * 4 + 2],
                             (double)rows[row * 4 + 3]);
        }
        wsmod_log("shadows census: %s", line);
        WSMOD_RELEASE(d->vertex);
        WSMOD_RELEASE(d->pixel);
    }
    wsmod_d3d11_readback_unmap(g_census_readback, c, readback_slot);
    g_census_count = 0;
}

/// At a draw with a shadow-reading pixel shader: copies its cb1 and cb0 on the GPU, to be read a few draws later, at
/// most every SHADOW_LOG_MS.
///
/// @param c       The immediate context, at the lighting draw.
/// @param shader  The draw's pixel shader, for the log (identity only).
/// @param map     The shadow map, for its size in the log. May be nullptr.
static void shadow_capture(ID3D11DeviceContext* c, ID3D11PixelShader* shader, ID3D11Resource* map) {
    const ULONGLONG now = GetTickCount64();
    if (now < g_shadow_next || !have_readback(&g_shadow_readback, (SHADOW_ROWS + CAMERA_ROWS) * 16)) {
        return;
    }
    const int slot = wsmod_d3d11_readback_begin(g_shadow_readback);
    if (slot == WSMOD_D3D11_READBACK_NONE) {
        return; // the last copy is still on its way
    }
    ID3D11Buffer* staging = wsmod_d3d11_readback_buffer(g_shadow_readback, slot);
    if (copy_constants(c, false, 1, 0, staging, 0, SHADOW_ROWS * 16, nullptr) < SHADOW_ROWS * 16) {
        return;
    }
    g_camera_rows = copy_constants(c, false, 0, 0, staging, SHADOW_ROWS * 16, CAMERA_ROWS * 16, nullptr) / 16;
    wsmod_d3d11_readback_end(g_shadow_readback, c, slot);
    g_shadow_next = now + SHADOW_LOG_MS;
    g_shadow_shader = shader;
    memset(&g_shadow_map, 0, sizeof g_shadow_map);
    if (map) {
        ID3D11Texture2D_GetDesc((ID3D11Texture2D*)map, &g_shadow_map);
    }
}

/// The length of a three-component vector.
///
/// @param v  Its three components.
/// @return Its length.
static float length3(const float* v) {
    return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

/// If the copy has reached the CPU: logs it, and what it means, with the filter's counts since the last log; and arms
/// the catching of the next shadow pass's draws.
///
/// @param c  The immediate context, to map the staging buffer on.
static void shadow_read(ID3D11DeviceContext* c) {
    D3D11_MAPPED_SUBRESOURCE mapped;
    const int slot = wsmod_d3d11_readback_map(g_shadow_readback, c, &mapped);
    if (slot == WSMOD_D3D11_READBACK_NONE) {
        return; // none taken, or still on its way
    }
    float cb[SHADOW_ROWS][4];
    memcpy(cb, mapped.pData, sizeof cb);
    float camera[CAMERA_ROWS][4];
    memcpy(camera, (const char*)mapped.pData + sizeof cb, sizeof camera);
    wsmod_d3d11_readback_unmap(g_shadow_readback, c, slot);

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
    if (!g_pass_armed && !wsmod_d3d11_readback_pending(g_pass_readback) && now >= g_pass_next) {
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
    const WSModShadowFilterCounts filter = wsmod_shadow_filter_take_counts();
    wsmod_log(
        "shadows: the filter, since the last log: %u lighting draws given its shadow, the shadow worked out %u "
        "times, the G-buffer copied %u times, %u characters' draws drawn into the character map",
        filter.draws, filter.shadows, filter.copies, g_character_draws);
    g_character_draws = 0;
}

/// Each shader once, while there is room in g_checked_shaders.
void wsmod_shadow_log_other_reader(ID3D11DeviceContext* c, ID3D11PixelShader* shader, ID3D11Resource* map) {
    if (!g_on || !map || !shader || g_other_reader_count == OTHER_READERS) {
        return;
    }
    // each shader once (its first draw after the map is made): looking at every draw's textures cost more CPU than all
    // the rest of the feature
    const size_t key = ((size_t)shader >> 4) % CHECKED_SHADERS;
    for (size_t probe = 0; probe < CHECKED_SHADERS; probe++) {
        ID3D11PixelShader** at = &g_checked_shaders[(key + probe) % CHECKED_SHADERS];
        if (*at == shader) {
            return;
        }
        if (!*at) {
            *at = shader; // identity only
            break;
        }
        if (probe + 1 == CHECKED_SHADERS) {
            return; // full: no more checks
        }
    }
    ID3D11ShaderResourceView* views[CHECKED_SLOTS] = {};
    ID3D11DeviceContext_PSGetShaderResources(c, 0, CHECKED_SLOTS, views);
    int slot = -1;
    for (int i = 0; i < CHECKED_SLOTS; i++) {
        if (!views[i]) {
            continue;
        }
        if (slot < 0) {
            ID3D11Resource* resource = nullptr;
            ID3D11ShaderResourceView_GetResource(views[i], &resource);
            if (resource == map) {
                slot = i;
            }
            WSMOD_RELEASE(resource);
        }
        ID3D11ShaderResourceView_Release(views[i]);
    }
    if (slot < 0) {
        return;
    }
    g_other_reader_count++;
    char hex[33];
    checksum_hex((ID3D11DeviceChild*)shader, hex);
    wsmod_log("shadows: the map is bound (t%d) to a draw whose pixel shader does not compare: shader %p, checksum %s",
              slot, (void*)shader, hex);
}

/// Turns it on, and looks for the census's trigger file from now on.
void wsmod_shadow_log_enable() {
    g_on = true;
    (void)wsmod_file_switch_init(&g_census_switch, CENSUS_TRIGGER, CENSUS_CHECK_MS); // else: never there
}

/// Enabled, and nothing failed.
bool wsmod_shadow_log_on() {
    return g_on;
}

/// Keeps what it is given.
void wsmod_shadow_log_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1,
                                  WSModD3D11Constants* constants, const WSModShadowLogHooks* hooks) {
    g_device = device;
    g_context1 = context1;
    g_constants = constants;
    g_hooks = *hooks;
}

/// The checksum is DXBC's, the 16 bytes after its magic.
void wsmod_shadow_log_shader_made(ID3D11DeviceChild* shader, const void* bytecode, const SIZE_T size) {
    if (g_on && size >= 20) {
        (void)wsmod_d3d11_mark_set(shader, &CHECKSUM_GUID, (const unsigned char*)bytecode + 4, 16);
    }
}

/// The census's check.
void wsmod_shadow_log_map_bound() {
    if (g_on) {
        census_check();
    }
}

/// The reads first: they log what the game bound, not what the refit gives the draw.
void wsmod_shadow_log_before_draw(ID3D11DeviceContext* c, const bool into_map) {
    if (!g_on) {
        return;
    }
    shadow_read(c);
    pass_read(c);
    pass_capture(c, into_map);
    census_read(c);
    census_capture(c, into_map);
}

/// The lighting's constants, at most every SHADOW_LOG_MS.
void wsmod_shadow_log_lighting(ID3D11DeviceContext* c, ID3D11PixelShader* shader, ID3D11Resource* map) {
    if (g_on) {
        shadow_capture(c, shader, map);
    }
}

/// Adds to the count.
void wsmod_shadow_log_characters_drawn(const unsigned draws) {
    g_character_draws += draws;
}
