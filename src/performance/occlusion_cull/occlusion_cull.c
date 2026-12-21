// occlusion_cull.c - the hooks, the camera, the depth buffer, the cull and the counts (see occlusion_cull.h)
//
// Hooks (build 16042):
//   - FUN_14035fc90, the main camera's render of a scene (main thread; sets the scene's mode +0x1818 to 1, starts
//     the jobs that build its lists, runs the main pass FUN_14035ff70 and waits for the jobs): for the world's scene,
//     builds the map on the way in;
//   - FUN_14025a310, slot 6 of the renderer helper PTR_140c65688 (it steps the frame through its stages): its call
//     with stage 1 from the main pass (return 0x3603cb), right after the G-buffer is drawn and before the far land,
//     the lights and the see-through things, captures the depth buffer for a later frame: only what is opaque is in
//     it then, so glass, water or particles that write depth later never hide anything;
//   - FUN_14035bdf0, the scene's test of a box against its frustum (job threads and the main thread), through
//     box_visible_thunk: tests the boxes the game keeps, from the two allowed calls, while the map is up, and
//     answers 0 (not in view) for a hidden one.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "occlusion_cull.h"

#include "depth_readback.h"
#include "occlusion_map.h"
#include "options.h"

#include "../../core/job_system.h"
#include "../../platform/clock.h"
#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/process.h"
#include "../../platform/worker_pool.h"

#include <windows.h>

#include <stdatomic.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static constexpr uint32_t BOX_VISIBLE_RVA = 0x35bdf0;
static constexpr uint8_t BOX_VISIBLE_BYTES[] = {
        0x48, 0x83, 0xec, 0x18, 0x83, 0xb9, 0x70, 0x07, 0x00, 0x00, 0x00, 0x0f, 0x29, 0x34, 0x24, 0x0f,
    };
static constexpr uint32_t MAIN_VIEW_RVA = 0x35fc90;
static constexpr uint8_t MAIN_VIEW_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0xc7, 0x81, 0x18, 0x18, 0x00, 0x00,
    };
/// The prop list's call of the box test (FUN_1403640d0): `call FUN_14035bdf0; test eax, eax`.
static constexpr uint32_t PROPS_CALL_RVA = 0x3642b7;
static constexpr uint8_t PROPS_CALL_BYTES[] = {0xe8, 0x34, 0x7b, 0xff, 0xff, 0x85, 0xc0};
/// The terrain tiles' call of it (FUN_1403613f0), just before each tile is drawn.
static constexpr uint32_t TERRAIN_CALL_RVA = 0x36173b;
static constexpr uint8_t TERRAIN_CALL_BYTES[] = {0xe8, 0xb0, 0xa6, 0xff, 0xff, 0x85, 0xc0};
/// The renderer helper's stage step (slot 6 of PTR_140c65688), and its call with stage 1 in the main pass:
/// `mov edx, 1; mov rax, [rcx]; call [rax+0x30]`, which returns to STAGE_CALL_RVA + STAGE_CALL_LENGTH.
static constexpr uint32_t STAGE_RVA = 0x25a310;
static constexpr uint8_t STAGE_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x18, 0x55, 0x56, 0x57, 0x48, 0x8b, 0xec, 0x48, 0x83, 0xec, 0x60,
    };
static constexpr uint32_t STAGE_CALL_RVA = 0x3603c0;
static constexpr uint8_t STAGE_CALL_BYTES[] = {0xba, 0x01, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x01, 0xff, 0x50, 0x30};
static constexpr uint32_t STAGE_CALL_LENGTH = sizeof STAGE_CALL_BYTES;
/// A call instruction's length: its return address is the call's RVA plus this.
static constexpr uint32_t CALL_LENGTH = 5;

/// The game's world object (a pointer to it), and where it keeps its scene (a pointer).
static constexpr uint32_t WORLD_RVA = 0xc65898;
static constexpr size_t WORLD_SCENE = 0x7248;
/// The scene's six frustum planes (normal, distance), which FUN_14035bdf0 tests against.
static constexpr size_t SCENE_PLANES = 0x690;
/// The scene's frame counter, which the prop list stamps a prop it keeps with (main camera only).
static constexpr size_t SCENE_FRAME = 0x350;
/// Where a prop keeps the box the prop list tests (FUN_1403640d0 passes prop + 0x270)...
static constexpr size_t PROP_BOUNDS = 0x270;
/// ...and the frame it was last kept in the main camera's view. The game's "drawn this frame" (FUN_140379f50, slot
/// 32 of the prop classes) compares it with the scene's frame counter; an NPC's overhead icon, for one, shows only
/// while it is true.
static constexpr size_t PROP_KEPT_FRAME = 0x46c;

/// How often the counts are logged.
static constexpr ULONGLONG LOG_INTERVAL_MS = 10000;
/// A grid read back more frames ago than this is not used.
static constexpr uint64_t MAX_GRID_AGE = 4;
/// Nor one captured longer ago than this, in milliseconds: the frames count only the world's renders, so across a
/// loading screen a grid of the zone left behind would still count as a frame or two old. (4 frames at 20 FPS.)
static constexpr uint64_t MAX_GRID_AGE_MS = 200;
/// A depth buffer narrower than this is never the scene's.
static constexpr UINT MIN_DEPTH_WIDTH = 256;
/// A camera matrix must have at least this many of the game's six planes (the four sides; the near and far planes
/// may be the game's own).
static constexpr uint32_t MIN_PLANES = 4;

/// FUN_14035bdf0: whether a box (min +0, max +0x10, sphere centre +0x20, radius +0x30) is in the scene's view.
///
/// @param scene   The scene.
/// @param bounds  The box.
/// @return 1 in view, 0 not (in eax).
typedef uint64_t BoxVisible(const uint8_t* scene, const float* bounds);

/// FUN_14035fc90: the main camera's render of a scene.
///
/// @param scene  The scene.
/// @return An HRESULT (negative on failure).
typedef uint64_t MainView(uint8_t* scene);

/// FUN_14025a310: the renderer helper steps the frame to a stage (slot 6 of C_140b60750).
///
/// @param helper  The helper (PTR_140c65688).
/// @param stage   The stage.
/// @return What the game's function returns.
typedef uint64_t RenderStage(void* helper, int32_t stage);

static MainView main_view_detour;
static RenderStage render_stage_detour;
static BoxVisible* g_real_box_visible;
static MainView* g_real_main_view;
static RenderStage* g_real_render_stage;
/// Where the main pass's stage-1 call returns to (the image base plus its RVA and length).
static uintptr_t g_stage_return;

/// The wrapper the box test is hooked with (box_visible_thunk below): keeps rcx, rdx, r8-r11 and xmm0-xmm5 as they
/// were, then calls occlusion_box_visible with the call's return address. The game's function writes only rax, rcx,
/// r8 and xmm0-xmm6 (saving xmm6), and the prop list's loop keeps values in r9, r10 and r11 across the call: a C
/// function in its place would lose them.
void box_visible_thunk();

/// The calls of the box test that are counted.
typedef enum {
    SITE_PROPS,
    SITE_TERRAIN,
    SITE_COUNT,
} Site;

static const char* const SITE_NAMES[SITE_COUNT] = {"props", "terrain tiles"};

/// Each site's counts, from any thread.
typedef struct {
    atomic_ullong out_of_view; ///< Boxes the game's own test left out (outside the camera's view).
    atomic_ullong in_view; ///< Boxes the game kept.
    atomic_ullong hidden; ///< Of them, hidden in the map.
    atomic_ullong near_camera; ///< A corner at or behind the camera.
    atomic_ullong off_screen;
} SiteCounts;

static SiteCounts g_sites[SITE_COUNT];
/// Each site's return address (the image base plus the call's RVA and length).
static uintptr_t g_site_returns[SITE_COUNT];

static WSModOcclusionCullOptions g_options;
/// The threads that land the map's rows with the main thread, and how many shares a build is split into (the pool's
/// threads and the main thread; 1 without a pool).
static WSModWorkerPool* g_pool;
static size_t g_shares = 1;
/// wsmod\occlusion_cull_off: nothing culled (and nothing built) while it is there.
static WSModFileSwitch g_off_switch;
/// Hidden boxes are answered "not in view" this frame (set before g_active_scene, read after it).
static atomic_bool g_culling;

/// The scene being tested: the world's, while its main camera renders and the map is up; 0 otherwise. The shadow map
/// renders the same scene and its prop list returns to the same address, but never inside this window: its render
/// (FUN_140361040) and the main camera's (FUN_14035fc90) are separate calls on the thread that renders, and each
/// waits for its jobs (the list builds) before it returns.
static atomic_uintptr_t g_active_scene;
static WSModOcclusionMap g_map;

/// A way to get the camera's view-projection matrix from the scene: one matrix, or the product of two, perhaps
/// transposed. Which one the game uses is found by comparing with its frustum planes.
typedef struct {
    const char* name;
    size_t first; ///< The matrix's offset in the scene.
    size_t second; ///< 0, or the matrix it is multiplied by.
    bool transposed;
} CameraSource;

static const CameraSource CAMERA_SOURCES[] = {
        {"+0x5c0", 0x5c0, 0, false},
        {"+0x3c0 * +0x500", 0x3c0, 0x500, false},
        {"+0x3c0 * +0x440", 0x3c0, 0x440, false},
        {"+0x600", 0x600, 0, false},
        {"+0x500", 0x500, 0, false},
        {"+0x440", 0x440, 0, false},
        {"+0x5c0 transposed", 0x5c0, 0, true},
        {"+0x3c0 * +0x500 transposed", 0x3c0, 0x500, true},
        {"+0x3c0 * +0x440 transposed", 0x3c0, 0x440, true},
        {"+0x600 transposed", 0x600, 0, true},
        {"+0x500 transposed", 0x500, 0, true},
        {"+0x440 transposed", 0x440, 0, true},
    };
static constexpr size_t CAMERA_SOURCE_COUNT = sizeof CAMERA_SOURCES / sizeof CAMERA_SOURCES[0];

// the main thread's state (the thread that renders)
static DWORD g_render_thread;
static uint64_t g_frame; ///< Main-camera renders of the world's scene so far.
static size_t g_camera_source = SIZE_MAX; ///< The source that matched last, tried first.
static bool g_in_view; ///< Inside a main-camera render of the world's scene (depth targets are noted).
static ID3D11DeviceContext* g_immediate;
static ID3D11DepthStencilView* g_last_depth_view; ///< The last depth view looked at this render (skips repeats)...
static ID3D11RenderTargetView* g_last_target_view; ///< ...with this first render target.
static ID3D11Texture2D* g_depth; ///< The largest depth buffer bound this render, with a reference.
static UINT64 g_depth_area;
static bool g_logged_other_thread;
static WSModDepthReadbackTag g_tag; ///< This render's camera, for the capture.
static bool g_have_camera; ///< g_tag holds a camera.
static bool g_captured; ///< The stage-1 call was seen this render (captured, or tried to).

// the frame counts since the last log (main thread)
static uint64_t g_log_frames;
static uint64_t g_log_mapped; ///< Frames with a map.
static uint64_t g_log_no_camera;
static uint64_t g_log_no_grid;
static uint64_t g_log_old_grid;
static uint64_t g_log_grid_age; ///< Summed over mapped frames.
static uint64_t g_log_cells_hit;
static uint64_t g_log_cells;
static int64_t g_log_build_ticks;
static uint64_t g_log_no_depth;
static uint64_t g_log_no_stage; ///< Renders in which the stage-1 call was not seen: nothing captured.
static uint64_t g_log_captures[4]; ///< By WSModDepthReadbackOutcome.
static uint64_t g_log_other_scenes;
static ULONGLONG g_next_log;

/// A vector of the scene the dump logs beside the camera, to compare (from the counting stage; what it holds was not
/// checked).
static constexpr size_t DUMP_SCENE_VECTOR = 0x390;

// the dump: when the file wsmod\occlusion_dump appears, one frame's grid and map are written as images and a sample
// of its tested boxes is logged with the numbers behind each answer
static WSModFileSwitch g_dump_switch;
static atomic_bool g_dumping; ///< This frame is being dumped (the box tests note their boxes).
/// One box noted for the dump.
typedef struct {
    Site site;
    float min[3];
    float max[3];
    WSModOcclusionExplained explained;
} DumpedBox;

/// Boxes noted for each site (so the terrain tiles, tested first, do not take every slot).
static constexpr size_t DUMPED_PER_SITE = 24;
static DumpedBox g_dumped[SITE_COUNT][DUMPED_PER_SITE];
static atomic_size_t g_dumped_count[SITE_COUNT];
static WSModOcclusionGrid g_grid; ///< The grid the map was built from this frame (cells valid until the next build).
static bool g_have_grid;

// box_visible_thunk: six pushes (48 bytes) and 136 more keep rsp 16-byte aligned at the call (it is 8 past a multiple
// of 16 on entry); xmm0-xmm5 go above the 32-byte home area; the game's return address is at 136 + 48.
__asm__(
    ".text\n"
    ".p2align 4\n"
    ".def box_visible_thunk; .scl 3; .type 32; .endef\n"
    "box_visible_thunk:\n"
    ".seh_proc box_visible_thunk\n"
    "    pushq %rcx\n"
    ".seh_pushreg %rcx\n"
    "    pushq %rdx\n"
    ".seh_pushreg %rdx\n"
    "    pushq %r8\n"
    ".seh_pushreg %r8\n"
    "    pushq %r9\n"
    ".seh_pushreg %r9\n"
    "    pushq %r10\n"
    ".seh_pushreg %r10\n"
    "    pushq %r11\n"
    ".seh_pushreg %r11\n"
    "    subq $136, %rsp\n"
    ".seh_stackalloc 136\n"
    "    movaps %xmm0, 32(%rsp)\n"
    "    movaps %xmm1, 48(%rsp)\n"
    "    movaps %xmm2, 64(%rsp)\n"
    "    movaps %xmm3, 80(%rsp)\n"
    "    movaps %xmm4, 96(%rsp)\n"
    "    movaps %xmm5, 112(%rsp)\n"
    ".seh_endprologue\n"
    "    movq 184(%rsp), %r8\n"
    "    call occlusion_box_visible\n"
    "    movaps 32(%rsp), %xmm0\n"
    "    movaps 48(%rsp), %xmm1\n"
    "    movaps 64(%rsp), %xmm2\n"
    "    movaps 80(%rsp), %xmm3\n"
    "    movaps 96(%rsp), %xmm4\n"
    "    movaps 112(%rsp), %xmm5\n"
    "    addq $136, %rsp\n"
    "    popq %r11\n"
    "    popq %r10\n"
    "    popq %r9\n"
    "    popq %r8\n"
    "    popq %rdx\n"
    "    popq %rcx\n"
    "    ret\n"
    ".seh_endproc\n"
);

/// Counts a test's result for the log.
///
/// @param counts  The site's counts.
/// @param result  What the map said.
static void count_result(SiteCounts* counts, const WSModOcclusionResult result) {
    switch (result) {
    case WSMOD_OCCLUSION_HIDDEN:
        atomic_fetch_add_explicit(&counts->hidden, 1, memory_order_relaxed);
        break;
    case WSMOD_OCCLUSION_NEAR:
        atomic_fetch_add_explicit(&counts->near_camera, 1, memory_order_relaxed);
        break;
    case WSMOD_OCCLUSION_OFF_SCREEN:
        atomic_fetch_add_explicit(&counts->off_screen, 1, memory_order_relaxed);
        break;
    case WSMOD_OCCLUSION_SEEN:
        break;
    }
}

/// Stamps a culled prop with the scene's frame, as the prop list does each prop it keeps: everything that asks whether
/// it was drawn (an NPC's overhead icon, for one) gets the answer it got before anything was culled for being hidden.
/// On the prop list's job thread, which writes the same field of the same prop.
///
/// @param scene   The scene.
/// @param bounds  The prop's box (prop + PROP_BOUNDS).
static void stamp_kept(const uint8_t* scene, const float* bounds) {
    uint8_t* prop = (uint8_t*)(uintptr_t)bounds - PROP_BOUNDS;
    int32_t frame = 0;
    memcpy(&frame, scene + SCENE_FRAME, sizeof frame);
    memcpy(prop + PROP_KEPT_FRAME, &frame, sizeof frame);
}

/// Tests a box for the dump: with the reasons, noted in the site's next free slot.
///
/// @param site  The site.
/// @param min   The box's smallest corner.
/// @param max   Its largest corner.
/// @return What the map said.
static WSModOcclusionResult test_for_dump(const Site site, const float min[3], const float max[3]) {
    WSModOcclusionExplained explained;
    wsmod_occlusion_map_explain(&g_map, min, max, &explained);
    const size_t slot = atomic_fetch_add_explicit(&g_dumped_count[site], 1, memory_order_relaxed);
    if (slot < DUMPED_PER_SITE) {
        DumpedBox* box = &g_dumped[site][slot];
        box->site = site;
        memcpy(box->min, min, sizeof box->min);
        memcpy(box->max, max, sizeof box->max);
        box->explained = explained;
    }
    return explained.result;
}

/// What box_visible_thunk calls in place of FUN_14035bdf0 (see BoxVisible): the game's answer, except that a box the
/// game keeps, from an allowed call while the map is up, that the map says is hidden is answered 0 (not in view) while
/// culling is on. Counted for the log with debug_log_counts.
///
/// @param scene           The scene.
/// @param bounds          The box.
/// @param return_address  Where the game's call returns to.
/// @return The game's answer, or 0 for a hidden box.
__attribute__((used)) static uint64_t occlusion_box_visible(const uint8_t* scene, const float* bounds,
                                                            const void* return_address) {
    const uint64_t visible = g_real_box_visible(scene, bounds);
    if ((uintptr_t)scene != atomic_load_explicit(&g_active_scene, memory_order_acquire)) {
        return visible;
    }
    const uintptr_t returns_to = (uintptr_t)return_address;
    Site site = SITE_COUNT;
    for (int i = 0; i < SITE_COUNT; i++) {
        if (returns_to == g_site_returns[i]) {
            site = (Site)i;
        }
    }
    if (site == SITE_COUNT) {
        return visible;
    }
    if ((uint32_t)visible == 0) {
        if (g_options.debug_log_counts) {
            atomic_fetch_add_explicit(&g_sites[site].out_of_view, 1, memory_order_relaxed);
        }
        return visible;
    }
    const float min[3] = {bounds[0], bounds[1], bounds[2]};
    const float max[3] = {bounds[4], bounds[5], bounds[6]};
    WSModOcclusionResult result;
    if (atomic_load_explicit(&g_dumping, memory_order_relaxed)) {
        result = test_for_dump(site, min, max);
    }
    else {
        result = wsmod_occlusion_map_test(&g_map, min, max);
    }
    if (g_options.debug_log_counts) {
        atomic_fetch_add_explicit(&g_sites[site].in_view, 1, memory_order_relaxed);
        count_result(&g_sites[site], result);
    }
    if (result == WSMOD_OCCLUSION_HIDDEN && atomic_load_explicit(&g_culling, memory_order_relaxed)) {
        if (site == SITE_PROPS) {
            stamp_kept(scene, bounds);
        }
        return 0; // as if outside the view: the game skips it, as it does what the frustum leaves out
    }
    return visible;
}

/// The world's scene, or nullptr before there is a world.
///
/// @return The scene.
static const uint8_t* world_scene() {
    uint8_t* const* world_global = wsmod_game_image_rva_to_ptr(WORLD_RVA, sizeof(void*));
    if (!world_global || !*world_global) {
        return nullptr;
    }
    const uint8_t* scene = nullptr;
    memcpy(&scene, *world_global + WORLD_SCENE, sizeof scene);
    return scene;
}

/// Reads a camera source's matrix from the scene.
///
/// @param scene   The scene.
/// @param source  The source.
/// @param out     Receives the matrix.
static void read_camera(const uint8_t* scene, const CameraSource* source, WSModOcclusionMatrix* out) {
    WSModOcclusionMatrix matrix;
    memcpy(&matrix, scene + source->first, sizeof matrix);
    if (source->second != 0) {
        WSModOcclusionMatrix second;
        memcpy(&second, scene + source->second, sizeof second);
        WSModOcclusionMatrix product;
        wsmod_occlusion_multiply(&matrix, &second, &product);
        matrix = product;
    }
    if (source->transposed) {
        wsmod_occlusion_transpose(&matrix, out);
    }
    else {
        *out = matrix;
    }
}

/// Whether a source gives a usable camera matching the scene's planes.
///
/// @param scene   The scene.
/// @param planes  Its frustum planes.
/// @param source  The source.
/// @param camera  Receives the matrix.
/// @param scale   Receives its depth scale.
/// @return How many planes it matched, or 0 if it is not usable.
static uint32_t try_camera(const uint8_t* scene, const float planes[6][4], const CameraSource* source,
                           WSModOcclusionMatrix* camera, WSModOcclusionDepthScale* scale) {
    read_camera(scene, source, camera);
    const uint32_t matched = wsmod_occlusion_planes_matched(camera, planes);
    if (matched < MIN_PLANES || !wsmod_occlusion_depth_scale(camera, scale)) {
        return 0;
    }
    return matched;
}

/// Finds the camera: the source that matched last if it still does, else the one that matches the most planes.
/// Logs a change of source.
///
/// @param scene   The scene.
/// @param camera  Receives the matrix.
/// @param scale   Receives its depth scale.
/// @return False if none matches.
static bool find_camera(const uint8_t* scene, WSModOcclusionMatrix* camera, WSModOcclusionDepthScale* scale) {
    float planes[6][4];
    memcpy(planes, scene + SCENE_PLANES, sizeof planes);
    if (g_camera_source < CAMERA_SOURCE_COUNT &&
        try_camera(scene, planes, &CAMERA_SOURCES[g_camera_source], camera, scale) != 0) {
        return true;
    }
    uint32_t best_planes = 0;
    size_t best = SIZE_MAX;
    for (size_t i = 0; i < CAMERA_SOURCE_COUNT; i++) {
        WSModOcclusionMatrix matrix;
        WSModOcclusionDepthScale matrix_scale;
        const uint32_t matched = try_camera(scene, planes, &CAMERA_SOURCES[i], &matrix, &matrix_scale);
        if (matched > best_planes) {
            best_planes = matched;
            best = i;
            *camera = matrix;
            *scale = matrix_scale;
        }
    }
    if (best == SIZE_MAX) {
        return false;
    }
    if (best != g_camera_source) {
        wsmod_log("occlusion_cull: the camera is %s (%u of the 6 planes); depth = %.6g + %.6g / metres, far plane "
                  "%.0f m", CAMERA_SOURCES[best].name, best_planes, scale->a, scale->b, (double)scale->far_metres);
    }
    g_camera_source = best;
    return true;
}

/// The size of the texture behind a view.
///
/// @param view    The view (a render-target or depth-stencil view).
/// @param width   Receives its width (0 if it is not a 2D texture).
/// @param height  Receives its height.
/// @param desc    Receives its description, or nullptr.
/// @return The texture, with a reference, or nullptr if it is not a 2D texture.
static ID3D11Texture2D* texture_of(ID3D11View* view, UINT* width, UINT* height, D3D11_TEXTURE2D_DESC* desc) {
    *width = 0;
    *height = 0;
    ID3D11Resource* resource = nullptr;
    ID3D11View_GetResource(view, &resource);
    if (!resource) {
        return nullptr;
    }
    D3D11_RESOURCE_DIMENSION dimension = D3D11_RESOURCE_DIMENSION_UNKNOWN;
    ID3D11Resource_GetType(resource, &dimension);
    if (dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
        ID3D11Resource_Release(resource);
        return nullptr;
    }
    ID3D11Texture2D* texture = (ID3D11Texture2D*)resource;
    D3D11_TEXTURE2D_DESC own;
    D3D11_TEXTURE2D_DESC* filled = desc ? desc : &own;
    ID3D11Texture2D_GetDesc(texture, filled);
    *width = filled->Width;
    *height = filled->Height;
    return texture;
}

/// Considers a depth view bound during the render, with `target` as the first render target: its texture becomes the
/// one captured if it is bound with a render target of its own size (the shadow map, drawn just before, is bound with
/// none), is a shader-readable, single-sample 2D texture at least MIN_DEPTH_WIDTH wide, and is larger than any seen so
/// far this render.
///
/// @param view    The depth-stencil view, or nullptr.
/// @param target  The first render-target view bound with it, or nullptr.
static void consider_depth_view(ID3D11DepthStencilView* view, ID3D11RenderTargetView* target) {
    if (!view || !target || (view == g_last_depth_view && target == g_last_target_view)) {
        return;
    }
    g_last_depth_view = view;
    g_last_target_view = target;
    UINT target_width = 0;
    UINT target_height = 0;
    ID3D11Texture2D* target_texture = texture_of((ID3D11View*)target, &target_width, &target_height, nullptr);
    if (!target_texture) {
        return;
    }
    ID3D11Texture2D_Release(target_texture);
    D3D11_TEXTURE2D_DESC desc;
    UINT width = 0;
    UINT height = 0;
    ID3D11Texture2D* texture = texture_of((ID3D11View*)view, &width, &height, &desc);
    if (!texture) {
        return;
    }
    const UINT64 area = (UINT64)width * height;
    if (width == target_width && height == target_height && desc.SampleDesc.Count == 1 &&
        (desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) != 0 && width >= MIN_DEPTH_WIDTH && area > g_depth_area &&
        texture != g_depth) {
        if (g_depth) {
            ID3D11Texture2D_Release(g_depth);
        }
        ID3D11Texture2D_AddRef(texture);
        g_depth = texture;
        g_depth_area = area;
    }
    ID3D11Texture2D_Release(texture);
}

/// Considers the depth view and first render target bound on the immediate context now.
static void consider_bound_depth() {
    ID3D11RenderTargetView* target = nullptr;
    ID3D11DepthStencilView* view = nullptr;
    ID3D11DeviceContext_OMGetRenderTargets(g_immediate, 1, &target, &view);
    consider_depth_view(view, target);
    WSMOD_RELEASE(view);
    WSMOD_RELEASE(target);
}

/// Listener: the game binds render targets on the immediate context. During the main camera's render, its depth view
/// is considered for capture.
///
/// @param context  The immediate context.
/// @param count    How many render targets (or D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL).
/// @param targets  The render targets.
/// @param depth    The depth-stencil view.
static void before_set_targets(ID3D11DeviceContext* context, const UINT count, ID3D11RenderTargetView* const* targets,
                               ID3D11DepthStencilView* depth) {
    (void)context;
    if (g_in_view && count != D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL && count > 0 && targets) {
        consider_depth_view(depth, targets[0]);
    }
}

/// Listener: the game made its device. Makes the depth shader.
///
/// @param device     The device.
/// @param immediate  Its immediate context.
static void device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_immediate = immediate;
    g_render_thread = GetCurrentThreadId();
    (void)wsmod_depth_readback_init(device, immediate, g_options.debug_log_counts);
}

/// One share of the map's rows: a band of about height / g_shares rows (the map is begun; the run waits for every
/// share before the map is finished).
///
/// @param index    Which share, from 0 (the main thread's).
/// @param context  The map.
static void land_share(const size_t index, void* context) {
    WSModOcclusionMap* map = context;
    const uint32_t height = map->grid->height;
    const uint32_t first = (uint32_t)((uint64_t)height * index / g_shares);
    const uint32_t end = (uint32_t)((uint64_t)height * (index + 1) / g_shares);
    wsmod_occlusion_map_land_rows(map, first, end);
}

/// Builds the map for this frame's camera from the newest grid, or leaves it empty and counts why.
///
/// @param camera  The camera now.
static void build_map(const WSModOcclusionMatrix* camera) {
    wsmod_occlusion_map_clear(&g_map);
    g_have_grid = false;
    WSModOcclusionGrid grid;
    WSModDepthReadbackTag tag;
    if (!wsmod_depth_readback_latest(&grid, &tag)) {
        g_log_no_grid++;
        return;
    }
    // another scene's grid (a zone left behind) shows walls that are not there
    const uint64_t age = g_frame - tag.frame;
    if (age > MAX_GRID_AGE || GetTickCount64() - tag.ms > MAX_GRID_AGE_MS || tag.scene != world_scene()) {
        g_log_old_grid++;
        return;
    }
    const int64_t start = wsmod_clock_ticks();
    if (!wsmod_occlusion_map_begin(&g_map, &grid, camera)) {
        g_log_no_grid++;
        return;
    }
    // the rows in bands, one a share: the main thread's and the pool's (each writes only its own rows' entries)
    if (g_pool && g_shares > 1) {
        wsmod_worker_pool_run(g_pool, g_shares, land_share, &g_map);
    }
    else {
        wsmod_occlusion_map_land_rows(&g_map, 0, grid.height);
    }
    wsmod_occlusion_map_finish(&g_map);
    g_log_build_ticks += wsmod_clock_ticks() - start;
    g_grid = grid;
    g_have_grid = true;
    g_log_mapped++;
    g_log_grid_age += age;
    g_log_cells_hit += g_map.cells_hit;
    g_log_cells += (uint64_t)grid.width * grid.height;
}

/// Writes one site's counts for the log, and zeroes them.
///
/// @param site    The site.
/// @param frames  Frames with a map since the last log.
/// @param out     Receives the text.
/// @param size    Its size, in bytes.
static void describe_site(const Site site, const uint64_t frames, char* out, const size_t size) {
    SiteCounts* counts = &g_sites[site];
    const uint64_t out_of_view = atomic_exchange_explicit(&counts->out_of_view, 0, memory_order_relaxed);
    const uint64_t in_view = atomic_exchange_explicit(&counts->in_view, 0, memory_order_relaxed);
    const uint64_t hidden = atomic_exchange_explicit(&counts->hidden, 0, memory_order_relaxed);
    const uint64_t near_camera = atomic_exchange_explicit(&counts->near_camera, 0, memory_order_relaxed);
    const uint64_t off_screen = atomic_exchange_explicit(&counts->off_screen, 0, memory_order_relaxed);
    const double per_frame = frames ? 1.0 / (double)frames : 0.0;
    snprintf(out, size, "%s %.0f/frame tested by the game, %.0f left out by it (outside the view), %.0f in view, "
             "%.0f hidden (%.1f%%), %.0f near, %.0f off screen", SITE_NAMES[site],
             (double)(out_of_view + in_view) * per_frame, (double)out_of_view * per_frame,
             (double)in_view * per_frame, (double)hidden * per_frame,
             in_view ? 100.0 * (double)hidden / (double)in_view : 0.0, (double)near_camera * per_frame,
             (double)off_screen * per_frame);
}

/// Every LOG_INTERVAL_MS: logs the counts since the last log, and zeroes them.
static void log_counts() {
    const ULONGLONG now = GetTickCount64();
    if (now < g_next_log) {
        return;
    }
    g_next_log = now + LOG_INTERVAL_MS;
    if (g_log_frames == 0) {
        return;
    }
    char props[300];
    char terrain[300];
    char depth[200];
    describe_site(SITE_PROPS, g_log_mapped, props, sizeof props);
    describe_site(SITE_TERRAIN, g_log_mapped, terrain, sizeof terrain);
    wsmod_depth_readback_describe(depth, sizeof depth);
    const double mapped = g_log_mapped ? (double)g_log_mapped : 1.0;
    wsmod_log("occlusion_cull (%s): %llu frames, a map in %llu (no camera %llu, no grid yet %llu, grid too "
              "old or another scene's %llu); grid %.1f frames old, %.0f%% of cells covered, map built in %.3f ms; "
              "%s; %s; depth %s; captured %llu (GPU behind %llu, unreadable %llu, failed %llu, no depth buffer %llu, "
              "no stage-1 call %llu); other scenes %llu",
              g_off_switch.on ? "off: the switch file" : g_options.debug_count_only ? "counting only" : "culling",
              (unsigned long long)g_log_frames, (unsigned long long)g_log_mapped,
              (unsigned long long)g_log_no_camera, (unsigned long long)g_log_no_grid,
              (unsigned long long)g_log_old_grid, (double)g_log_grid_age / mapped,
              g_log_cells ? 100.0 * (double)g_log_cells_hit / (double)g_log_cells : 0.0,
              wsmod_clock_ms(g_log_build_ticks) / mapped, props, terrain, depth,
              (unsigned long long)g_log_captures[WSMOD_DEPTH_READBACK_CAPTURED],
              (unsigned long long)g_log_captures[WSMOD_DEPTH_READBACK_BUSY],
              (unsigned long long)g_log_captures[WSMOD_DEPTH_READBACK_UNSUPPORTED],
              (unsigned long long)g_log_captures[WSMOD_DEPTH_READBACK_FAILED], (unsigned long long)g_log_no_depth,
              (unsigned long long)g_log_no_stage, (unsigned long long)g_log_other_scenes);
    g_log_frames = 0;
    g_log_mapped = 0;
    g_log_no_camera = 0;
    g_log_no_grid = 0;
    g_log_old_grid = 0;
    g_log_grid_age = 0;
    g_log_cells_hit = 0;
    g_log_cells = 0;
    g_log_build_ticks = 0;
    g_log_no_depth = 0;
    g_log_no_stage = 0;
    memset(g_log_captures, 0, sizeof g_log_captures);
    g_log_other_scenes = 0;
}

/// A distance as a grey level for the dump's images: 0.1 m black to 3,000 m light grey, on a log scale; nothing (or
/// open: INFINITY, negative) white.
///
/// @param metres  The distance.
/// @return The level, 0-255.
static unsigned grey_of(const float metres) {
    if (!(metres > 0.0f) || !isfinite(metres)) {
        return 255;
    }
    const double share = log(metres / 0.1) / log(3000.0 / 0.1);
    const double clamped = share < 0.0 ? 0.0 : share > 1.0 ? 1.0 : share;
    return (unsigned)(clamped * 230.0);
}

/// Writes `width` x `height` distances as a plain-text PGM image into the game folder, in place of the last one.
///
/// @param relative  The file, relative to the game's folder.
/// @param metres    The distances, row by row from the top.
/// @param stride    How many floats from one distance to the next.
/// @param width     The width.
/// @param height    The height.
/// @return False if it could not be written.
static bool write_image(const char* relative, const float* metres, const size_t stride, const uint32_t width,
                        const uint32_t height) {
    char path[WSMOD_MAX_PATH];
    if (!wsmod_files_install_path(relative, path, sizeof path)) {
        return false;
    }
    DeleteFileA(path); // the last dump's (wsmod_files_create_text never overwrites)
    const size_t size = 64 + (size_t)width * height * 4;
    char* text = malloc(size);
    if (!text) {
        return false;
    }
    size_t used = (size_t)snprintf(text, size, "P2\n%u %u\n255\n", width, height);
    for (uint32_t row = 0; row < height; row++) {
        for (uint32_t column = 0; column < width; column++) {
            const float value = metres[((size_t)row * width + column) * stride];
            used += (size_t)snprintf(text + used, size - used, "%u%c", grey_of(value),
                                     column + 1 == width ? '\n' : ' ');
        }
    }
    const bool written = wsmod_files_create_text(path, text);
    free(text);
    return written;
}

/// The farthest distance of each grid cell (the larger of its two depths, in metres; -1 for the sky or unreadable).
///
/// @param grid  The grid.
/// @param out   Receives width * height distances.
static void grid_metres(const WSModOcclusionGrid* grid, float* out) {
    const size_t cells = (size_t)grid->width * grid->height;
    for (size_t i = 0; i < cells; i++) {
        const float near_metres = wsmod_occlusion_metres(&grid->scale, grid->cells[i * 2]);
        const float far_metres = wsmod_occlusion_metres(&grid->scale, grid->cells[i * 2 + 1]);
        out[i] = near_metres < 0.0f || far_metres < 0.0f ? -1.0f : fmaxf(near_metres, far_metres);
    }
}

/// Logs the smallest, middle and largest of the distances that are not the sky, and how many are.
///
/// @param what    What they are, for the log.
/// @param metres  The distances (sorted in place).
/// @param count   How many.
static void log_spread(const char* what, float* metres, const size_t count) {
    size_t kept = 0;
    for (size_t i = 0; i < count; i++) {
        if (metres[i] > 0.0f && isfinite(metres[i])) {
            metres[kept++] = metres[i];
        }
    }
    // a simple sort is enough for one dump
    for (size_t i = 1; i < kept; i++) {
        const float value = metres[i];
        size_t j = i;
        while (j > 0 && metres[j - 1] > value) {
            metres[j] = metres[j - 1];
            j--;
        }
        metres[j] = value;
    }
    if (kept == 0) {
        wsmod_log("occlusion_cull dump: %s: nothing but the sky or open cells (%zu)", what, count);
        return;
    }
    wsmod_log("occlusion_cull dump: %s: %zu of %zu cells hold something; metres min %.2f, 10%% %.2f, median %.2f, "
              "90%% %.2f, max %.2f", what, kept, count, (double)metres[0], (double)metres[kept / 10],
              (double)metres[kept / 2], (double)metres[kept * 9 / 10], (double)metres[kept - 1]);
}

/// Writes the frame's grid and map as images (wsmod\occlusion_grid.pgm, wsmod\occlusion_map.pgm), and logs the camera,
/// the spread of distances and the boxes noted.
///
/// @param scene  The scene.
/// @param tag    This frame's camera.
static void write_dump(const uint8_t* scene, const WSModDepthReadbackTag* tag) {
    float position[4];
    memcpy(position, scene + DUMP_SCENE_VECTOR, sizeof position);
    const float (*m)[4] = tag->view_projection.m;
    wsmod_log("occlusion_cull dump: scene +0x390 %.2f %.2f %.2f; camera rows [%.4g %.4g %.4g %.4g] [%.4g %.4g %.4g "
              "%.4g] [%.4g %.4g %.4g %.4g] [%.4g %.4g %.4g %.4g]", (double)position[0], (double)position[1],
              (double)position[2], (double)m[0][0], (double)m[0][1], (double)m[0][2], (double)m[0][3],
              (double)m[1][0], (double)m[1][1], (double)m[1][2], (double)m[1][3], (double)m[2][0], (double)m[2][1],
              (double)m[2][2], (double)m[2][3], (double)m[3][0], (double)m[3][1], (double)m[3][2], (double)m[3][3]);
    if (!g_have_grid || g_map.levels == 0) {
        wsmod_log("occlusion_cull dump: no map this frame");
        return;
    }
    const size_t cells = (size_t)g_grid.width * g_grid.height;
    float* metres = malloc(cells * sizeof(float));
    if (!metres) {
        return;
    }
    const size_t middle = ((size_t)g_grid.height / 2 * g_grid.width + g_grid.width / 2) * 2;
    wsmod_log("occlusion_cull dump: grid %ux%u, %llu frames old; the middle cell's depths %.7f %.7f", g_grid.width,
              g_grid.height, (unsigned long long)(g_frame - tag->frame), (double)g_grid.cells[middle],
              (double)g_grid.cells[middle + 1]);
    grid_metres(&g_grid, metres);
    const bool grid_written = write_image("wsmod\\occlusion_grid.pgm", metres, 1, g_grid.width, g_grid.height);
    log_spread("grid (the depth read back)", metres, cells);
    const bool map_written = write_image("wsmod\\occlusion_map.pgm", g_map.level[0], 1, g_map.width[0],
                                         g_map.height[0]);
    memcpy(metres, g_map.level[0], cells * sizeof(float));
    log_spread("map (moved to this camera, spread 3x3)", metres, cells);
    free(metres);
    wsmod_log("occlusion_cull dump: images %s, %s", grid_written ? "wsmod\\occlusion_grid.pgm" : "(grid not written)",
              map_written ? "wsmod\\occlusion_map.pgm" : "(map not written)");
    static const char* const RESULTS[] = {"seen", "HIDDEN", "near", "off screen"};
    for (size_t i = 0; i < SITE_COUNT * DUMPED_PER_SITE; i++) {
        const size_t site = i / DUMPED_PER_SITE;
        const size_t noted = atomic_load_explicit(&g_dumped_count[site], memory_order_relaxed);
        if (i % DUMPED_PER_SITE >= noted) {
            continue;
        }
        const DumpedBox* box = &g_dumped[site][i % DUMPED_PER_SITE];
        const WSModOcclusionExplained* e = &box->explained;
        wsmod_log("occlusion_cull dump: %s box (%.1f %.1f %.1f)-(%.1f %.1f %.1f): %s; nearest %.2f m, farthest in "
                  "front %.2f m; screen x %.3f..%.3f y %.3f..%.3f; level %u cells %u-%u x %u-%u",
                  SITE_NAMES[box->site], (double)box->min[0], (double)box->min[1], (double)box->min[2],
                  (double)box->max[0], (double)box->max[1], (double)box->max[2], RESULTS[e->result],
                  (double)e->nearest, (double)e->farthest_in_front, (double)e->screen[0], (double)e->screen[1],
                  (double)e->screen[2], (double)e->screen[3], e->level, e->cells[0], e->cells[1], e->cells[2],
                  e->cells[3]);
    }
}

/// Captures this render's depth buffer (the largest bound so far with a render target of its own size) for a later
/// frame, tagged with this render's camera, and counts how it went.
static void capture_depth() {
    g_captured = true;
    consider_bound_depth();
    if (!g_depth) {
        g_log_no_depth++;
        return;
    }
    if (g_have_camera) {
        g_log_captures[wsmod_depth_readback_capture(g_depth, &g_tag)]++;
    }
}

/// Replacement for FUN_14025a310 (see RenderStage). Its call with stage 1 from the main pass of the world's scene,
/// on the thread that renders, captures the depth buffer first: the G-buffer is drawn, nothing see-through yet.
///
/// @param helper  The helper.
/// @param stage   The stage.
/// @return What the game's function returns.
static uint64_t render_stage_detour(void* helper, const int32_t stage) {
    if (g_in_view && !g_captured && stage == 1 && (uintptr_t)__builtin_return_address(0) == g_stage_return &&
        GetCurrentThreadId() == g_render_thread) {
        capture_depth();
    }
    return g_real_render_stage(helper, stage);
}

/// Replacement for FUN_14035fc90 (see MainView). For the world's scene, on the thread that renders: finds the camera
/// and builds the map, lets the box tests use it while the game renders, then captures the depth buffer for a later
/// frame. Any other scene, or a render inside one, is left to the game.
///
/// @param scene  The scene.
/// @return What the game's function returns.
static uint64_t main_view_detour(uint8_t* scene) {
    if (g_in_view || !g_immediate || scene != world_scene()) {
        g_log_other_scenes += g_in_view ? 0 : 1;
        return g_real_main_view(scene);
    }
    if (GetCurrentThreadId() != g_render_thread) {
        if (!g_logged_other_thread) {
            wsmod_log("occlusion_cull: the world's scene is rendered on another thread than the device's; nothing "
                "culled");
            g_logged_other_thread = true;
        }
        return g_real_main_view(scene);
    }
    g_frame++; // also while off: a grid from before the switch was made is as old as it is
    const ULONGLONG now = GetTickCount64();
    if (wsmod_file_switch_changed(&g_off_switch, now)) {
        wsmod_log("occlusion_cull: %s", g_off_switch.on ? "off (wsmod\\occlusion_cull_off is there)" : "on again");
    }
    const bool dumping = wsmod_file_switch_triggered(&g_dump_switch, now);
    // off by the switch: no map and no capture, so the comparison is with the game as it is (the counts go on only
    // if a dump asks for this frame's)
    if (g_off_switch.on && !dumping) {
        if (g_options.debug_log_counts) {
            g_log_frames++;
            log_counts();
        }
        return g_real_main_view(scene);
    }
    g_log_frames++;
    memset(&g_tag, 0, sizeof g_tag);
    g_tag.frame = g_frame;
    g_tag.scene = scene;
    g_tag.ms = now;
    WSModOcclusionMatrix inverse; // only to know it has one: the map inverts it in double precision itself
    g_have_camera = find_camera(scene, &g_tag.view_projection, &g_tag.scale) &&
        wsmod_occlusion_invert(&g_tag.view_projection, &inverse);
    if (g_have_camera) {
        build_map(&g_tag.view_projection);
    }
    else {
        wsmod_occlusion_map_clear(&g_map);
        g_log_no_camera++;
    }
    if (dumping) {
        for (int i = 0; i < SITE_COUNT; i++) {
            atomic_store_explicit(&g_dumped_count[i], 0, memory_order_relaxed);
        }
        atomic_store_explicit(&g_dumping, true, memory_order_relaxed);
    }
    atomic_store_explicit(&g_culling, !g_options.debug_count_only && !g_off_switch.on, memory_order_relaxed);
    if (g_map.levels != 0) {
        atomic_store_explicit(&g_active_scene, (uintptr_t)scene, memory_order_release);
    }
    // note the depth buffer: the one bound now, and those bound while the game renders; the stage-1 call captures it
    g_in_view = true;
    g_captured = false;
    g_last_depth_view = nullptr;
    g_last_target_view = nullptr;
    g_depth_area = 0;
    consider_bound_depth();
    const uint64_t result = g_real_main_view(scene);
    g_in_view = false;
    // the game has waited for its jobs: no test is under way any more
    atomic_store_explicit(&g_active_scene, 0, memory_order_release);
    if (dumping) {
        atomic_store_explicit(&g_dumping, false, memory_order_relaxed);
        write_dump(scene, &g_tag);
    }
    if (!g_captured) {
        g_log_no_stage++; // nothing captured: later depth could hold see-through things
    }
    if (g_depth) {
        ID3D11Texture2D_Release(g_depth);
        g_depth = nullptr;
    }
    if (g_options.debug_log_counts) {
        log_counts();
    }
    return result;
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made,
        .before_set_targets = before_set_targets,
    };

/// Checks the game's code, listens to the device, then hooks the stage step, the main camera's render and the box
/// test.
///
/// @param settings  The [occlusion_cull] section (its debug_* keys, from diagnostics.ini).
static void apply(const WSModIniSection* settings) {
    WSModOcclusionCullOptions options;
    char error[160];
    if (!wsmod_occlusion_cull_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("occlusion_cull: [occlusion_cull] rejected, nothing changed (%s)", error);
        return;
    }
    if (!wsmod_game_image_matches(BOX_VISIBLE_RVA, BOX_VISIBLE_BYTES, sizeof BOX_VISIBLE_BYTES) ||
        !wsmod_game_image_matches(MAIN_VIEW_RVA, MAIN_VIEW_BYTES, sizeof MAIN_VIEW_BYTES) ||
        !wsmod_game_image_matches(PROPS_CALL_RVA, PROPS_CALL_BYTES, sizeof PROPS_CALL_BYTES) ||
        !wsmod_game_image_matches(TERRAIN_CALL_RVA, TERRAIN_CALL_BYTES, sizeof TERRAIN_CALL_BYTES) ||
        !wsmod_game_image_matches(STAGE_RVA, STAGE_BYTES, sizeof STAGE_BYTES) ||
        !wsmod_game_image_matches(STAGE_CALL_RVA, STAGE_CALL_BYTES, sizeof STAGE_CALL_BYTES)) {
        wsmod_log("occlusion_cull: the scene's code is not the build this knows, nothing changed");
        return;
    }
    const uintptr_t base = wsmod_game_image_base();
    g_site_returns[SITE_PROPS] = base + PROPS_CALL_RVA + CALL_LENGTH;
    g_site_returns[SITE_TERRAIN] = base + TERRAIN_CALL_RVA + CALL_LENGTH;
    g_stage_return = base + STAGE_CALL_RVA + STAGE_CALL_LENGTH;
    g_options = options;
    // the main thread counted: it builds the first share of the map's rows
    const uint32_t threads = wsmod_job_system_threads(options.threads_auto, options.threads,
                                                      wsmod_process_logical_cpus()) - 1;
    g_pool = threads > 0 ? wsmod_worker_pool_create(threads, "occlusion_cull map") : nullptr;
    g_shares = g_pool ? wsmod_worker_pool_threads(g_pool) + 1 : 1;
    g_next_log = GetTickCount64() + LOG_INTERVAL_MS;
    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\occlusion_cull_off", 1000);
    (void)wsmod_file_switch_init(&g_dump_switch, "wsmod\\occlusion_dump", 500);
    if (!wsmod_d3d11_listen("occlusion_cull", &LISTENER)) {
        wsmod_log("occlusion_cull: cannot watch the device, nothing changed");
        return;
    }
    // as one: the box test culls only by a map the main view built, from the depth the stage step captured
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, STAGE_RVA, (void*)render_stage_detour, (void**)&g_real_render_stage);
    wsmod_hook_list_add(&hooks, MAIN_VIEW_RVA, (void*)main_view_detour, (void**)&g_real_main_view);
    wsmod_hook_list_add(&hooks, BOX_VISIBLE_RVA, (void*)box_visible_thunk, (void**)&g_real_box_visible);
    if (!wsmod_hook_list_install(&hooks, "occlusion_cull")) {
        wsmod_log("occlusion_cull: hook failed, nothing culled");
        return;
    }
    wsmod_log("occlusion_cull: %s props and terrain tiles an earlier frame's depth hides, the map built by the main "
              "thread and %zu more%s", options.debug_count_only ? "counting (not culling) the" : "culling the",
              g_shares - 1,
              options.debug_log_counts ? "; the counts are logged every 10 s" : "");
}

/// The defaults it changed: off until 0.2.0, so an older settings.ini's "enabled = no" is that old default.
static const WSModDefaultChange CHANGED_DEFAULTS[] = {
        {.version = "0.2.0", .key = "enabled", .value = "no"},
        {},
    };

const WSModFeature wsmod_occlusion_cull_feature = {
        .name = "occlusion_cull",
        .enabled_by_default = true,
        .description = WSMOD_OCCLUSION_CULL_DESCRIPTION,
        .default_settings = WSMOD_OCCLUSION_CULL_DEFAULT_SETTINGS,
        .diagnostics_settings = WSMOD_OCCLUSION_CULL_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_OCCLUSION_CULL_KEYS,
        .changed_defaults = CHANGED_DEFAULTS,
        .apply = apply,
    };
