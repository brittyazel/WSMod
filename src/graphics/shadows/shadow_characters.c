// shadow_characters - the characters near the player drawn again into a shadow map of their own (see
// shadow_characters.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shadow_characters.h"

#include "near_characters.h"
#include "shader_scan.h"
#include "shadow_cost.h"
#include "shadow_log.h"

#include "../../platform/clock.h"
#include "../../platform/com.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/d3d11/readback.h"
#include "../../platform/log.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHARACTER_MAP_SIZE 4096 // the character map's texels across (32 MB): soft sky-light shading needs no more
// a character's draw binds this much of its bone palette (cb2) or more: rigid pieces such as shoulder pads bind 16
// rows (a few bones); props near the player come along, which the radius keeps to a few
#define CHARACTER_MIN_BONE_ROWS 16
// the characters' shadows from the character map are full this near the player, and gone this far from it
#define FULL_M 5.0f
#define GONE_M 8.0f
// the draws whose shadow passes the player this near are drawn into the character map: past GONE_M by about what a big
// character's limb reaches from the bone it is placed by, so none comes or goes where its shadow shows
#define NEAR_RADIUS_M 11.0f
#define NEAR_SAMPLE_MS 500 // how often the characters' places are read back, at most
// how soon the places are read back again when a pass missed one of the draws kept (the game changed the player's
// detail level, as when the camera is pushed in by a wall)
#define NEAR_RESAMPLE_MS 100
#define NEAR_SAMPLES 1024 // character draws read back from one pass, at most
// each character draw read back: its vertex shader's cb0 rows 0-3, then cb2 rows 2-4 (cb0's only when it is bound
// otherwise than for the draw before: in game the pass has one or two)
#define NEAR_SAMPLE_BYTES (7 * 16)
#define NEAR_KEPT 256 // draws near the player remembered, at most
#define NEAR_BODY_ROWS 128 // a draw that binds this much of its bone palette or more is a body (160-178 bones)
#define NEAR_LOG_MS 5000 // with debug_log_shadow: how often the places are logged, at most
#define NEAR_LOGGED_BODIES 12

// marks a vertex shader whose input is a character's (shader_scan; its value is unused)
static constexpr GUID CHARACTER_VERTEX_GUID = {
        .Data1 = 0x4d8a2f61, .Data2 = 0x9c3e, .Data3 = 0x47b1, .Data4 = {0xa5, 0x0f, 0x2b, 0x71, 0xe8, 0x94, 0x3c, 0xd6}
    };

static bool g_on;
static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1; // for the bone palette's size and the constants' offsets; may be nullptr
static WSModD3D11Constants* g_constants; // reads the game's constants; nullptr: copied directly

/// Copies `bytes` of the constant buffer in one of the vertex shader's slots, from its row `row` (counted from the
/// binding's first constant), into a buffer at `at`; no more than the binding holds. Through d3d11/constants, which
/// reads it as the game's shaders do (a copy of the buffer itself took another version of it with NVIDIA's "Threaded
/// optimization").
///
/// @param c        The immediate context.
/// @param slot     The vertex shader's constant-buffer slot.
/// @param row      The first row copied, counted from the binding's first constant.
/// @param staging  The buffer copied into.
/// @param at       Where in `staging` the copy goes, in bytes.
/// @param bytes    The most bytes copied.
/// @return The bytes copied, 0 if nothing is bound.
static UINT copy_vertex_constants(ID3D11DeviceContext* c, const UINT slot, const UINT row, ID3D11Buffer* staging,
                                  const UINT at, const UINT bytes) {
    return wsmod_d3d11_constants_copy(g_constants, c, g_context1, WSMOD_D3D11_CONSTANTS_VERTEX, slot, row, staging,
                                      at, bytes, nullptr);
}

static struct {
    bool made;
    bool broken;
    ID3D11Texture2D* texture;
    ID3D11DepthStencilView* target;
    ID3D11ShaderResourceView* view;
    float shift[2]; // its window on the map: the map's texel at its corner (whole texels, fixed for a pass)
    bool clear_due; // the lighting read the maps since it was last cleared: cleared when the map is next bound
    bool redraw; // after_draw draws the game's draw into it
    WSModD3D11MarkCache mark; // the last vertex shader into the map and its CHARACTER_VERTEX_GUID mark
} g_chars = {.clear_due = true};

/// Makes the character map (its depth texture, depth target and view) the first time, and clears it.
///
/// @param c  The immediate context, to clear it on.
/// @return False if it could not be made (now or at an earlier call: it is not tried again).
static bool have_character_map(ID3D11DeviceContext* c) {
    if (g_chars.made) {
        return !g_chars.broken;
    }
    g_chars.made = true;
    const D3D11_TEXTURE2D_DESC desc = {
            .Width = CHARACTER_MAP_SIZE, .Height = CHARACTER_MAP_SIZE, .MipLevels = 1, .ArraySize = 1,
            .Format = DXGI_FORMAT_R16_TYPELESS, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE,
        };
    const D3D11_DEPTH_STENCIL_VIEW_DESC target = {
            .Format = DXGI_FORMAT_D16_UNORM, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D,
        };
    const D3D11_SHADER_RESOURCE_VIEW_DESC view = {
            .Format = DXGI_FORMAT_R16_UNORM, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D,
            .Texture2D = {.MipLevels = 1},
        };
    // made without the hook: texture_making would take it for the game's shadow map and make it map_size across
    const bool made = SUCCEEDED(wsmod_d3d11_create_texture_2d(g_device, &desc, nullptr, &g_chars.texture)) &&
        SUCCEEDED(ID3D11Device_CreateDepthStencilView(g_device, (ID3D11Resource*)g_chars.texture, &target,
            &g_chars.target)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)g_chars.texture, &view,
            &g_chars.view));
    if (!made) {
        wsmod_log("shadows: could not make the character map; characters' shadows take sky light only by their height");
        g_chars.broken = true;
        WSMOD_RELEASE(g_chars.view);
        WSMOD_RELEASE(g_chars.target);
        WSMOD_RELEASE(g_chars.texture);
        g_chars.view = nullptr;
        g_chars.target = nullptr;
        g_chars.texture = nullptr;
        return false;
    }
    const float far_depth = wsmod_shadow_filter_far_depth(); // nothing there
    ID3D11DeviceContext_ClearDepthStencilView(c, g_chars.target, D3D11_CLEAR_DEPTH, far_depth, 0);
    g_chars.clear_due = false;
    wsmod_log("shadows: made the character map, %ux%u", CHARACTER_MAP_SIZE, CHARACTER_MAP_SIZE);
    return true;
}

/// When the game binds its map to render it: the character map cleared, once the lighting has read it.
///
/// @param c  The immediate context.
static void character_map_bound(ID3D11DeviceContext* c) {
    if (g_chars.clear_due && g_chars.made && !g_chars.broken) {
        const float far_depth = wsmod_shadow_filter_far_depth(); // nothing there
        ID3D11DeviceContext_ClearDepthStencilView(c, g_chars.target, D3D11_CLEAR_DEPTH, far_depth, 0);
        g_chars.clear_due = false;
    }
}

/// Whether the draw into the map now on `c` is a character's: its vertex shader takes a character's input (marked by
/// wsmod_shadow_characters_vertex_shader_made) and it binds at least CHARACTER_MIN_BONE_ROWS rows of its bone
/// palette (cb2).
///
/// @param c     The context the draw is on: the immediate one, or a deferred one it is recorded on.
/// @param c1    The same context's ID3D11DeviceContext1; nullptr: no draw is a character's (how much of the bone
///              palette is bound cannot be told).
/// @param mark  The context's cache of the last vertex shader and its mark (the immediate context's is g_chars.mark;
///              each recording on another thread has its own).
/// @param rows  Receives how many rows of its bone palette the draw binds (left as it is when the shader is not
///              marked).
/// @return True for a character's draw.
static bool character_draw(ID3D11DeviceContext* c, ID3D11DeviceContext1* c1, WSModD3D11MarkCache* mark, UINT* rows) {
    if (!c1) {
        return false; // how much of the bone palette is bound cannot be told
    }
    ID3D11VertexShader* vertex = nullptr;
    ID3D11DeviceContext_VSGetShader(c, &vertex, nullptr, nullptr);
    BYTE data = 0;
    const bool marked = wsmod_d3d11_mark_cached(mark, (ID3D11DeviceChild*)vertex, &CHARACTER_VERTEX_GUID, &data,
                                                sizeof data);
    WSMOD_RELEASE(vertex); // the context keeps it, and the cache holds a reference of its own
    if (!marked) {
        return false;
    }
    WSModD3D11ConstantBinding bones;
    wsmod_d3d11_constants_get(c, c1, WSMOD_D3D11_CONSTANTS_VERTEX, 2, &bones);
    WSMOD_RELEASE(bones.buffer); // only how much of it is bound is kept
    *rows = bones.count;
    return bones.count >= CHARACTER_MIN_BONE_ROWS;
}

/// After a character's draw into the map: the same draw into the character map, through the same view moved onto the
/// character map's window, then the targets, viewports and scissor rectangles put back. The character map must be made
/// and cleared.
///
/// @param c     The immediate context, or a deferred one the draw was recorded on.
/// @param draw  The draw's call and arguments.
static void character_redraw(ID3D11DeviceContext* c, const WSModD3D11Draw* draw) {
    ID3D11RenderTargetView* targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
    ID3D11DepthStencilView* depth = nullptr;
    ID3D11DeviceContext_OMGetRenderTargets(c, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, targets, &depth);
    D3D11_VIEWPORT viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT viewport_count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DeviceContext_RSGetViewports(c, &viewport_count, viewports);
    D3D11_RECT scissors[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT scissor_count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DeviceContext_RSGetScissorRects(c, &scissor_count, scissors);

    // the viewport as bound (ours, zoomed, or the game's), moved so the window around the player falls on the
    // character map: its texels are the map's
    D3D11_VIEWPORT shrunk[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    for (UINT i = 0; i < viewport_count; i++) {
        shrunk[i] = viewports[i];
        shrunk[i].TopLeftX -= g_chars.shift[0];
        shrunk[i].TopLeftY -= g_chars.shift[1];
    }
    const D3D11_RECT whole = {.right = CHARACTER_MAP_SIZE, .bottom = CHARACTER_MAP_SIZE};
    wsmod_d3d11_set_targets(c, 0, nullptr, g_chars.target);
    ID3D11DeviceContext_RSSetViewports(c, viewport_count, shrunk);
    ID3D11DeviceContext_RSSetScissorRects(c, 1, &whole);
    wsmod_d3d11_redraw(c, draw);

    wsmod_d3d11_set_targets(c, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, targets, depth);
    ID3D11DeviceContext_RSSetViewports(c, viewport_count, viewports);
    ID3D11DeviceContext_RSSetScissorRects(c, scissor_count, scissors);
    for (int i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; i++) {
        WSMOD_RELEASE(targets[i]);
    }
    WSMOD_RELEASE(depth);
}

/// What a draw draws: its index and vertex buffers (identity only) and the call's counts.
typedef struct {
    ID3D11Buffer* index;
    UINT index_offset;
    ID3D11Buffer* vertex;
    UINT vertex_offset;
    WSModD3D11DrawKind kind;
    UINT count;
    UINT first;
    INT base;
} DrawKey;

static struct {
    WSModD3D11Readback* readback; // the copies, for the CPU (one slot)
    int slot; // the readback slot this pass's copies go into, while capturing
    bool broken; // the readback could not be made
    bool capturing; // this pass's character draws are being copied
    ULONGLONG next; // tick count from which the next pass may be copied
    ULONGLONG last; // when the last copy was started
    bool quick_used; // a quick look (NEAR_RESAMPLE_MS) was taken since the last regular one
    ID3D11Buffer* light_buffer; // the cb0 binding last copied this time (identity only), and which draw holds it
    UINT light_first;
    UINT light_at;
    UINT sampled; // character draws copied this time
    DrawKey keys[NEAR_SAMPLES];
    UINT rows[NEAR_SAMPLES]; // how much of the bone palette each binds
    bool copied[NEAR_SAMPLES]; // both its copies were whole
    UINT light_from[NEAR_SAMPLES]; // the draw whose slot holds its cb0 rows
    float rows_used[4][4]; // the lighting's rows when the copy was made
    // what the draws near the player draw, each once, and (this pass) how many draws drew it
    DrawKey kept[NEAR_KEPT];
    UINT kept_seen[NEAR_KEPT];
    UINT kept_count;
    float player[3]; // where the player was at the last copy (view space), if `have_player`
    bool have_player;
    ULONGLONG log_next;
} g_near = {.slot = WSMOD_D3D11_READBACK_NONE};

/// Whether two draws draw the same: the same buffers at the same offsets, and the same call and counts.
///
/// @param a  One draw's key.
/// @param b  The other's.
/// @return True if they match.
static bool same_key(const DrawKey* a, const DrawKey* b) {
    return a->index == b->index && a->index_offset == b->index_offset && a->vertex == b->vertex &&
        a->vertex_offset == b->vertex_offset && a->kind == b->kind && a->count == b->count && a->first == b->first &&
        a->base == b->base;
}

/// What `draw`, being made on `c`, draws: its call and counts, and the index buffer and vertex buffer 0 bound, with
/// their offsets.
///
/// @param c     The context the draw is on.
/// @param draw  The draw's call and arguments.
/// @return Its key (the buffers for identity only, without references).
static DrawKey draw_key(ID3D11DeviceContext* c, const WSModD3D11Draw* draw) {
    DrawKey key = {.kind = draw->kind, .count = draw->count, .first = draw->first, .base = draw->base};
    DXGI_FORMAT format;
    ID3D11DeviceContext_IAGetIndexBuffer(c, &key.index, &format, &key.index_offset);
    WSMOD_RELEASE(key.index); // identity only
    UINT stride = 0;
    ID3D11DeviceContext_IAGetVertexBuffers(c, 0, 1, &key.vertex, &stride, &key.vertex_offset);
    WSMOD_RELEASE(key.vertex);
    return key;
}

/// Whether a character's draw draws what a draw near the player drew, counting it in `seen`. Which of the pass's draws
/// with the same buffers and counts it is does not matter: draws recorded on other threads cannot tell (the pass is
/// shared among them), and telling it only in the passes drawn on the immediate context made a shadow blink each time
/// the places were copied. A character far off that draws the same is drawn into the character map too, where its
/// shadow has faded out.
///
/// @param key   What the draw draws.
/// @param seen  The counts, one for each kept draw: g_near.kept_seen, or a recording's, added to it when it ends.
/// @return True if a kept draw draws the same.
static bool near_key(const DrawKey* key, UINT* seen) {
    for (UINT i = 0; i < g_near.kept_count; i++) {
        if (same_key(&g_near.kept[i], key)) {
            seen[i]++;
            return true;
        }
    }
    return false;
}

/// At a character's draw into the map: copies what places it, while a pass is being copied, and tells whether it is one
/// of the draws near the player.
///
/// @param c     The immediate context.
/// @param rows  How many rows of its bone palette the draw binds.
/// @return True if it draws what one of the draws kept as near the player drew (near_key).
static bool near_draw(ID3D11DeviceContext* c, const UINT rows) {
    const DrawKey key = draw_key(c, wsmod_d3d11_current_draw());
    if (g_near.capturing && g_near.sampled < NEAR_SAMPLES) {
        ID3D11Buffer* staging = wsmod_d3d11_readback_buffer(g_near.readback, g_near.slot);
        const UINT i = g_near.sampled++;
        const UINT at = i * NEAR_SAMPLE_BYTES;
        g_near.keys[i] = key;
        g_near.rows[i] = rows;
        // each copy is a step outside the render pass in DXVK: cb0 (the map's matrix) only when its binding changed
        WSModD3D11ConstantBinding light;
        wsmod_d3d11_constants_get(c, g_context1, WSMOD_D3D11_CONSTANTS_VERTEX, 0, &light);
        WSMOD_RELEASE(light.buffer); // identity only
        bool light_copied = true;
        if (!light.buffer || light.buffer != g_near.light_buffer || light.first != g_near.light_first) {
            light_copied = copy_vertex_constants(c, 0, 0, staging, at, 4 * 16) == 4 * 16;
            g_near.light_buffer = light_copied ? light.buffer : nullptr;
            g_near.light_first = light.first;
            g_near.light_at = i;
        }
        g_near.light_from[i] = g_near.light_at;
        g_near.copied[i] = light_copied &&
            copy_vertex_constants(c, 2, 2, staging, at + 4 * 16, 3 * 16) == 3 * 16;
    }
    return near_key(&key, g_near.kept_seen);
}

/// At the lighting's first draw that reads the map: the pass is over, and its copies, if it made any, are on their way.
///
/// @param c  The immediate context.
static void near_pass_lit(ID3D11DeviceContext* c) {
    if (g_near.capturing) {
        g_near.capturing = false;
        if (g_near.sampled > 0) {
            wsmod_d3d11_readback_end(g_near.readback, c, g_near.slot);
        }
        g_near.next = GetTickCount64() + NEAR_SAMPLE_MS;
    }
}

/// With debug_log_shadow, at most every NEAR_LOG_MS: the player's place and the first bodies in the pass.
///
/// @param views    The bodies' view-space positions.
/// @param indices  Each body's index among the draws copied (for its bone palette's rows).
/// @param bodies   How many bodies.
/// @param player   The player's index among them, or -1.
/// @param draws    How many characters' draws were copied.
/// @param kept      How many draws are kept as near the player.
/// @param camera_m  How far the camera is from what it looks at; 0: unknown.
static void near_log(const float (*views)[3], const UINT* indices, const UINT bodies, const int player,
                     const UINT draws, const UINT kept, const float camera_m) {
    const ULONGLONG now = GetTickCount64();
    if (now < g_near.log_next) {
        return;
    }
    g_near.log_next = now + NEAR_LOG_MS;
    if (player < 0) {
        wsmod_log("shadows: near characters: none of %u bodies is on the screen's middle line (the camera is %.1f m "
                  "from what it looks at); the %u draws kept before stay", bodies, (double)camera_m, kept);
    }
    else {
        const float* p = views[player];
        wsmod_log("shadows: near characters: the player at %.2f %.2f %.2f m (view space; the camera is %.1f m from "
                  "what it looks at), %u of %u characters' draws within %.0f m", (double)p[0], (double)p[1],
                  (double)p[2], (double)camera_m, kept, draws, (double)NEAR_RADIUS_M);
    }
    char line[NEAR_LOGGED_BODIES * 48 + 1] = "";
    size_t used = 0;
    for (UINT b = 0; b < bodies && b < NEAR_LOGGED_BODIES && used < sizeof line; b++) {
        const float* v = views[b];
        const int n = snprintf(line + used, sizeof line - used, " (%.1f %.1f %.1f, %u rows%s)", (double)v[0],
                               (double)v[1], (double)v[2], g_near.rows[indices[b]], (int)b == player ? ", player" : "");
        if (n < 0) {
            break;
        }
        used += (size_t)n;
    }
    wsmod_log("shadows: near characters: %u bodies, the first in the pass:%s", bodies, line);
}

/// If the copies are back: the player's place, and what the draws whose shadow passes it within NEAR_RADIUS_M draw. If
/// no body is the player's, what was kept before stays.
///
/// @param c         The immediate context, to map the staging buffer on.
/// @param camera_m  How far the camera is from what it looks at, for the log; 0: unknown.
static void near_read(ID3D11DeviceContext* c, const float camera_m) {
    D3D11_MAPPED_SUBRESOURCE mapped;
    const int slot = wsmod_d3d11_readback_map(g_near.readback, c, &mapped);
    if (slot == WSMOD_D3D11_READBACK_NONE) {
        return; // none on its way, or still on its way
    }
    static float views[NEAR_SAMPLES][3];
    static bool placed[NEAR_SAMPLES];
    static float body_views[NEAR_SAMPLES][3];
    static UINT body_indices[NEAR_SAMPLES];
    UINT bodies = 0;
    for (UINT i = 0; i < g_near.sampled; i++) {
        float light[4][4];
        float bone[3][4];
        const BYTE* at = (const BYTE*)mapped.pData + i * NEAR_SAMPLE_BYTES;
        memcpy(light, (const BYTE*)mapped.pData + g_near.light_from[i] * NEAR_SAMPLE_BYTES, sizeof light);
        memcpy(bone, at + sizeof light, sizeof bone);
        placed[i] = g_near.copied[i] && wsmod_near_characters_view(light, bone, g_near.rows_used, views[i]);
        if (placed[i] && g_near.rows[i] >= NEAR_BODY_ROWS) {
            memcpy(body_views[bodies], views[i], sizeof views[i]);
            body_indices[bodies++] = i;
        }
    }
    wsmod_d3d11_readback_unmap(g_near.readback, c, slot);

    const int player = wsmod_near_characters_player(body_views, bodies);
    if (player >= 0) {
        const float* centre = body_views[player];
        memcpy(g_near.player, centre, sizeof g_near.player);
        g_near.have_player = true;
        g_near.kept_count = 0;
        for (UINT i = 0; i < g_near.sampled && g_near.kept_count < NEAR_KEPT; i++) {
            if (!placed[i] || !wsmod_near_characters_shades(views[i], centre, g_near.rows_used[2], NEAR_RADIUS_M)) {
                continue;
            }
            bool kept_already = false;
            for (UINT j = 0; j < g_near.kept_count && !kept_already; j++) {
                kept_already = same_key(&g_near.kept[j], &g_near.keys[i]);
            }
            if (!kept_already) {
                g_near.kept[g_near.kept_count] = g_near.keys[i];
                g_near.kept_count++;
            }
        }
    }
    if (wsmod_shadow_log_on()) {
        near_log(body_views, body_indices, bodies, player, g_near.sampled, g_near.kept_count, camera_m);
    }
}

/// When the game binds its map to render it, the first time since the lighting read it: a new pass. Takes in the places
/// copied from an earlier one, if they are back, and starts copying this one's if it is time (or soon after a kept draw
/// went missing).
///
/// @param c      The immediate context.
/// @param place  Where the map is: its rows read back are kept with the copies.
static void near_new_pass(ID3D11DeviceContext* c, const WSModShadowCharactersPlace* place) {
    // a kept draw the last pass did not make: what the player draws changed, so look again soon
    bool missed = false;
    for (UINT i = 0; i < g_near.kept_count; i++) {
        missed = missed || g_near.kept_seen[i] == 0;
    }
    memset(g_near.kept_seen, 0, sizeof g_near.kept_seen);
    if (g_near.broken) {
        return;
    }
    near_read(c, place->camera_m);
    // a quick look at most once between regular ones: a draw the game makes only some frames must not keep it looking
    const ULONGLONG now = GetTickCount64();
    const bool regular = now >= g_near.next;
    const bool quick = !regular && missed && !g_near.quick_used && now >= g_near.last + NEAR_RESAMPLE_MS;
    if (wsmod_d3d11_readback_pending(g_near.readback) || g_near.capturing || !place->rows || (!regular && !quick)) {
        return;
    }
    if (!g_near.readback) {
        g_near.readback = wsmod_d3d11_readback_create_buffers(g_device, NEAR_SAMPLES * NEAR_SAMPLE_BYTES, 1);
        if (!g_near.readback) {
            wsmod_log("shadows: could not make a buffer to read the characters' places into; no character is drawn "
                "into the character map");
            g_near.broken = true;
            return;
        }
    }
    g_near.slot = wsmod_d3d11_readback_begin(g_near.readback);
    if (g_near.slot == WSMOD_D3D11_READBACK_NONE) {
        return;
    }
    memcpy(g_near.rows_used, place->rows, sizeof g_near.rows_used);
    g_near.last = now;
    g_near.quick_used = quick;
    g_near.light_buffer = nullptr;
    g_near.capturing = true;
    g_near.sampled = 0;
}

/// At the start of a pass: places the character map's window on the map, CHARACTER_MAP_SIZE of the map's texels
/// across around the player (around the camera until the player is known), in whole texels so it does not shimmer.
/// Its texels are the map's own: a 16384 map spread over its 218 m makes the window about 54 m across at 1.3 cm a
/// texel, where the whole map shrunk to 4096 was 5 cm a texel and blurred the characters' shadows.
///
/// @param place  Where the map is (after the zoom is fixed: the window is placed in the zoomed map).
static void character_window(const WSModShadowCharactersPlace* place) {
    const float half = CHARACTER_MAP_SIZE / 2.0f;
    const UINT map_size = place->map_size;
    if (!place->rows || !map_size) {
        g_chars.shift[0] = g_chars.shift[1] = map_size / 2.0f - half;
        return;
    }
    const float (*rows)[4] = place->rows;
    const float at[4] = {
            g_near.have_player ? g_near.player[0] : 0, g_near.have_player ? g_near.player[1] : 0,
            g_near.have_player ? g_near.player[2] : 0, 1,
        };
    float uv[2];
    for (int i = 0; i < 2; i++) {
        uv[i] = rows[i][0] * at[0] + rows[i][1] * at[1] + rows[i][2] * at[2] + rows[i][3];
    }
    const WSModShadowZoom* zoom = place->zoom;
    if (zoom) {
        uv[0] = zoom->scale * uv[0] + zoom->offset_u;
        uv[1] = zoom->scale * uv[1] + zoom->offset_v;
    }
    for (int i = 0; i < 2; i++) {
        g_chars.shift[i] = floorf(uv[i] * (float)map_size - half + 0.5f);
    }
}

/// The character map's part of one recording on another thread.
struct WSModShadowCharactersRecording {
    ID3D11DeviceContext1* context1; // the deferred context's, with a reference (for the bone palette's size)
    WSModD3D11MarkCache mark;
    bool redraw; // after_recorded_draw draws the draw into the character map
    UINT seen[NEAR_KEPT]; // how many draws each kept draw's buffers and counts drew, for g_near.kept_seen
    unsigned draws; // drawn into the character map, for the debug log
};

/// Turns it on.
void wsmod_shadow_characters_enable() {
    g_on = true;
}

/// Enabled.
bool wsmod_shadow_characters_on() {
    return g_on;
}

/// Keeps what it is given.
void wsmod_shadow_characters_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1,
                                         WSModD3D11Constants* constants) {
    g_device = device;
    g_context1 = context1;
    g_constants = constants;
}

/// Marks it with CHARACTER_VERTEX_GUID (shader_scan).
void wsmod_shadow_characters_vertex_shader_made(ID3D11VertexShader* shader, const void* bytecode, const SIZE_T size) {
    if ((g_on || wsmod_shadow_log_on()) && wsmod_shader_scan_character_vertex(bytecode, size)) {
        const BYTE mark = 1;
        (void)wsmod_d3d11_mark_set((ID3D11DeviceChild*)shader, &CHARACTER_VERTEX_GUID, &mark, sizeof mark);
    }
}

/// A new pass once the lighting read the map; then made and cleared.
void wsmod_shadow_characters_map_bound(ID3D11DeviceContext* c, const WSModShadowCharactersPlace* place) {
    if (!g_on) {
        return;
    }
    if (g_chars.clear_due) {
        near_new_pass(c, place);
        character_window(place); // after the zoom is fixed: the window is placed in the zoomed map
    }
    if (place->map_size) {
        (void)have_character_map(c); // made now, so it is cleared once a pass from the first
    }
    character_map_bound(c);
}

/// Not while debug_log_cost has it off for the window; timed for it.
void wsmod_shadow_characters_map_draw(ID3D11DeviceContext* c) {
    if (!g_on || g_chars.broken || wsmod_shadow_cost_characters_paused()) {
        return;
    }
    const bool log_cost = wsmod_shadow_cost_on();
    const int64_t start = log_cost ? wsmod_clock_ticks() : 0;
    UINT rows = 0;
    const bool character = character_draw(c, g_context1, &g_chars.mark, &rows);
    g_chars.redraw = character && near_draw(c, rows);
    if (log_cost) {
        wsmod_shadow_cost_add_characters(wsmod_clock_ticks() - start, 0);
    }
}

/// The redraw map_draw asked for.
void wsmod_shadow_characters_after_draw(ID3D11DeviceContext* c, const UINT map_size) {
    if (!g_chars.redraw) {
        return;
    }
    g_chars.redraw = false;
    const bool log_cost = wsmod_shadow_cost_on();
    const int64_t start = log_cost ? wsmod_clock_ticks() : 0;
    if (map_size && have_character_map(c)) {
        character_map_bound(c); // (if the map was bound before the character map was made)
        character_redraw(c, wsmod_d3d11_current_draw());
        wsmod_shadow_log_characters_drawn(1);
    }
    if (log_cost) {
        wsmod_shadow_cost_add_characters(wsmod_clock_ticks() - start, 1);
    }
}

/// The pass's copies sent; cleared at the next binding.
void wsmod_shadow_characters_lit(ID3D11DeviceContext* c) {
    if (g_on) {
        near_pass_lit(c);
    }
    g_chars.clear_due = true;
}

/// Its view only once made; the window always.
WSModShadowFilterCharacters wsmod_shadow_characters_for_filter(const UINT map_size) {
    const bool characters = g_on && g_chars.made && !g_chars.broken && g_near.have_player;
    const WSModShadowFilterCharacters with = {
            .view = characters ? g_chars.view : nullptr,
            .window = {
                    (float)map_size / CHARACTER_MAP_SIZE, -g_chars.shift[0] / CHARACTER_MAP_SIZE,
                    -g_chars.shift[1] / CHARACTER_MAP_SIZE, 0,
                },
            .player = {g_near.player[0], g_near.player[1], g_near.player[2], GONE_M},
            .fade_per_m = 1.0f / (GONE_M - FULL_M),
        };
    return with;
}

/// character_draw, on the immediate context.
bool wsmod_shadow_characters_is_draw(ID3D11DeviceContext* c) {
    UINT rows = 0;
    return character_draw(c, g_context1, &g_chars.mark, &rows);
}

/// g_near.capturing.
bool wsmod_shadow_characters_capturing() {
    return g_near.capturing;
}

/// Only when the map is made and cleared for this pass, and the deferred context has an ID3D11DeviceContext1.
WSModShadowCharactersRecording* wsmod_shadow_characters_recording_begin(ID3D11DeviceContext* deferred,
                                                                        const UINT map_size) {
    if (!g_on || g_chars.broken || wsmod_shadow_cost_characters_paused() || !g_chars.made || g_chars.clear_due ||
        map_size == 0) {
        return nullptr;
    }
    WSModShadowCharactersRecording* recording = calloc(1, sizeof *recording);
    if (!recording) {
        return nullptr;
    }
    recording->context1 = wsmod_d3d11_context1(deferred);
    if (!recording->context1) {
        free(recording);
        return nullptr;
    }
    return recording;
}

/// A character's draw that draws what a kept draw drew.
void wsmod_shadow_characters_recorded_draw(WSModShadowCharactersRecording* recording, ID3D11DeviceContext* c,
                                           const WSModD3D11Draw* draw) {
    if (!recording) {
        return;
    }
    UINT rows = 0;
    if (character_draw(c, recording->context1, &recording->mark, &rows)) {
        const DrawKey key = draw_key(c, draw);
        recording->redraw = near_key(&key, recording->seen);
    }
}

/// The redraw recorded_draw asked for.
void wsmod_shadow_characters_after_recorded_draw(WSModShadowCharactersRecording* recording, ID3D11DeviceContext* c,
                                                 const WSModD3D11Draw* draw) {
    if (recording && recording->redraw) {
        recording->redraw = false;
        character_redraw(c, draw);
        recording->draws++;
    }
}

/// Adds its counts, then frees it.
void wsmod_shadow_characters_recording_end(WSModShadowCharactersRecording* recording) {
    if (!recording) {
        return;
    }
    for (UINT i = 0; i < g_near.kept_count; i++) {
        g_near.kept_seen[i] += recording->seen[i];
    }
    wsmod_shadow_log_characters_drawn(recording->draws);
    wsmod_d3d11_mark_cache_clear(&recording->mark);
    WSMOD_RELEASE(recording->context1);
    free(recording);
}
