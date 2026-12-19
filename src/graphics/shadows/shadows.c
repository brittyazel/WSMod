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
//   - our filter: at the shadowed lighting draws that cover the screen, filter_ps works the shadow out and compose_ps
//     puts it into a copy of the G-buffer texture the draw reads instead of the game's own lookup;
//   - the character map: the characters near the player drawn again into a map of their own, so their shadows also
//     darken the sky's light under a canopy (near_characters finds them);
//   - the blob shadow under each character, made from clear texels as the game makes its texture;
//   - with map_size, the game's map made larger, and with parallel_draws, the same done to recorded draws.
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

#include "blob_shadow.h"
#include "near_characters.h"
#include "options.h"
#include "shader_scan.h"
#include "shadow_zoom.h"
#include "shadows_shaders.h"

#include "../../platform/clock.h"
#include "../../platform/com.h"
#include "../../platform/d3d11/constants.h"
#include "../../platform/d3d11/fence.h"
#include "../../platform/d3d11/gpu_vendor.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/pass_state.h"
#include "../../platform/d3d11/timer.h"
#include "../../platform/files.h"
#include "../../platform/log.h"
#include "../../utils/interval.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SHADOW_ROWS 15 // cb1[0..14]; the rows buffer is SHADOW_ROWS * 16 bytes, a multiple of 16
#define CAMERA_ROWS 17 // cb0[0..16]
#define SHADOW_LOG_MS 10000 // how often, at most
#define PASS_DRAWS 3 // shadow-map draws caught, each with another vertex shader
#define PASS_SLOTS 4 // vertex-shader constant buffers read from each
#define PASS_BYTES 512 // bytes read from each
#define PASS_LOG_MS 60000 // how often the shadow-map draws are caught, at most
#define CENSUS_TRIGGER "wsmod\\dump_shadow_draws" // with debug_log_shadow: log every draw of the next shadow pass
#define CENSUS_CHECK_MS 1000 // how often the trigger file is looked for, at most
#define CENSUS_DRAWS 2048 // the most draws logged from one pass
#define CENSUS_SLOTS 4 // the vertex-shader constant buffers whose binding is logged
#define CENSUS_CB1_ROWS 8 // rows of the vertex shader's cb1 read back (the game's are at most 8)
#define CENSUS_CB2_ROWS 3 // and of its cb2 (the bone palette: its first bone)
#define CENSUS_BYTES ((CENSUS_CB1_ROWS + CENSUS_CB2_ROWS) * 16)
#define MIN_MAP_SIZE 1024
// fixed: chosen in game (2026-12), no longer settings
// how far shadows reach: as far as the game's map's area allows (about 50-70 m), further than the game's 45
// (shadow_zoom cuts it there)
#define SHADOW_DISTANCE_M 100.0f
#define FILTER_RADIUS_M 0.01f // every edge's softness; the 1.5-texel floor decides: as sharp as the map allows
#define PENUMBRA_PER_M 0.005f // the radius grows by this a metre from what casts the shadow: about the sun's
// only shadows cast from at most this far off the surface take sky light: characters' do, tree canopies' do not
#define AMBIENT_HEIGHT_M 3.0f
#define CHARACTER_MAP_SIZE 4096 // the character map's texels across (32 MB): soft sky-light shading needs no more
// a character's draw binds this much of its bone palette (cb2) or more: rigid pieces such as shoulder pads bind 16
// rows (a few bones); props near the player come along, which the radius keeps to a few
#define CHARACTER_MIN_BONE_ROWS 16
#define NEAR_RADIUS_M 6.0f // only characters this near the player are drawn into the character map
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
#define FILTER_MAX_RADIUS_M 0.4f // the filter's radius at most, and how far it looks for what casts a shadow


// marks a pixel shader that reads a shadow map (ID3D11DeviceChild private data; its value is unused)
static constexpr GUID READS_SHADOW_GUID = {
        .Data1 = 0x7c3e81d2, .Data2 = 0x51a4, .Data3 = 0x4f0b, .Data4 = {0x8e, 0x26, 0x9d, 0x13, 0x47, 0xb5, 0xc0, 0x6a}
    };
// with debug_log_shadow: every pixel shader's DXBC checksum, to name one in the log (tools/frame_map.py's way)
static constexpr GUID CHECKSUM_GUID = {
        .Data1 = 0x2f9b6d40, .Data2 = 0x8c17, .Data3 = 0x4e53, .Data4 = {0xb1, 0x0a, 0x64, 0x5e, 0xd2, 0x39, 0x7f, 0x18}
    };
// marks a vertex shader whose input is a character's (shader_scan; its value is unused)
static constexpr GUID CHARACTER_VERTEX_GUID = {
        .Data1 = 0x4d8a2f61, .Data2 = 0x9c3e, .Data3 = 0x47b1, .Data4 = {0xa5, 0x0f, 0x2b, 0x71, 0xe8, 0x94, 0x3c, 0xd6}
    };

// settings, fixed after apply
static bool g_log_shadow;
static float g_ambient; // shadow_darkness_percent / 100: how much of the sky's light a shadow takes away
static bool g_characters; // the character map, when characters' shadows take any sky light
static UINT g_map_wanted; // map_size: the shadow map's texels across, when larger than the game's; 0: the game's
static atomic_uint g_game_map_size; // what the game asked for, when the map was made larger
static unsigned g_filter_counts[3]; // since the last log: draws given the filter's shadow, shadows worked out, copies

static ID3D11Device* g_device;
static ID3D11DeviceContext1* g_context1; // for constant buffers bound with an offset; nullptr if there is none
static WSModD3D11Constants* g_constants; // reads the game's constants; nullptr: copied directly
static atomic_uint g_shadow_shaders; // how many pixel shaders that read a shadow map the game made (for the log)

// only touched by the thread that renders
static ID3D11Resource* g_shadow_texture; // the map, with a reference
static UINT g_map_size; // its width and height, in texels
static bool g_into_map; // the game's depth target now is the map

static ID3D11Buffer* g_shadow_staging; // copies of cb1, then cb0, the CPU can read
static bool g_shadow_pending; // a copy is on its way
static WSModGpuFence g_shadow_fence; // reached once it is there
static ULONGLONG g_shadow_next; // tick count from which the next copy may be taken
static ID3D11PixelShader* g_shadow_shader; // the lighting shader the copy came from (identity only)
static D3D11_TEXTURE2D_DESC g_shadow_map;
static UINT g_camera_rows; // of cb0, copied after cb1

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
static WSModGpuFence g_pass_fence; // reached once they are there
static ULONGLONG g_pass_next;

// ---------------------------------------------------------------------------------------------------------------
// the character map (with shadow_darkness_percent above 0)
//
// The game's shadow map keeps only what is nearest the sun: under a tree's canopy, a character standing in the
// canopy's shadow is not in it at all, and its shadow there could take no sky light. So the draws into the map of the
// characters near the player (see "the characters near the player" below) are drawn a second time into a map of our
// own, which only they are in, through the same view (the viewport moved so that a window of the map's texels around
// the player falls on it, texel for texel: character_window): filter_ps reads it for the shadow that takes sky light.
// A character's draw is one whose vertex shader takes a character's input (shader_scan) and that binds a bone palette
// (CHARACTER_MIN_BONE_ROWS).

static thread_local bool g_making_own; // texture_making leaves our own textures alone

/// The vertex shader the last draw into the map had, with a reference (so its address is not reused while
/// remembered), and whether it takes a character's input: draws in a row mostly share one, and reading its mark takes
/// a lock in DXVK. The immediate context's is g_chars.mark; each recording on another thread has its own.
typedef struct {
    ID3D11VertexShader* last;
    bool marked;
} VertexMark;

static struct {
    bool made;
    bool broken;
    ID3D11Texture2D* texture;
    ID3D11DepthStencilView* target;
    ID3D11ShaderResourceView* view;
    float clear_depth; // the depth it is cleared to: nothing there (the far end, for the game's comparison)
    float shift[2]; // its window on the map: the map's texel at its corner (whole texels, fixed for a pass)
    bool clear_due; // the lighting read the maps since it was last cleared: cleared when the map is next bound
    bool redraw; // after_draw draws the game's draw into it
    VertexMark mark;
    unsigned draws; // since the last debug log
    // with debug_log_cost: off every other 10-second window, to compare the frame with it and without it; and the CPU
    // time it takes (telling characters' draws apart, and drawing them again), in performance-counter ticks
    bool paused;
    LONGLONG cpu_ticks;
    unsigned cpu_draws;
} g_chars = {.clear_depth = 1.0f, .clear_due = true};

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
    g_making_own = true;
    const bool made = SUCCEEDED(ID3D11Device_CreateTexture2D(g_device, &desc, nullptr, &g_chars.texture)) &&
        SUCCEEDED(ID3D11Device_CreateDepthStencilView(g_device, (ID3D11Resource*)g_chars.texture, &target,
            &g_chars.target)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)g_chars.texture, &view,
            &g_chars.view));
    g_making_own = false;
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
    ID3D11DeviceContext_ClearDepthStencilView(c, g_chars.target, D3D11_CLEAR_DEPTH, g_chars.clear_depth, 0);
    g_chars.clear_due = false;
    wsmod_log("shadows: made the character map, %ux%u", CHARACTER_MAP_SIZE, CHARACTER_MAP_SIZE);
    return true;
}

/// When the game binds its map to render it: the character map cleared, once the lighting has read it.
///
/// @param c  The immediate context.
static void character_map_bound(ID3D11DeviceContext* c) {
    if (g_chars.clear_due && g_chars.made && !g_chars.broken) {
        ID3D11DeviceContext_ClearDepthStencilView(c, g_chars.target, D3D11_CLEAR_DEPTH, g_chars.clear_depth, 0);
        g_chars.clear_due = false;
    }
}

/// Whether the draw into the map now on `c` is a character's: its vertex shader takes a character's input (marked by
/// vertex_shader_made) and it binds at least CHARACTER_MIN_BONE_ROWS rows of its bone palette (cb2).
///
/// @param c     The context the draw is on: the immediate one, or a deferred one it is recorded on.
/// @param c1    The same context's ID3D11DeviceContext1; nullptr: no draw is a character's (how much of the bone
///              palette is bound cannot be told).
/// @param mark  The context's cache of the last vertex shader and its mark.
/// @param rows  Receives how many rows of its bone palette the draw binds (left as it is when the shader is not
///              marked).
/// @return True for a character's draw.
static bool character_draw(ID3D11DeviceContext* c, ID3D11DeviceContext1* c1, VertexMark* mark, UINT* rows) {
    if (!c1) {
        return false; // how much of the bone palette is bound cannot be told
    }
    ID3D11VertexShader* vertex = nullptr;
    ID3D11DeviceContext_VSGetShader(c, &vertex, nullptr, nullptr);
    if (!vertex) {
        return false;
    }
    bool marked;
    if (vertex == mark->last) {
        ID3D11VertexShader_Release(vertex); // the context keeps it
        marked = mark->marked;
    }
    else {
        BYTE data = 0;
        UINT size = sizeof data;
        marked = SUCCEEDED(ID3D11VertexShader_GetPrivateData(vertex, &CHARACTER_VERTEX_GUID, &size, &data)) &&
            size == sizeof data;
        WSMOD_RELEASE(mark->last);
        mark->last = vertex; // keeps the reference, so its address is not reused while remembered
        mark->marked = marked;
    }
    if (!marked) {
        return false;
    }
    ID3D11Buffer* bones = nullptr;
    UINT first = 0;
    UINT count = 0;
    ID3D11DeviceContext1_VSGetConstantBuffers1(c1, 2, 1, &bones, &first, &count);
    WSMOD_RELEASE(bones);
    *rows = count;
    return count >= CHARACTER_MIN_BONE_ROWS;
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

// with debug_log_shadow, the census: every draw of one shadow pass, when the file CENSUS_TRIGGER is made. Which of the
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
static bool g_census_pending; // its constants are on their way
static WSModGpuFence g_census_fence; // reached once they are there
static CensusDraw g_census[CENSUS_DRAWS];
static UINT g_census_count;
static UINT g_census_seen; // draws in the pass, also those past CENSUS_DRAWS
static ID3D11Buffer* g_census_staging;

// with debug_log_shadow: pixel shaders seen with the map bound that are not marked as reading it (identity only)
#define OTHER_READERS 16
static ID3D11PixelShader* g_other_readers[OTHER_READERS];
#define CHECKED_SHADERS 1024 // shaders already looked at (identity only)
#define CHECKED_SLOTS 16 // the texture slots looked at: the game uses t0-t15
static ID3D11PixelShader* g_checked_shaders[CHECKED_SHADERS];
static UINT g_other_reader_count;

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

/// Makes a staging buffer for the CPU to read, unless `*buffer` already exists. If it cannot, debug_log_shadow is
/// turned off (logged).
///
/// @param buffer  The buffer, made here if it is nullptr.
/// @param bytes   Its size, in bytes.
/// @return False if it could not be made.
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
///
/// @param c  The immediate context, before one of the game's draws.
static void pass_capture(ID3D11DeviceContext* c) {
    if (!g_pass_armed) {
        return;
    }
    if (!g_into_map) {
        if (g_pass_count) {
            g_pass_armed = false;
            g_pass_pending = true;
            wsmod_gpu_fence_set(&g_pass_fence, c);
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
    if (!make_staging(&g_pass_staging, PASS_DRAWS * PASS_SLOTS * PASS_BYTES)) {
        return;
    }
    PassDraw* draw = &g_pass[g_pass_count];
    const PassDraw fresh = {.vertex = vertex};
    *draw = fresh;
    for (UINT slot = 0; slot < PASS_SLOTS; slot++) {
        draw->bytes[slot] = copy_constants(c, true, slot, 0, g_pass_staging,
                                           (g_pass_count * PASS_SLOTS + slot) * PASS_BYTES, PASS_BYTES,
                                           &draw->first[slot]);
    }
    // the game's own state (ours may be bound for the pass)
    ID3D11RasterizerState* raster = nullptr;
    ID3D11DeviceContext_RSGetState(c, &raster);
    ID3D11RasterizerState* game_raster = g_map_pass.active && g_map_pass.raster_swapped &&
                                         raster == g_map_pass.bound_raster
                                             ? g_map_pass.game_raster
                                             : raster;
    if (game_raster) {
        ID3D11RasterizerState_GetDesc(game_raster, &draw->raster);
        draw->have_raster = true;
    }
    WSMOD_RELEASE(raster);
    UINT viewports = 1;
    ID3D11DeviceContext_RSGetViewports(c, &viewports, &draw->viewport);
    if (g_map_pass.active && g_map_pass.viewport_swapped && g_map_pass.game_viewport_count &&
        memcmp(&draw->viewport, &g_map_pass.bound_viewport, sizeof draw->viewport) == 0) {
        draw->viewport = g_map_pass.game_viewports[0];
    }
    if (++g_pass_count == PASS_DRAWS) {
        g_pass_armed = false;
        g_pass_pending = true;
        wsmod_gpu_fence_set(&g_pass_fence, c);
    }
}

/// If the shadow-map draws' constants have reached the CPU: logs them.
///
/// @param c  The immediate context, to map the staging buffer on.
static void pass_read(ID3D11DeviceContext* c) {
    if (!g_pass_pending || !wsmod_gpu_fence_reached(&g_pass_fence, c)) {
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

/// When the game binds the map to render it, with debug_log_shadow: if the trigger file is there, deletes it and logs
/// every draw of this pass.
static void census_check() {
    if (g_census_armed || g_census_pending || !wsmod_file_switch_triggered(&g_census_switch, GetTickCount64())) {
        return;
    }
    if (!make_staging(&g_census_staging, CENSUS_DRAWS * CENSUS_BYTES)) {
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
    return copy_constants(c, true, slot, 0, g_census_staging, at, rows * 16, nullptr);
}

/// At each draw while armed: notes a draw into the map. The first draw elsewhere after some ends the census.
///
/// @param c  The immediate context, before one of the game's draws.
static void census_capture(ID3D11DeviceContext* c) {
    if (!g_census_armed) {
        return;
    }
    if (!g_into_map) {
        if (g_census_seen) {
            g_census_armed = false;
            g_census_pending = true;
            wsmod_gpu_fence_set(&g_census_fence, c);
        }
        return;
    }
    if (g_census_seen++ >= CENSUS_DRAWS) {
        return;
    }
    CensusDraw* d = &g_census[g_census_count];
    UINT rows = 0;
    const CensusDraw fresh = {
            .call = *wsmod_d3d11_current_draw(), .character = character_draw(c, g_context1, &g_chars.mark, &rows),
        };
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

/// A shader's checksum as hex, from what pixel_shader_made or vertex_shader_made noted; "unknown" without one.
///
/// @param shader  The shader. May be nullptr.
/// @param hex     Receives the 32 hex digits and a terminator, or "unknown".
static void checksum_hex(ID3D11DeviceChild* shader, char hex[33]) {
    snprintf(hex, 33, "unknown");
    unsigned char checksum[16];
    UINT size = sizeof checksum;
    if (shader && SUCCEEDED(ID3D11DeviceChild_GetPrivateData(shader, &CHECKSUM_GUID, &size, checksum)) &&
        size == sizeof checksum) {
        for (int i = 0; i < 16; i++) {
            snprintf(hex + i * 2, 3, "%02x", checksum[i]);
        }
    }
}

/// If the census's constants have reached the CPU: logs every draw, one line each.
///
/// @param c  The immediate context, to map the staging buffer on.
static void census_read(ID3D11DeviceContext* c) {
    if (!g_census_pending || !wsmod_gpu_fence_reached(&g_census_fence, c)) {
        return;
    }
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(ID3D11DeviceContext_Map(c, (ID3D11Resource*)g_census_staging, 0, D3D11_MAP_READ,
        D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped))) {
        return;
    }
    g_census_pending = false;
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
    ID3D11DeviceContext_Unmap(c, (ID3D11Resource*)g_census_staging, 0);
    g_census_count = 0;
}

/// At a draw with a shadow-reading pixel shader: copies its cb1 and cb0 on the GPU, to be read a few draws later, at
/// most every SHADOW_LOG_MS.
///
/// @param c       The immediate context, at the lighting draw.
/// @param shader  The draw's pixel shader, for the log (identity only).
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
    wsmod_gpu_fence_set(&g_shadow_fence, c);
    g_shadow_next = now + SHADOW_LOG_MS;
    g_shadow_shader = shader;
    memset(&g_shadow_map, 0, sizeof g_shadow_map);
    if (g_shadow_texture) {
        ID3D11Texture2D_GetDesc((ID3D11Texture2D*)g_shadow_texture, &g_shadow_map);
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
    if (!g_shadow_pending || !wsmod_gpu_fence_reached(&g_shadow_fence, c)) {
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
    wsmod_log(
        "shadows: the filter, since the last log: %u lighting draws given its shadow, the shadow worked out %u "
        "times, the G-buffer copied %u times, %u characters' draws drawn into the character map",
        g_filter_counts[0], g_filter_counts[1], g_filter_counts[2], g_chars.draws);
    memset(g_filter_counts, 0, sizeof g_filter_counts);
    g_chars.draws = 0;
}

// ---------------------------------------------------------------------------------------------------------------
// GPU time (debug_log_cost)
//
// Timestamps around the game's shadow pass (from the game binding the map to the first draw elsewhere), our filter's
// shadow and its G-buffer copy, and the whole frame (from one shadow pass to the next), read back a few frames later
// without waiting. Every 10 seconds: what each took per frame on average, and its longest.

typedef enum {
    COST_MAP,
    COST_FILTER,
    COST_COPY,
    COST_FRAME,
    COST_KINDS,
} CostKind;

static const char* const COST_NAMES[COST_KINDS] = {
        "the game's shadow pass", "our filter", "the G-buffer copy", "frame"
    };

#define COST_SLOTS 32
#define COST_LOG_MS 10000

static bool g_log_cost;
static WSModGpuTimer* g_cost_timer;
static CostKind g_cost_kinds[COST_SLOTS]; // what each of the timer's slots times
static double g_cost_total_ms[COST_KINDS];
static double g_cost_max_ms[COST_KINDS];
static unsigned g_cost_count[COST_KINDS];
static unsigned g_cost_frames; // shadow passes begun since the last log
static WSModInterval g_cost_interval;
static int g_cost_map_slot = WSMOD_GPU_TIMER_NONE; // the shadow pass being timed
static int g_cost_frame_slot = WSMOD_GPU_TIMER_NONE; // the frame being timed
static bool g_cost_lit = true; // a lighting draw read the map since the last shadow pass began

/// Starts the GPU timing of `kind` (debug_log_cost).
///
/// @param c     The immediate context.
/// @param kind  What is timed.
/// @return The timer's slot, or WSMOD_GPU_TIMER_NONE (off, or the GPU is that far behind).
static int cost_begin(ID3D11DeviceContext* c, const CostKind kind) {
    const int slot = wsmod_gpu_timer_begin(g_cost_timer, c);
    if (slot != WSMOD_GPU_TIMER_NONE) {
        g_cost_kinds[slot] = kind;
    }
    return slot;
}

/// Ends the GPU timing of `slot` (debug_log_cost).
///
/// @param c     The immediate context.
/// @param slot  What cost_begin returned; WSMOD_GPU_TIMER_NONE does nothing.
static void cost_end(ID3D11DeviceContext* c, const int slot) {
    wsmod_gpu_timer_end(g_cost_timer, c, slot);
}

/// wsmod_gpu_timer_collect's callback for a timing the GPU has finished: added to its kind's total, longest and count.
///
/// @param slot  The timer's slot, whose kind cost_begin noted.
/// @param ms    How long it took, in milliseconds.
/// @param user  Unused.
static void cost_timed(const int slot, const double ms, [[maybe_unused]] void* user) {
    const CostKind kind = g_cost_kinds[slot];
    g_cost_total_ms[kind] += ms;
    g_cost_max_ms[kind] = ms > g_cost_max_ms[kind] ? ms : g_cost_max_ms[kind];
    g_cost_count[kind]++;
}

/// Takes the timings that have reached the CPU, and every COST_LOG_MS logs them per frame (and turns the character map
/// off or back on for the next window, to compare).
///
/// @param c  The immediate context.
static void cost_collect(ID3D11DeviceContext* c) {
    wsmod_gpu_timer_collect(g_cost_timer, c, cost_timed, nullptr);
    uint64_t elapsed_ms = 0;
    if (!wsmod_interval_due(&g_cost_interval, GetTickCount64(), COST_LOG_MS, &elapsed_ms)) {
        return;
    }
    if (g_cost_frames && elapsed_ms) {
        char line[768];
        int used = snprintf(line, sizeof line, "shadows: GPU time per frame over %u frames (%.0f a second):",
                            g_cost_frames, g_cost_frames * 1000.0 / (double)elapsed_ms);
        for (int k = 0; k < COST_KINDS && used > 0 && (size_t)used < sizeof line; k++) {
            const unsigned n = g_cost_count[k];
            // the frame's own: its average; the rest may run several times a frame (or not at all): their total over
            // the frames
            const double per_frame = k == COST_FRAME
                                         ? (n ? g_cost_total_ms[k] / n : 0.0)
                                         : g_cost_total_ms[k] / g_cost_frames;
            used += snprintf(line + used, sizeof line - (size_t)used, "%s %s %.3f ms (%u timed, longest %.3f)",
                             k ? ";" : "", COST_NAMES[k], per_frame, n, g_cost_max_ms[k]);
        }
        if (g_characters) {
            const double cpu_ms = wsmod_clock_ms(g_chars.cpu_ticks) / g_cost_frames;
            snprintf(line + used, used > 0 && (size_t)used < sizeof line ? sizeof line - (size_t)used : 0,
                     "; the character map %s: %.1f characters' draws a frame, %.3f ms of CPU a frame",
                     g_chars.paused ? "OFF" : "ON", (double)g_chars.cpu_draws / g_cost_frames, cpu_ms);
        }
        wsmod_log("%s", line);
    }
    if (g_characters) {
        g_chars.paused = !g_chars.paused; // the next window the other way
        g_chars.cpu_ticks = 0;
        g_chars.cpu_draws = 0;
    }
    memset(g_cost_total_ms, 0, sizeof g_cost_total_ms);
    memset(g_cost_max_ms, 0, sizeof g_cost_max_ms);
    memset(g_cost_count, 0, sizeof g_cost_count);
    g_cost_frames = 0;
}

/// When the game binds the map to render it, the first time since a lighting draw read it: a new frame's shadow pass.
/// Ends the last frame's timing and starts the next frame's and the shadow pass's.
///
/// @param c  The immediate context.
static void cost_map_bound(ID3D11DeviceContext* c) {
    if (!g_log_cost || !g_cost_lit) {
        return;
    }
    g_cost_lit = false;
    g_cost_frames++;
    cost_end(c, g_cost_frame_slot);
    g_cost_frame_slot = cost_begin(c, COST_FRAME);
    if (g_cost_map_slot == WSMOD_GPU_TIMER_NONE) {
        g_cost_map_slot = cost_begin(c, COST_MAP);
    }
}

/// Before each of the game's draws (and after recorded ones are played back): the shadow pass's timing ends at the
/// first draw that is not into the map.
///
/// @param c  The immediate context.
static void cost_draw_seen(ID3D11DeviceContext* c) {
    if (g_cost_map_slot != WSMOD_GPU_TIMER_NONE && !g_into_map) {
        cost_end(c, g_cost_map_slot);
        g_cost_map_slot = WSMOD_GPU_TIMER_NONE;
        cost_collect(c);
    }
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
    ID3D11Buffer* readback[READBACK_SLOTS]; // cb1 rows 11-14 and the probe's distances, for the CPU
    bool readback_pending[READBACK_SLOTS];
    WSModGpuFence readback_fence[READBACK_SLOTS]; // each reached once its slot's copies are there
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
static bool g_rows_swapped;
static ID3D11Buffer* g_saved_rows; // the game's cb1, with a reference
static UINT g_saved_rows_first;
static UINT g_saved_rows_count;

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
    for (int i = 0; i < READBACK_SLOTS; i++) {
        WSMOD_RELEASE(g_refit_res.readback[i]);
        g_refit_res.readback[i] = nullptr;
        wsmod_gpu_fence_release(&g_refit_res.readback_fence[i]);
    }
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
    for (int i = 0; made && i < READBACK_SLOTS; i++) {
        made = SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &readback, nullptr, &g_refit_res.readback[i]));
    }
    if (!made) {
        wsmod_log("shadows: could not make the refit's shader or buffers; no refit and no filter");
        g_refit_res.broken = true;
        release_refit_objects();
    }
    return made;
}

/// The compute stage's state our passes change (shader, b0-b1, t0, u0-u1), to put back after them.
typedef struct {
    ID3D11ComputeShader* shader;
    ID3D11Buffer* constants[2];
    UINT first[2];
    UINT count[2];
    ID3D11ShaderResourceView* texture;
    ID3D11UnorderedAccessView* views[2];
} ComputeState;

/// Saves the compute stage's shader, first two constant buffers (with their offsets), first resource and first two
/// UAVs, which the refit and probe passes change.
///
/// @param c  The immediate context.
/// @param s  Receives the state, with references.
static void save_compute(ID3D11DeviceContext* c, ComputeState* s) {
    memset(s, 0, sizeof *s);
    ID3D11DeviceContext_CSGetShader(c, &s->shader, nullptr, nullptr);
    if (g_context1) {
        ID3D11DeviceContext1_CSGetConstantBuffers1(g_context1, 0, 2, s->constants, s->first, s->count);
    }
    else {
        ID3D11DeviceContext_CSGetConstantBuffers(c, 0, 2, s->constants);
    }
    ID3D11DeviceContext_CSGetShaderResources(c, 0, 1, &s->texture);
    ID3D11DeviceContext_CSGetUnorderedAccessViews(c, 0, 2, s->views);
}

/// Unbinds our UAVs, binds back everything save_compute saved, then gives back its references.
///
/// @param c  The immediate context.
/// @param s  What save_compute saved.
static void restore_compute(ID3D11DeviceContext* c, ComputeState* s) {
    ID3D11UnorderedAccessView* const no_views[2] = {nullptr, nullptr};
    ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 2, no_views, nullptr);
    ID3D11DeviceContext_CSSetShader(c, s->shader, nullptr, 0);
    if (g_context1 && (s->count[0] || s->count[1])) {
        ID3D11DeviceContext1_CSSetConstantBuffers1(g_context1, 0, 2, s->constants, s->first, s->count);
    }
    else {
        ID3D11DeviceContext_CSSetConstantBuffers(c, 0, 2, s->constants);
    }
    ID3D11DeviceContext_CSSetShaderResources(c, 0, 1, &s->texture);
    ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 2, s->views, nullptr);
    WSMOD_RELEASE(s->shader);
    WSMOD_RELEASE(s->constants[0]);
    WSMOD_RELEASE(s->constants[1]);
    WSMOD_RELEASE(s->texture);
    WSMOD_RELEASE(s->views[0]);
    WSMOD_RELEASE(s->views[1]);
}

/// Binds the lighting draw's pixel-shader constant buffer `slot` (with its offsets) to the compute stage's b0.
///
/// @param c     The immediate context.
/// @param slot  The pixel-shader slot.
/// @return False if nothing is bound there.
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
    WSMOD_RELEASE(resource);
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

/// At the first lighting draw that reads the map after the zoom was fixed: copies its cb1 rows 11-14 for the CPU into
/// the next readback slot, and measures how far the camera is from what it looks at. Skipped while the slot is still on
/// its way.
///
/// @param c  The immediate context, at the lighting draw.
static void readback_rows(ID3D11DeviceContext* c) {
    const unsigned slot = g_refit_res.readback_next;
    if (g_refit_res.readback_pending[slot]) {
        return; // the GPU is more than READBACK_SLOTS frames behind: skip a frame
    }
    if (copy_constants(c, false, 1, 11, g_refit_res.readback[slot], 0, 4 * 16, nullptr) == 4 * 16) {
        g_refit_res.readback_probed[slot] = probe_camera(c, g_refit_res.readback[slot]);
        g_refit_res.readback_pending[slot] = true;
        wsmod_gpu_fence_set(&g_refit_res.readback_fence[slot], c);
        g_refit_res.readback_next = (slot + 1) % READBACK_SLOTS;
    }
}

/// Takes every copy that has reached the CPU, oldest first, without waiting: the newest is left in g_rows (and its
/// distance in g_camera_m, when probed).
///
/// @param c  The immediate context.
static void collect_rows(ID3D11DeviceContext* c) {
    for (unsigned n = 0; n < READBACK_SLOTS; n++) {
        const unsigned slot = (g_refit_res.readback_next + n) % READBACK_SLOTS; // oldest first
        if (!g_refit_res.readback_pending[slot]) {
            continue;
        }
        if (!wsmod_gpu_fence_reached(&g_refit_res.readback_fence[slot], c)) {
            return; // the later ones are not there either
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

// ---------------------------------------------------------------------------------------------------------------
// the characters near the player (see near_characters.h)
//
// Only those are drawn into the character map: each redraw binds our map and the game's again, which in DXVK ends
// and begins a render pass, and redrawing all ~475 characters' draws a frame made the shadow pass half again as long.
// Every NEAR_SAMPLE_MS, the constants that place each character's draw are copied as it is made (the game refills
// its constant buffers during the pass, so they cannot be read later), and once they reach the CPU, the draws within
// NEAR_RADIUS_M of the player are remembered by what they draw: their buffers and the call's counts, and which of
// the draws with the same ones in the pass it was (two characters can share a mesh). Each frame, a character's draw
// that matches one is drawn into the character map. The others' shadows take sky light by their height only.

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
    ID3D11Buffer* staging;
    bool broken; // the staging buffer could not be made
    bool capturing; // this pass's character draws are being copied
    bool pending; // their copies are on their way
    WSModGpuFence fence; // reached once they are there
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
    // the draws near the player: what each draws, which of the pass's draws with that it is, and (this pass) how many
    // of them have been seen
    DrawKey kept[NEAR_KEPT];
    UINT kept_ordinal[NEAR_KEPT];
    UINT kept_seen[NEAR_KEPT];
    UINT kept_count;
    float player[3]; // where the player was at the last copy (view space), if `have_player`
    bool have_player;
    ULONGLONG log_next;
} g_near;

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

/// At a character's draw into the map: copies what places it, while a pass is being copied, and tells whether it is one
/// of the draws near the player.
///
/// @param c     The immediate context.
/// @param rows  How many rows of its bone palette the draw binds.
/// @return True if it is one of the draws kept as near the player (the same key, and the same place among the pass's
///         draws with that key).
static bool near_draw(ID3D11DeviceContext* c, const UINT rows) {
    const DrawKey key = draw_key(c, wsmod_d3d11_current_draw());
    if (g_near.capturing && g_near.sampled < NEAR_SAMPLES) {
        const UINT i = g_near.sampled++;
        const UINT at = i * NEAR_SAMPLE_BYTES;
        g_near.keys[i] = key;
        g_near.rows[i] = rows;
        // each copy is a step outside the render pass in DXVK: cb0 (the map's matrix) only when its binding changed
        ID3D11Buffer* light = nullptr;
        UINT first = 0;
        UINT count = 0;
        ID3D11DeviceContext1_VSGetConstantBuffers1(g_context1, 0, 1, &light, &first, &count);
        WSMOD_RELEASE(light); // identity only
        bool light_copied = true;
        if (!light || light != g_near.light_buffer || first != g_near.light_first) {
            light_copied = copy_constants(c, true, 0, 0, g_near.staging, at, 4 * 16, nullptr) == 4 * 16;
            g_near.light_buffer = light_copied ? light : nullptr;
            g_near.light_first = first;
            g_near.light_at = i;
        }
        g_near.light_from[i] = g_near.light_at;
        g_near.copied[i] = light_copied &&
            copy_constants(c, true, 2, 2, g_near.staging, at + 4 * 16, 3 * 16, nullptr) == 3 * 16;
    }
    bool is_near = false;
    for (UINT i = 0; i < g_near.kept_count; i++) {
        // every kept draw with the same key counts it, so each knows which of them this is
        if (same_key(&g_near.kept[i], &key) && g_near.kept_seen[i]++ == g_near.kept_ordinal[i]) {
            is_near = true;
        }
    }
    return is_near;
}

/// For a character's draw recorded on another thread: whether it draws what a draw near the player drew, counting it in
/// `seen`. Which of the pass's draws with the same buffers and counts it is cannot be told there (the pass is shared
/// among threads): any of them counts, so a character far off that draws the same mesh the same way is drawn into the
/// character map too.
///
/// @param key   What the draw draws.
/// @param seen  The recording's counts, one for each kept draw, added to g_near.kept_seen when it ends.
/// @return True if a kept draw draws the same.
static bool near_recorded(const DrawKey* key, UINT* seen) {
    bool is_near = false;
    for (UINT i = 0; i < g_near.kept_count; i++) {
        if (same_key(&g_near.kept[i], key)) {
            seen[i]++;
            is_near = true;
        }
    }
    return is_near;
}

/// At the lighting's first draw that reads the map: the pass is over, and its copies are on their way (the fence set
/// after them says when they are there).
///
/// @param c  The immediate context.
static void near_pass_lit(ID3D11DeviceContext* c) {
    if (g_near.capturing) {
        g_near.capturing = false;
        g_near.pending = g_near.sampled > 0;
        wsmod_gpu_fence_set(&g_near.fence, c);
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
/// @param kept     How many draws are kept as near the player.
static void near_log(const float (*views)[3], const UINT* indices, const UINT bodies, const int player,
                     const UINT draws, const UINT kept) {
    const ULONGLONG now = GetTickCount64();
    if (now < g_near.log_next) {
        return;
    }
    g_near.log_next = now + NEAR_LOG_MS;
    if (player < 0) {
        wsmod_log("shadows: near characters: none of %u bodies is on the screen's middle line (the camera is %.1f m "
                  "from what it looks at); the %u draws kept before stay", bodies, (double)g_camera_m, kept);
    }
    else {
        const float* p = views[player];
        wsmod_log("shadows: near characters: the player at %.2f %.2f %.2f m (view space; the camera is %.1f m from "
                  "what it looks at), %u of %u characters' draws within %.0f m", (double)p[0], (double)p[1],
                  (double)p[2], (double)g_camera_m, kept, draws, (double)NEAR_RADIUS_M);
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

/// If the copies are back: the player's place, and the draws within NEAR_RADIUS_M of it kept. If no body is the
/// player's, the draws kept before stay.
///
/// @param c  The immediate context, to map the staging buffer on.
static void near_read(ID3D11DeviceContext* c) {
    if (!wsmod_gpu_fence_reached(&g_near.fence, c)) {
        return; // still on its way
    }
    D3D11_MAPPED_SUBRESOURCE mapped;
    if (FAILED(ID3D11DeviceContext_Map(c, (ID3D11Resource*)g_near.staging, 0, D3D11_MAP_READ,
        D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped))) {
        return; // still on its way
    }
    g_near.pending = false;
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
    ID3D11DeviceContext_Unmap(c, (ID3D11Resource*)g_near.staging, 0);

    const int player = wsmod_near_characters_player(body_views, bodies);
    if (player >= 0) {
        const float* centre = body_views[player];
        memcpy(g_near.player, centre, sizeof g_near.player);
        g_near.have_player = true;
        g_near.kept_count = 0;
        for (UINT i = 0; i < g_near.sampled && g_near.kept_count < NEAR_KEPT; i++) {
            if (!placed[i] || !wsmod_near_characters_within(views[i], centre, NEAR_RADIUS_M)) {
                continue;
            }
            UINT ordinal = 0;
            for (UINT j = 0; j < i; j++) {
                ordinal += same_key(&g_near.keys[j], &g_near.keys[i]) ? 1 : 0;
            }
            g_near.kept[g_near.kept_count] = g_near.keys[i];
            g_near.kept_ordinal[g_near.kept_count++] = ordinal;
        }
    }
    if (g_log_shadow) {
        near_log(body_views, body_indices, bodies, player, g_near.sampled, g_near.kept_count);
    }
}

/// When the game binds its map to render it, the first time since the lighting read it: a new pass. Takes in the places
/// copied from an earlier one, if they are back, and starts copying this one's if it is time (or soon after a kept draw
/// went missing).
///
/// @param c  The immediate context.
static void near_new_pass(ID3D11DeviceContext* c) {
    // a kept draw the last pass did not make: what the player draws changed, so look again soon
    bool missed = false;
    for (UINT i = 0; i < g_near.kept_count; i++) {
        missed = missed || g_near.kept_seen[i] <= g_near.kept_ordinal[i];
    }
    memset(g_near.kept_seen, 0, sizeof g_near.kept_seen);
    if (g_near.broken) {
        return;
    }
    if (g_near.pending) {
        near_read(c);
    }
    // a quick look at most once between regular ones: a draw the game makes only some frames must not keep it looking
    const ULONGLONG now = GetTickCount64();
    const bool regular = now >= g_near.next;
    const bool quick = !regular && missed && !g_near.quick_used && now >= g_near.last + NEAR_RESAMPLE_MS;
    if (g_near.pending || g_near.capturing || !g_have_rows || (!regular && !quick)) {
        return;
    }
    if (!g_near.staging) {
        const D3D11_BUFFER_DESC desc = {
                .ByteWidth = NEAR_SAMPLES * NEAR_SAMPLE_BYTES, .Usage = D3D11_USAGE_STAGING,
                .CPUAccessFlags = D3D11_CPU_ACCESS_READ,
            };
        if (FAILED(ID3D11Device_CreateBuffer(g_device, &desc, nullptr, &g_near.staging))) {
            wsmod_log("shadows: could not make a buffer to read the characters' places into; no character is drawn "
                "into the character map");
            g_near.broken = true;
            return;
        }
    }
    memcpy(g_near.rows_used, g_rows, sizeof g_rows);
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
static void character_window() {
    const float half = CHARACTER_MAP_SIZE / 2.0f;
    if (!g_have_rows || !g_map_size) {
        g_chars.shift[0] = g_chars.shift[1] = g_map_size / 2.0f - half;
        return;
    }
    const float at[4] = {
            g_near.have_player ? g_near.player[0] : 0, g_near.have_player ? g_near.player[1] : 0,
            g_near.have_player ? g_near.player[2] : 0, 1,
        };
    float uv[2];
    for (int i = 0; i < 2; i++) {
        uv[i] = g_rows[i][0] * at[0] + g_rows[i][1] * at[1] + g_rows[i][2] * at[2] + g_rows[i][3];
    }
    if (g_zoom_on) {
        uv[0] = g_zoom.scale * uv[0] + g_zoom.offset_u;
        uv[1] = g_zoom.scale * uv[1] + g_zoom.offset_v;
    }
    for (int i = 0; i < 2; i++) {
        g_chars.shift[i] = floorf(uv[i] * (float)g_map_size - half + 0.5f);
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
    if (g_log_shadow && pass == &g_map_pass) {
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
        return false;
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
    ID3D11DeviceContext_CSSetConstantBuffers(c, 1, 1, g_zoom_on ? &g_refit_res.zoom : &g_refit_res.identity);
    ID3D11UnorderedAccessView* const views[2] = {g_refit_res.raw_view, g_refit_res.unshadowed_view};
    ID3D11DeviceContext_CSSetUnorderedAccessViews(c, 0, 2, views, nullptr);
    ID3D11DeviceContext_Dispatch(c, 1, 1, 1);
    restore_compute(c, &saved);
    ID3D11Buffer_Release(game);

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
    ID3D11Buffer* game = nullptr;
    UINT first = 0;
    UINT count = 0;
    if (g_context1) {
        ID3D11DeviceContext1_PSGetConstantBuffers1(g_context1, 1, 1, &game, &first, &count);
    }
    else {
        ID3D11DeviceContext_PSGetConstantBuffers(c, 1, 1, &game);
    }
    ID3D11DeviceContext_PSSetConstantBuffers(c, 1, 1, &rows);
    g_rows_swapped = true;
    g_saved_rows = game; // keeps the reference until after_draw
    g_saved_rows_first = first;
    g_saved_rows_count = count;
}

// ---------------------------------------------------------------------------------------------------------------
// the filter
//
// The game's shadowed lighting takes its shadow as lerp(its 3x3 lookup, G-buffer t2.z, fade) and leaves the lookup
// out once the fade reaches 1; t2.z is read for nothing else. At a lighting draw that reads the hardware depth and
// covers the whole target, filter_ps (shadows.hlsl) works the shadow out our way, with the game's fade toward t2.z,
// into a texture of ours; compose_ps writes it into the blue channel of a copy of the G-buffer texture; and the
// draw gets that copy as t2, and the cb1 copy whose fade leaves the game's lookup out. The G-buffer is not touched,
// so ssao's alpha in it, written before (ssao listens first), comes along in the copy.
//
// The shadow is worked out again for each new shadow map, and when one of the game's draws may change the scene: one
// that writes depth (the depth texture bound writable and a depth-stencil state that writes it; the game also binds
// it writable for its light volumes' stencil, which writes no depth) or draws into the G-buffer texture. The copy,
// whenever anything binds the G-buffer texture as a target (ssao does, to write its alpha), or the shadow is new.

typedef struct {
    float radius_m;
    float penumbra_per_m;
    float max_radius_m;
    float blocked_sign;
    float ambient;
    float ambient_height_m;
    float characters; // 1: the character map is bound as t11
    float unused;
    float character_window[4]; // the character map's uv from the map's: uv * [0] + ([1], [2])
} FilterSettings; // filter_ps's and compose_ps's cbuffer Filter
// a constant buffer's size must be a multiple of 16 bytes (Windows' D3D11 refuses others; DXVK does not)
static_assert(sizeof(FilterSettings) % 16 == 0, "FilterSettings is a constant buffer: a multiple of 16 bytes");

static struct {
    bool made;
    bool broken;
    ID3D11VertexShader* vertex;
    ID3D11PixelShader* filter;
    ID3D11PixelShader* compose;
    ID3D11Buffer* settings; // FilterSettings; blocked_sign follows the game's sampler
    FilterSettings values; // what it holds
    bool values_set;
    ID3D11BlendState* write_blue;
    ID3D11RasterizerState* raster;
    ID3D11DepthStencilState* no_depth;
    // the game's comparison sampler, and ours: the same with bilinear filtering
    ID3D11SamplerState* game_sampler; // with a reference, so its address is not reused for another
    ID3D11SamplerState* sampler;
    // the game's G-buffer texture, and ours for its size
    ID3D11Resource* gbuffer; // with a reference
    UINT width;
    UINT height;
    ID3D11Texture2D* copy; // the G-buffer texture's copy, with our shadow in its blue
    ID3D11RenderTargetView* copy_target;
    ID3D11ShaderResourceView* copy_view;
    ID3D11Texture2D* shadow; // filter_ps's result, R8G8: the shadow, and the share of the sky light left
    ID3D11RenderTargetView* shadow_target;
    ID3D11ShaderResourceView* shadow_view;
    ID3D11Resource* depth; // the hardware depth the shadow was worked out from (identity only)
    bool shadow_fresh;
    bool copy_fresh;
    // what shadow_fresh and copy_fresh would still be if a frame's end did not clear them (before_present): kept up
    // like them, so a pass that only the frame's end made run is counted (stale_reuses)
    bool shadow_carried;
    bool copy_carried;
    unsigned stale_reuses; // filter passes that would have reused an earlier frame's shadow or copy
    bool depth_target; // the game's depth target now is that depth, writable
    bool gbuffer_target; // the G-buffer texture is one of the game's render targets now
    bool in_passes; // our own OMSetRenderTargets calls are not the game's
} g_filter_res;

static bool g_gbuffer_swapped;
static ID3D11ShaderResourceView* g_saved_gbuffer; // the game's t2, with a reference
static bool g_said_filter;
static bool g_said_no_filter;

/// Makes the filter's shaders, settings buffer and blend, rasterizer and depth states the first time.
///
/// @return False if any of them failed, now or before (logged then).
static bool make_filter_objects() {
    if (g_filter_res.made) {
        return !g_filter_res.broken;
    }
    g_filter_res.made = true;
    const D3D11_BUFFER_DESC settings = {
            .ByteWidth = sizeof(FilterSettings), .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
        };
    D3D11_BLEND_DESC blue = {};
    blue.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_BLUE | D3D11_COLOR_WRITE_ENABLE_ALPHA;
    const D3D11_RASTERIZER_DESC raster = {
            .FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE
        };
    const D3D11_DEPTH_STENCIL_DESC no_depth = {.DepthEnable = FALSE, .DepthFunc = D3D11_COMPARISON_ALWAYS};
    const bool made = SUCCEEDED(ID3D11Device_CreateVertexShader(g_device, shadows_fullscreen_vs,
            sizeof shadows_fullscreen_vs, nullptr,
            &g_filter_res.vertex)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, shadows_filter_ps, sizeof shadows_filter_ps,
            &g_filter_res.filter)) &&
        SUCCEEDED(wsmod_d3d11_create_pixel_shader(g_device, shadows_compose_ps, sizeof shadows_compose_ps,
            &g_filter_res.compose)) &&
        SUCCEEDED(ID3D11Device_CreateBuffer(g_device, &settings, nullptr, &g_filter_res.settings)) &&
        SUCCEEDED(ID3D11Device_CreateBlendState(g_device, &blue, &g_filter_res.write_blue)) &&
        SUCCEEDED(ID3D11Device_CreateRasterizerState(g_device, &raster, &g_filter_res.raster)) &&
        SUCCEEDED(ID3D11Device_CreateDepthStencilState(g_device, &no_depth, &g_filter_res.no_depth));
    if (!made) {
        wsmod_log("shadows: could not make the filter's shaders or states; the game's filter stays");
        g_filter_res.broken = true;
        WSMOD_RELEASE(g_filter_res.vertex);
        WSMOD_RELEASE(g_filter_res.filter);
        WSMOD_RELEASE(g_filter_res.compose);
        WSMOD_RELEASE(g_filter_res.settings);
        WSMOD_RELEASE(g_filter_res.write_blue);
        WSMOD_RELEASE(g_filter_res.raster);
        WSMOD_RELEASE(g_filter_res.no_depth);
        g_filter_res.vertex = nullptr;
        g_filter_res.filter = nullptr;
        g_filter_res.compose = nullptr;
        g_filter_res.settings = nullptr;
        g_filter_res.write_blue = nullptr;
        g_filter_res.raster = nullptr;
        g_filter_res.no_depth = nullptr;
    }
    return made;
}

/// Releases the textures made for the G-buffer at its size (the copy and the shadow), so they are made again for
/// a new G-buffer texture.
static void forget_filter_textures() {
    WSMOD_RELEASE(g_filter_res.gbuffer);
    WSMOD_RELEASE(g_filter_res.copy);
    WSMOD_RELEASE(g_filter_res.copy_target);
    WSMOD_RELEASE(g_filter_res.copy_view);
    WSMOD_RELEASE(g_filter_res.shadow);
    WSMOD_RELEASE(g_filter_res.shadow_target);
    WSMOD_RELEASE(g_filter_res.shadow_view);
    g_filter_res.gbuffer = nullptr;
    g_filter_res.copy = nullptr;
    g_filter_res.copy_target = nullptr;
    g_filter_res.copy_view = nullptr;
    g_filter_res.shadow = nullptr;
    g_filter_res.shadow_target = nullptr;
    g_filter_res.shadow_view = nullptr;
    g_filter_res.shadow_fresh = false;
    g_filter_res.copy_fresh = false;
    g_filter_res.shadow_carried = false;
    g_filter_res.copy_carried = false;
}

/// Our textures for the G-buffer texture behind `view` (the copy, and the R8G8 shadow), made once per texture: those
/// for another texture are released first.
///
/// @param view  The lighting draw's t2.
/// @return False if they cannot be made for it (not a single 2D texture, or making one failed).
static bool have_filter_textures(ID3D11ShaderResourceView* view) {
    ID3D11Resource* resource = nullptr;
    ID3D11ShaderResourceView_GetResource(view, &resource);
    if (!resource) {
        return false;
    }
    if (resource == g_filter_res.gbuffer) {
        ID3D11Resource_Release(resource);
        return g_filter_res.copy_view != nullptr;
    }
    forget_filter_textures();
    g_filter_res.gbuffer = resource; // keeps the reference
    D3D11_RESOURCE_DIMENSION dimension;
    ID3D11Resource_GetType(resource, &dimension);
    if (dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
        return false;
    }
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D_GetDesc((ID3D11Texture2D*)resource, &desc);
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc;
    ID3D11ShaderResourceView_GetDesc(view, &view_desc);
    D3D11_TEXTURE2D_DESC copy = desc;
    copy.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    copy.CPUAccessFlags = 0;
    copy.MiscFlags = 0;
    copy.Usage = D3D11_USAGE_DEFAULT;
    const D3D11_RENDER_TARGET_VIEW_DESC copy_target = {
            .Format = view_desc.Format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D,
        };
    const D3D11_TEXTURE2D_DESC shadow = {
            .Width = desc.Width, .Height = desc.Height, .MipLevels = 1, .ArraySize = 1,
            .Format = DXGI_FORMAT_R8G8_UNORM,
            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
        };
    const bool made = desc.SampleDesc.Count == 1 && desc.ArraySize == 1 &&
        view_desc.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D &&
        SUCCEEDED(ID3D11Device_CreateTexture2D(g_device, &copy, nullptr, &g_filter_res.copy)) &&
        SUCCEEDED(ID3D11Device_CreateRenderTargetView(g_device, (ID3D11Resource*)g_filter_res.copy, &copy_target,
            &g_filter_res.copy_target)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)g_filter_res.copy, &view_desc,
            &g_filter_res.copy_view)) &&
        SUCCEEDED(ID3D11Device_CreateTexture2D(g_device, &shadow, nullptr, &g_filter_res.shadow)) &&
        SUCCEEDED(ID3D11Device_CreateRenderTargetView(g_device, (ID3D11Resource*)g_filter_res.shadow, nullptr,
            &g_filter_res.shadow_target)) &&
        SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_device, (ID3D11Resource*)g_filter_res.shadow, nullptr,
            &g_filter_res.shadow_view));
    if (!made) {
        if (!g_said_no_filter) {
            g_said_no_filter = true;
            wsmod_log("shadows: could not copy the G-buffer texture (%ux%u, format %u, view format %u); the game's "
                      "filter stays", desc.Width, desc.Height, (unsigned)desc.Format, (unsigned)view_desc.Format);
        }
        WSMOD_RELEASE(g_filter_res.copy_view);
        g_filter_res.copy_view = nullptr; // marks the texture as unusable
        return false;
    }
    g_filter_res.width = desc.Width;
    g_filter_res.height = desc.Height;
    return true;
}

/// Our sampler for the game's comparison sampler `game`: the same, with bilinear filtering; and the sign of a blocked
/// comparison into the filter's settings, and the character map's clear depth. Made once per game sampler.
///
/// @param game  The lighting draw's s9.
/// @return False if its comparison is not LESS, LESS_EQUAL, GREATER or GREATER_EQUAL, or ours could not be made.
static bool have_sampler(ID3D11SamplerState* game) {
    if (game == g_filter_res.game_sampler) {
        return g_filter_res.sampler != nullptr;
    }
    WSMOD_RELEASE(g_filter_res.game_sampler);
    WSMOD_RELEASE(g_filter_res.sampler);
    g_filter_res.sampler = nullptr;
    ID3D11SamplerState_AddRef(game);
    g_filter_res.game_sampler = game;
    D3D11_SAMPLER_DESC desc;
    ID3D11SamplerState_GetDesc(game, &desc);
    const D3D11_FILTER game_filter = desc.Filter;
    desc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    const D3D11_COMPARISON_FUNC f = desc.ComparisonFunc;
    const bool passes_below = f == D3D11_COMPARISON_LESS || f == D3D11_COMPARISON_LESS_EQUAL;
    const bool passes_above = f == D3D11_COMPARISON_GREATER || f == D3D11_COMPARISON_GREATER_EQUAL;
    if (!passes_below && !passes_above) {
        wsmod_log("shadows: the game's shadow sampler compares with function %d; the game's filter stays", (int)f);
        return false;
    }
    if (FAILED(ID3D11Device_CreateSamplerState(g_device, &desc, &g_filter_res.sampler))) {
        g_filter_res.sampler = nullptr;
        return false;
    }
    const FilterSettings values = {
            .radius_m = FILTER_RADIUS_M, .penumbra_per_m = PENUMBRA_PER_M, .max_radius_m = FILTER_MAX_RADIUS_M,
            .blocked_sign = passes_below ? 1.0f : -1.0f, .ambient = g_ambient,
            .ambient_height_m = AMBIENT_HEIGHT_M,
        };
    g_filter_res.values = values;
    g_filter_res.values_set = false; // sent with the filter's next passes
    g_chars.clear_depth = passes_below ? 1.0f : 0.0f; // nothing there: further than anything, for the game's comparison
    wsmod_log(
        "shadows: the game's shadow sampler: filter 0x%x, comparison %d, address %d/%d, border %.2f; ours filters "
        "bilinearly", (unsigned)game_filter, (int)f, (int)desc.AddressU, (int)desc.AddressV,
        (double)desc.BorderColor[0]);
    return true;
}

/// At the filter's passes: counts, and logs, a pass that runs only because the frame's end made the shadow or the
/// copy stale (before_present): without that, this lighting draw would have read an earlier frame's.
static void note_stale_reuse() {
    const bool stale = (g_filter_res.shadow_carried && !g_filter_res.shadow_fresh) ||
        (g_filter_res.copy_carried && !g_filter_res.copy_fresh);
    g_filter_res.shadow_carried = false;
    g_filter_res.copy_carried = false;
    if (!stale) {
        return;
    }
    const unsigned count = ++g_filter_res.stale_reuses;
    if (count == 1 || count % 600 == 0) {
        wsmod_log("shadows: the filter would have reused an earlier frame's shadow (%u times so far); worked out "
                  "again", count);
    }
}

/// At the end of each frame (before Present): the filter's shadow and copy are worked out again for the next frame,
/// even if no draw into the scene was seen, so a lighting draw never reads an earlier frame's.
///
/// @param swap_chain  Unused.
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    g_filter_res.shadow_carried = g_filter_res.shadow_fresh;
    g_filter_res.copy_carried = g_filter_res.copy_fresh;
    g_filter_res.shadow_fresh = false;
    g_filter_res.copy_fresh = false;
}

/// The pixel-shader slots the filter's passes bind their own objects in: b1-b2, t10-t11 and s10.
static const WSModD3D11PassSlots FILTER_SLOTS = {
        .constants = {.first = 1, .count = 2}, .textures = {.first = 10, .count = 2},
        .samplers = {.first = 10, .count = 1},
    };

/// The filter's passes, as needed: the shadow (from the lighting's own cb0, t2, t3 and t9, still bound, and our cb1
/// copy), then the copy of the G-buffer texture with it in its blue. The pipeline's state is put back.
///
/// @param c  The immediate context, at the lighting draw.
static void run_filter_passes(ID3D11DeviceContext* c) {
    g_filter_res.in_passes = true;
    WSModD3D11PassState saved;
    wsmod_d3d11_pass_state_save(c, g_context1, &FILTER_SLOTS, &saved);
    constexpr FLOAT no_factor[4] = {};
    const D3D11_VIEWPORT viewport = {
            .Width = (FLOAT)g_filter_res.width, .Height = (FLOAT)g_filter_res.height, .MaxDepth = 1.0f,
        };
    ID3D11Buffer* const constants[2] = {g_refit_res.rows, g_filter_res.settings};
    ID3D11DeviceContext_IASetInputLayout(c, nullptr);
    ID3D11DeviceContext_IASetPrimitiveTopology(c, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_VSSetShader(c, g_filter_res.vertex, nullptr, 0);
    ID3D11DeviceContext_GSSetShader(c, nullptr, nullptr, 0);
    ID3D11DeviceContext_HSSetShader(c, nullptr, nullptr, 0);
    ID3D11DeviceContext_DSSetShader(c, nullptr, nullptr, 0);
    ID3D11DeviceContext_RSSetState(c, g_filter_res.raster);
    ID3D11DeviceContext_RSSetViewports(c, 1, &viewport);
    ID3D11DeviceContext_OMSetDepthStencilState(c, g_filter_res.no_depth, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(c, 1, 2, constants);
    ID3D11DeviceContext_PSSetSamplers(c, 10, 1, &g_filter_res.sampler);
    const bool characters = g_characters && g_chars.made && !g_chars.broken;
    const float window[4] = {
            (float)g_map_size / CHARACTER_MAP_SIZE, -g_chars.shift[0] / CHARACTER_MAP_SIZE,
            -g_chars.shift[1] / CHARACTER_MAP_SIZE, 0,
        };
    if (!g_filter_res.values_set || (g_filter_res.values.characters > 0) != characters ||
        memcmp(window, g_filter_res.values.character_window, sizeof window) != 0) {
        g_filter_res.values.characters = characters ? 1.0f : 0.0f;
        memcpy(g_filter_res.values.character_window, window, sizeof window);
        ID3D11DeviceContext_UpdateSubresource(c, (ID3D11Resource*)g_filter_res.settings, 0, nullptr,
                                              &g_filter_res.values, 0, 0);
        g_filter_res.values_set = true;
    }
    if (characters) {
        ID3D11DeviceContext_PSSetShaderResources(c, 11, 1, &g_chars.view);
    }

    note_stale_reuse();
    if (!g_filter_res.shadow_fresh) {
        const int timing = cost_begin(c, COST_FILTER);
        ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g_filter_res.shadow_target, nullptr);
        ID3D11DeviceContext_OMSetBlendState(c, nullptr, no_factor, 0xffffffff);
        ID3D11DeviceContext_PSSetShader(c, g_filter_res.filter, nullptr, 0);
        wsmod_d3d11_draw(c, 3, 0);
        g_filter_res.shadow_fresh = true;
        g_filter_res.copy_fresh = false;
        g_filter_res.shadow_carried = false;
        g_filter_res.copy_carried = false;
        g_filter_counts[1]++;
        cost_end(c, timing);
    }
    if (!g_filter_res.copy_fresh) {
        const int timing = cost_begin(c, COST_COPY);
        ID3D11RenderTargetView* const none = nullptr;
        ID3D11DeviceContext_OMSetRenderTargets(c, 1, &none, nullptr);
        ID3D11DeviceContext_CopyResource(c, (ID3D11Resource*)g_filter_res.copy, g_filter_res.gbuffer);
        ID3D11DeviceContext_OMSetRenderTargets(c, 1, &g_filter_res.copy_target, nullptr);
        ID3D11DeviceContext_OMSetBlendState(c, g_filter_res.write_blue, no_factor, 0xffffffff);
        ID3D11DeviceContext_PSSetShaderResources(c, 10, 1, &g_filter_res.shadow_view);
        ID3D11DeviceContext_PSSetShader(c, g_filter_res.compose, nullptr, 0);
        wsmod_d3d11_draw(c, 3, 0);
        g_filter_res.copy_fresh = true;
        g_filter_res.copy_carried = false;
        g_filter_counts[2]++;
        cost_end(c, timing);
    }
    wsmod_d3d11_pass_state_restore(c, g_context1, &saved);
    g_filter_res.in_passes = false;
}

/// Whether the draw's first viewport covers a `width` x `height` target (the game's are offset by half a pixel).
///
/// @param c       The immediate context.
/// @param width   The target's width, in pixels.
/// @param height  Its height.
/// @return True if it does, to within a pixel.
static bool covers(ID3D11DeviceContext* c, const UINT width, const UINT height) {
    D3D11_VIEWPORT viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DeviceContext_RSGetViewports(c, &count, viewports);
    return count >= 1 && fabsf(viewports[0].TopLeftX) <= 1 && fabsf(viewports[0].TopLeftY) <= 1 &&
        fabsf(viewports[0].Width - (float)width) <= 1 && fabsf(viewports[0].Height - (float)height) <= 1;
}

/// At a lighting draw that reads the map, after make_rows: if it reads the hardware depth and lights the whole target,
/// works out the shadow (as needed) and gives the draw the G-buffer copy that holds it.
///
/// @param c  The immediate context, at the lighting draw.
/// @return True if the draw now reads our shadow: it must get g_refit_res.unshadowed as its cb1.
static bool filter_draw(ID3D11DeviceContext* c) {
    if (!make_filter_objects()) {
        return false;
    }
    ID3D11ShaderResourceView* gbuffer = nullptr;
    ID3D11ShaderResourceView* map = nullptr;
    ID3D11SamplerState* sampler = nullptr;
    ID3D11ShaderResourceView* depth = hardware_depth(c);
    ID3D11DeviceContext_PSGetShaderResources(c, 2, 1, &gbuffer);
    ID3D11DeviceContext_PSGetShaderResources(c, 9, 1, &map);
    ID3D11DeviceContext_PSGetSamplers(c, 9, 1, &sampler);
    bool filtered = false;
    if (depth && gbuffer && map && sampler && have_filter_textures(gbuffer) &&
        covers(c, g_filter_res.width, g_filter_res.height) && have_sampler(sampler)) {
        ID3D11Resource* depth_resource = nullptr;
        ID3D11ShaderResourceView_GetResource(depth, &depth_resource);
        if (depth_resource != g_filter_res.depth) {
            g_filter_res.depth = depth_resource; // identity only
            g_filter_res.shadow_fresh = false;
            g_filter_res.shadow_carried = false;
        }
        WSMOD_RELEASE(depth_resource);
        run_filter_passes(c);
        ID3D11DeviceContext_PSSetShaderResources(c, 2, 1, &g_filter_res.copy_view);
        g_saved_gbuffer = gbuffer; // keeps the reference until after_draw
        gbuffer = nullptr;
        g_gbuffer_swapped = true;
        filtered = true;
        g_filter_counts[0]++;
        if (!g_said_filter) {
            g_said_filter = true;
            wsmod_log("shadows: filtering the sun's shadows at %ux%u (radius %.0f cm, %.1f cm more a metre from what "
                      "casts them, at most %.0f cm)", g_filter_res.width, g_filter_res.height,
                      (double)(FILTER_RADIUS_M * 100), (double)(PENUMBRA_PER_M * 100),
                      (double)(FILTER_MAX_RADIUS_M * 100));
        }
    }
    WSMOD_RELEASE(depth);
    WSMOD_RELEASE(gbuffer);
    WSMOD_RELEASE(map);
    WSMOD_RELEASE(sampler);
    return filtered;
}

/// When anything sets render targets: notes whether the game's draws now write the scene's depth or the G-buffer
/// texture, and makes the copy stale if the G-buffer texture is bound (ssao writes its alpha this way).
///
/// @param count    How many render targets.
/// @param targets  The render targets. May be nullptr.
/// @param depth    The depth target. May be nullptr.
static void filter_targets_set(const UINT count, ID3D11RenderTargetView* const* targets,
                               ID3D11DepthStencilView* depth) {
    if (g_filter_res.in_passes) {
        return;
    }
    g_filter_res.depth_target = false;
    if (depth && g_filter_res.depth) {
        ID3D11Resource* resource = nullptr;
        ID3D11DepthStencilView_GetResource(depth, &resource);
        if (resource == g_filter_res.depth) {
            D3D11_DEPTH_STENCIL_VIEW_DESC desc;
            ID3D11DepthStencilView_GetDesc(depth, &desc);
            g_filter_res.depth_target = !(desc.Flags & D3D11_DSV_READ_ONLY_DEPTH);
        }
        WSMOD_RELEASE(resource);
    }
    g_filter_res.gbuffer_target = false;
    for (UINT i = 0; targets && g_filter_res.gbuffer && i < count && i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT &&
         !g_filter_res.gbuffer_target; i++) {
        if (targets[i]) {
            ID3D11Resource* resource = nullptr;
            ID3D11RenderTargetView_GetResource(targets[i], &resource);
            g_filter_res.gbuffer_target = resource == g_filter_res.gbuffer;
            WSMOD_RELEASE(resource);
        }
    }
    if (g_filter_res.gbuffer_target) {
        g_filter_res.copy_fresh = false;
        g_filter_res.copy_carried = false;
    }
}

static ID3D11DepthStencilState* g_last_depth_state; // the last state looked at, with a reference
static bool g_last_depth_writes;

/// Before each of the game's draws (and after recorded ones are played back): the shadow is stale if the draw may
/// change the scene.
///
/// @param c  The immediate context.
static void filter_draw_seen(ID3D11DeviceContext* c) {
    if ((!g_filter_res.shadow_fresh && !g_filter_res.shadow_carried) ||
        (!g_filter_res.depth_target && !g_filter_res.gbuffer_target)) {
        return;
    }
    bool writes = g_filter_res.gbuffer_target;
    if (!writes) {
        ID3D11DepthStencilState* state = nullptr;
        UINT stencil_ref = 0;
        ID3D11DeviceContext_OMGetDepthStencilState(c, &state, &stencil_ref);
        if (!state) {
            writes = true; // the default state writes depth
        }
        else if (state == g_last_depth_state) {
            writes = g_last_depth_writes;
            ID3D11DepthStencilState_Release(state);
        }
        else {
            D3D11_DEPTH_STENCIL_DESC desc;
            ID3D11DepthStencilState_GetDesc(state, &desc);
            writes = desc.DepthEnable && desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL;
            WSMOD_RELEASE(g_last_depth_state);
            g_last_depth_state = state; // keeps the reference, so its address is not reused while remembered
            g_last_depth_writes = writes;
        }
    }
    if (writes) {
        g_filter_res.shadow_fresh = false;
        g_filter_res.shadow_carried = false;
    }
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

/// When the game makes a vertex shader: marks the ones that take a character's input, and with debug_log_shadow notes
/// its checksum, to name it in the census.
///
/// @param device    Unused.
/// @param bytecode  Its DXBC bytecode.
/// @param size      Its size in bytes.
/// @param shader    The shader made.
static void vertex_shader_made([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                               ID3D11VertexShader* shader) {
    if (g_log_shadow && size >= 20) {
        (void)ID3D11VertexShader_SetPrivateData(shader, &CHECKSUM_GUID, 16, (const unsigned char*)bytecode + 4);
    }
    if ((g_characters || g_log_shadow) && wsmod_shader_scan_character_vertex(bytecode, size)) {
        const BYTE mark = 1;
        (void)ID3D11VertexShader_SetPrivateData(shader, &CHARACTER_VERTEX_GUID, sizeof mark, &mark);
    }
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
    filter_targets_set(count, targets, depth);
    if (g_filter_res.in_passes) {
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
        D3D11_RESOURCE_DIMENSION dimension;
        ID3D11Resource_GetType(resource, &dimension);
        if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
            D3D11_TEXTURE2D_DESC desc;
            ID3D11Texture2D_GetDesc((ID3D11Texture2D*)resource, &desc);
            if (desc.Format == DXGI_FORMAT_R16_TYPELESS && desc.Width == desc.Height && desc.Width >= MIN_MAP_SIZE) {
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
    }
    ID3D11Resource_Release(resource);
    if (g_into_map) {
        if (g_log_shadow) {
            census_check();
        }
        cost_map_bound(c);
        g_filter_res.shadow_fresh = false; // a new map: the filter's shadow is worked out again
        g_filter_res.shadow_carried = false;
        latch_zoom(c);
        if (g_characters) {
            if (g_chars.clear_due) {
                near_new_pass(c);
                character_window(); // after latch_zoom: the window is placed in the zoomed map
            }
            if (g_map_size) {
                (void)have_character_map(c); // made now, so it is cleared once a pass from the first
            }
            character_map_bound(c);
        }
    }
}

/// With debug_log_shadow, at a draw whose pixel shader is not marked as reading a shadow map: if the map is bound to it
/// anyway, logs the shader once (by checksum) and the slot. The refit zooms the map, so a shader that read it without
/// the lookup the refit corrects would see it wrong. A slot can also hold the map left over from an earlier draw
/// without the shader reading it: tools/frame_map.py names the shader, its disassembly says whether it does.
///
/// @param c       The immediate context.
/// @param shader  The draw's pixel shader. May be nullptr.
static void check_other_reader(ID3D11DeviceContext* c, ID3D11PixelShader* shader) {
    if (!g_shadow_texture || !shader || g_other_reader_count == OTHER_READERS) {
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
            if (resource == g_shadow_texture) {
                slot = i;
            }
            WSMOD_RELEASE(resource);
        }
        ID3D11ShaderResourceView_Release(views[i]);
    }
    if (slot < 0) {
        return;
    }
    g_other_readers[g_other_reader_count++] = shader;
    unsigned char checksum[16] = {};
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

// reads_shadow's answer for the last shader it looked at
static ID3D11PixelShader* g_last_shader; // the shader the last draw had, with a reference (so its address is not
static bool g_last_marked; // reused by another while it is remembered), and whether it reads a shadow map

/// Whether the draw's pixel shader reads a shadow map (marked by pixel_shader_made when the game made it). The last
/// shader's answer is kept, as draws in a row mostly share one.
///
/// @param c       The immediate context.
/// @param shader  Receives the bound pixel shader, identity only (g_last_shader keeps the reference); nullptr if none.
/// @return True if it is marked.
static bool reads_shadow(ID3D11DeviceContext* c, ID3D11PixelShader** shader) {
    *shader = nullptr;
    ID3D11DeviceContext_PSGetShader(c, shader, nullptr, nullptr);
    if (!*shader) {
        return false;
    }
    // draws in a row mostly share a shader, and reading its mark takes a lock in DXVK
    if (*shader == g_last_shader) {
        ID3D11PixelShader_Release(*shader); // the context keeps it
        return g_last_marked;
    }
    BYTE mark = 0;
    UINT size = sizeof mark;
    const bool marked = SUCCEEDED(ID3D11PixelShader_GetPrivateData(*shader, &READS_SHADOW_GUID, &size, &mark)) &&
        size == sizeof mark;
    WSMOD_RELEASE(g_last_shader);
    g_last_shader = *shader; // keeps the reference PSGetShader gave
    g_last_marked = marked;
    return marked;
}

/// Before each of the game's draws on the immediate context: the diagnostics, then, into the map, our viewport, depth
/// bias and scissor (and whether the character map's redraw follows it); at a lighting draw that reads the map, the
/// refit's rows and the filter's shadow.
///
/// @param c  The immediate context.
/// @return nullptr: the game's pixel shader is kept.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* c) {
    if (g_log_cost) {
        cost_draw_seen(c);
    }
    filter_draw_seen(c);
    // the diagnostic first: it logs what the game bound, not what the refit gives the draw
    if (g_log_shadow) {
        shadow_read(c);
        pass_read(c);
        pass_capture(c);
        census_read(c);
        census_capture(c);
    }
    if (g_into_map) {
        map_draw_logged(c, &g_map_pass, &g_imm_sample_due, "main thread");
        if (g_characters && !g_chars.broken && !g_chars.paused) {
            const int64_t start = g_log_cost ? wsmod_clock_ticks() : 0;
            UINT rows = 0;
            const bool character = character_draw(c, g_context1, &g_chars.mark, &rows);
            g_chars.redraw = character && near_draw(c, rows);
            if (g_log_cost) {
                g_chars.cpu_ticks += wsmod_clock_ticks() - start;
            }
        }
        return nullptr;
    }
    end_map_pass(c); // (the targets changed first, but in case)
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
    g_cost_lit = true;
    if (g_characters) {
        near_pass_lit(c);
    }
    g_chars.clear_due = true;
    (void)make_refit_objects(); // the refit makes them when the map is first rendered; the filter needs them too
    if (!g_refit_res.broken && g_refit_res.made) {
        if (!g_lit_since_latch) {
            g_lit_since_latch = true;
            readback_rows(c);
        }
        if (make_rows(c)) {
            const bool filtered = filter_draw(c);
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
    if (g_chars.redraw) {
        g_chars.redraw = false;
        const int64_t start = g_log_cost ? wsmod_clock_ticks() : 0;
        if (g_map_size && have_character_map(c)) {
            character_map_bound(c); // (if the map was bound before the character map was made)
            character_redraw(c, wsmod_d3d11_current_draw());
            g_chars.draws++;
        }
        if (g_log_cost) {
            g_chars.cpu_ticks += wsmod_clock_ticks() - start;
            g_chars.cpu_draws++;
        }
    }
    if (g_gbuffer_swapped) {
        ID3D11DeviceContext_PSSetShaderResources(c, 2, 1, &g_saved_gbuffer);
        WSMOD_RELEASE(g_saved_gbuffer);
        g_saved_gbuffer = nullptr;
        g_gbuffer_swapped = false;
    }
    if (g_rows_swapped) {
        if (g_context1 && g_saved_rows_count) {
            ID3D11DeviceContext1_PSSetConstantBuffers1(g_context1, 1, 1, &g_saved_rows, &g_saved_rows_first,
                                                       &g_saved_rows_count);
        }
        else {
            ID3D11DeviceContext_PSSetConstantBuffers(c, 1, 1, &g_saved_rows);
        }
        WSMOD_RELEASE(g_saved_rows);
        g_saved_rows = nullptr;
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
/// square black: the game darkens more where the texture is brighter.) Our own textures are left alone.
///
/// @param desc     The texture's description, which this may change (the map's size).
/// @param initial  The data it is made from; nullptr if none.
/// @return g_clear_levels for the blob shadow, else nullptr (the game's own data).
static const D3D11_SUBRESOURCE_DATA* texture_making(D3D11_TEXTURE2D_DESC* desc,
                                                    const D3D11_SUBRESOURCE_DATA* initial) {
    if (g_making_own) {
        return nullptr;
    }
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
        if (g_log_shadow && atomic_fetch_add(&g_blob_lookalikes, 1) < 8) {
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

/// When the game makes its device: kept, with its immediate context's ID3D11DeviceContext1 and, for debug_log_cost, the
/// GPU timer.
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
    if (g_log_cost) {
        g_cost_timer = wsmod_gpu_timer_create(device, COST_SLOTS, "shadows");
        g_log_cost = g_cost_timer != nullptr;
    }
}

/// After the game's draws recorded on other threads were played back (parallel_draws): they wrote the targets bound
/// now, so the filtered shadow is no longer fresh if those include the depth or the G-buffer, as at a draw seen by
/// before_draw. Recorded draws into the map were given our state in before_recorded_draw; with the map bound, the
/// filter's shadow and the shadow pass's timing are left as they are.
///
/// @param c  The immediate context.
static void after_played_back(ID3D11DeviceContext* c) {
    if (g_log_cost) {
        cost_draw_seen(c);
    }
    filter_draw_seen(c);
}

/// The state of one recording of the game's draws on another thread (parallel_draws): when they go into the map,
/// the map pass as on the immediate context, started from it.
typedef struct {
    MapPass pass; // its game_raster, when swapped, with a reference of its own
    bool characters; // the characters near the player are drawn into the character map
    ID3D11DeviceContext1* context1; // the deferred context's, with a reference (for the bone palette's size)
    VertexMark mark;
    bool redraw; // after_recorded_draw draws the draw into the character map
    UINT seen[NEAR_KEPT]; // how many draws each kept draw's buffers and counts drew, for g_near.kept_seen
    unsigned draws; // drawn into the character map, for g_chars.draws
} MapRecording;

/// While debug_log_shadow is on, every draw of a shadow pass is read on the immediate context; and a pass whose
/// characters' places are being copied is drawn there too (the copies are made in its order). Then none is recorded.
///
/// @param immediate  Unused.
/// @return False while debug_log_shadow is on, or while the map pass's characters' places are being copied.
static bool recording_allowed([[maybe_unused]] ID3D11DeviceContext* immediate) {
    return !g_log_shadow && !(g_into_map && g_near.capturing);
}

/// For a recording of draws into the map: the map pass so far (the deferred context starts with what is bound). With
/// debug_log_recorded, also logs the recordings' counts every 10 seconds (recorded_log).
///
/// @param immediate  Unused.
/// @param deferred   The deferred context the recording is on (its ID3D11DeviceContext1 is kept).
/// @return The recording's MapRecording, or nullptr when the draws are not into the map (or it could not be made).
static void* recording_begin([[maybe_unused]] ID3D11DeviceContext* immediate,
                             [[maybe_unused]] ID3D11DeviceContext* deferred) {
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
    // the character map only when it is made and cleared for this pass (the immediate context does both)
    if (g_characters && !g_chars.broken && !g_chars.paused && g_chars.made && !g_chars.clear_due && g_map_size != 0) {
        recording->context1 = wsmod_d3d11_context1(deferred);
        recording->characters = recording->context1 != nullptr;
    }
    return recording;
}

/// A recording's draws are given what the immediate context's would be: nothing to put back (its command list leaves
/// the deferred context, and the immediate context's state is kept when it is played back). Adds its counts to g_near
/// and g_chars, and frees it.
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
    for (UINT i = 0; i < g_near.kept_count; i++) {
        g_near.kept_seen[i] += recording->seen[i];
    }
    g_chars.draws += recording->draws;
    WSMOD_RELEASE(recording->mark.last);
    WSMOD_RELEASE(recording->context1);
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
    UINT rows = 0;
    if (recording->characters && character_draw(c, recording->context1, &recording->mark, &rows)) {
        const DrawKey key = draw_key(c, draw);
        recording->redraw = near_recorded(&key, recording->seen);
    }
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
    if (recording && recording->redraw) {
        recording->redraw = false;
        character_redraw(c, draw);
        recording->draws++;
    }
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
    g_log_shadow = log_shadow;
    g_log_cost = log_cost;
    g_log_recorded = options.debug_log_recorded;
    g_ambient = (float)darkness_percent / 100.0f;
    g_characters = darkness_percent > 0;
    if (options.map_size_ignored) {
        wsmod_log("shadows: map_size %u is not 0, 4096, 8192 or 16384; the game's size is kept",
                  options.map_size_ignored);
    }
    g_map_wanted = map_size;
    if (log_shadow) {
        (void)wsmod_file_switch_init(&g_census_switch, CENSUS_TRIGGER, CENSUS_CHECK_MS); // else: never there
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
    if (g_log_cost) {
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
