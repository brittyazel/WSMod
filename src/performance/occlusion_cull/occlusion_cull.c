// occlusion_cull.c - the hooks, the camera, the depth buffer, the cull and the counts (see occlusion_cull.h)
//
// Hooks (build 16042):
//   - FUN_14035fc90, the main camera's render of a scene (main thread; sets the scene's mode +0x1818 to 1, starts
//     the jobs that build its lists, runs the main pass FUN_14035ff70 and waits for the jobs): for the world's scene,
//     builds the map on the way in;
//   - through game/render_stage, the main pass's step right after the G-buffer is drawn and before the far land, the
//     lights and the see-through things, captures the depth buffer for a later frame: only what is opaque is in it
//     then, so glass, water or particles that write depth later never hide anything;
// and through game/scene_view, FUN_14035bdf0, the scene's test of a box against its frustum (job threads and the main
// thread): tests the boxes the game keeps, from the four allowed calls, while the map is up, and answers "not in view"
// for a hidden one. The game's far land is among them, and distance_render asks the same of its own
// (wsmod_scene_view_box_hidden).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "occlusion_cull.h"

#include "depth_readback.h"
#include "grid_age.h"
#include "hidden_characters.h"
#include "hidden_rooms.h"
#include "occlusion_map.h"
#include "options.h"
#include "scene_depth.h"
#include "unseen_props.h"

#include "../../core/job_system.h"
#include "../../platform/clock.h"
#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/game/render_stage.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/game/world.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/process.h"
#include "../../platform/worker_pool.h"
#include "../../utils/interval.h"

#include <windows.h>

#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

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
/// The far land's call of it (FUN_140362750), for each of its pieces; one left out is not drawn.
static constexpr uint32_t FAR_LAND_CALL_RVA = 0x362c79;
static constexpr uint8_t FAR_LAND_CALL_BYTES[] = {0xe8, 0x72, 0x91, 0xff, 0xff, 0x85, 0xc0};
/// The list of rooms' call of it (FUN_14035ac20) for those that can be seen from outdoors: the buildings. Its other
/// call, at 0x35aed8, was met with no room; indoors the game goes by the doorways, without this test.
static constexpr uint32_t ROOMS_CALL_RVA = 0x35ad4d;
static constexpr uint8_t ROOMS_CALL_BYTES[] = {0xe8, 0x9e, 0x10, 0x00, 0x00, 0x85, 0xc0};
/// A call instruction's length: its return address is the call's RVA plus this.
static constexpr uint32_t CALL_LENGTH = 5;

/// The scene's frame counter, which the prop list stamps a prop it keeps with (main camera only).
static constexpr size_t SCENE_FRAME = 0x350;
/// Where a prop keeps the box the prop list tests (FUN_1403640d0 passes prop + 0x270)...
static constexpr size_t PROP_BOUNDS = 0x270;
/// ...and the frame it was last kept in the main camera's view. The game's "drawn this frame" (FUN_140379f50, slot
/// 32 of the prop classes) compares it with the scene's frame counter; an NPC's overhead icon, for one, shows only
/// while it is true.
static constexpr size_t PROP_KEPT_FRAME = 0x46c;

/// FUN_14035fc90: the main camera's render of a scene.
///
/// @param scene  The scene.
/// @return An HRESULT (negative on failure).
typedef uint64_t MainView(uint8_t* scene);

static MainView main_view_detour;
static MainView* g_real_main_view;
/// The calls of the box test that are counted.
typedef enum {
    SITE_PROPS,
    SITE_TERRAIN,
    SITE_FAR_LAND, ///< The game's pieces of it.
    SITE_ROOMS, ///< Of buildings.
    GAME_SITES,
    SITE_ASKED = GAME_SITES, ///< No call of the game's: what other features ask about (box_hidden).
    SITE_COUNT,
} Site;

static const char* const SITE_NAMES[SITE_COUNT] = {"props", "terrain tiles", "far land", "rooms of buildings",
                                                   "distance_render's and lod's"};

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
static uintptr_t g_site_returns[GAME_SITES];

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

// the main thread's state (the thread that renders)
static DWORD g_render_thread;
static WSModGridWatch g_grid_watch;
static bool g_in_view; ///< Inside a main-camera render of the world's scene (depth targets are noted).
static ID3D11DeviceContext* g_immediate;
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
static uint64_t g_log_grid_age; ///< In milliseconds, summed over mapped frames.
static uint64_t g_log_cells_hit;
static uint64_t g_log_cells;
static int64_t g_log_build_ticks;
static uint64_t g_log_no_depth;
static uint64_t g_log_no_stage; ///< Renders in which the stage-1 call was not seen: nothing captured.
static uint64_t g_log_captures[4]; ///< By WSModDepthReadbackOutcome.
static uint64_t g_log_other_scenes;
static ULONGLONG g_next_log;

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

/// Tests a box against the map, which is up, and counts it for the log with debug_log_counts.
///
/// @param site  What is tested.
/// @param min   The box's smallest corner.
/// @param max   Its largest corner.
/// @return True if it is hidden and culling is on.
static bool is_hidden(const Site site, const float min[3], const float max[3]) {
    const WSModOcclusionResult result = wsmod_occlusion_map_test(&g_map, min, max);
    if (g_options.debug_log_counts) {
        atomic_fetch_add_explicit(&g_sites[site].in_view, 1, memory_order_relaxed);
        count_result(&g_sites[site], result);
    }
    return result == WSMOD_OCCLUSION_HIDDEN && atomic_load_explicit(&g_culling, memory_order_relaxed);
}

/// What other features ask (see WSModBoxHidden).
///
/// @param scene  The scene.
/// @param min    The box's smallest corner.
/// @param max    Its largest corner.
/// @return True if it is hidden; false while there is no map for that scene.
static bool box_hidden(const uint8_t* scene, const float min[3], const float max[3]) {
    return (uintptr_t)scene == atomic_load_explicit(&g_active_scene, memory_order_acquire) &&
        is_hidden(SITE_ASKED, min, max);
}

/// The box test's handler (game/scene_view): leaves out a box the game keeps, from an allowed call while the map is
/// up, that the map says is hidden, while culling is on; and in the shadow map's view, a prop that cannot show
/// (unseen_props). Counted for the log with debug_log_counts.
///
/// @param context     Unused.
/// @param scene       The scene.
/// @param bounds      The box.
/// @param returns_to  Where the game's call returns to.
/// @param in_view     The game's answer.
/// @return True for a box to leave out.
static bool leave_out_box([[maybe_unused]] void* context, const uint8_t* scene, const float* bounds,
                          const uintptr_t returns_to, const bool in_view) {
    if (in_view && returns_to == g_site_returns[SITE_PROPS]) {
        const WSModShadowCamera* camera = wsmod_scene_view_shadow_camera(scene);
        if (camera) {
            return wsmod_unseen_props_leave_out(camera, bounds);
        }
    }
    if ((uintptr_t)scene != atomic_load_explicit(&g_active_scene, memory_order_acquire)) {
        return false;
    }
    Site site = SITE_COUNT;
    for (int i = 0; i < GAME_SITES; i++) {
        if (returns_to == g_site_returns[i]) {
            site = (Site)i;
        }
    }
    if (site == SITE_COUNT) {
        return false;
    }
    if (!in_view) {
        if (g_options.debug_log_counts) {
            atomic_fetch_add_explicit(&g_sites[site].out_of_view, 1, memory_order_relaxed);
        }
        return false;
    }
    const float min[3] = {bounds[0], bounds[1], bounds[2]};
    const float max[3] = {bounds[4], bounds[5], bounds[6]};
    const bool hidden = is_hidden(site, min, max);
    if (site == SITE_ROOMS) {
        return hidden && wsmod_hidden_rooms_leave_out(&g_map, bounds);
    }
    if (hidden) {
        if (site == SITE_PROPS) {
            stamp_kept(scene, bounds);
        }
        return true; // as if outside the view: the game skips it, as it does what the frustum leaves out
    }
    return false;
}

/// Considers the depth view and first render target bound on the immediate context now.
static void consider_bound_depth() {
    ID3D11RenderTargetView* target = nullptr;
    ID3D11DepthStencilView* view = nullptr;
    ID3D11DeviceContext_OMGetRenderTargets(g_immediate, 1, &target, &view);
    wsmod_scene_depth_bound(view, target);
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
        wsmod_scene_depth_bound(depth, targets[0]);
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

/// Listener: the game made another device, so the context depth is read from is gone. Without it the main camera's
/// render is left to the game (main_view_detour) and nothing is culled.
static void device_lost() {
    g_immediate = nullptr;
    wsmod_scene_depth_forget();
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

/// Once a view's characters are listed: leaves the hidden ones out of the camera's, while the map is up.
///
/// @param scene  The scene.
static void characters_listed(uint8_t* scene) {
    if ((uintptr_t)scene != atomic_load_explicit(&g_active_scene, memory_order_acquire)) {
        return;
    }
    wsmod_hidden_characters_leave_out(scene, &g_map);
}

/// Builds the map for this frame's camera from the newest grid, or leaves it empty and counts why.
///
/// @param camera  The camera now.
static void build_map(const WSModOcclusionMatrix* camera) {
    wsmod_occlusion_map_clear(&g_map);
    WSModOcclusionGrid grid;
    WSModDepthReadbackTag tag;
    if (!wsmod_depth_readback_latest(&grid, &tag)) {
        g_log_no_grid++;
        return;
    }
    // another scene's grid (a zone left behind) shows walls that are not there
    const uint64_t now = GetTickCount64();
    if (!wsmod_seen_lately(now, tag.ms) || tag.scene != wsmod_world_scene()) {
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
    g_log_mapped++;
    g_log_grid_age += now - tag.ms;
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

/// Every WSMOD_LOG_INTERVAL_MS: logs the counts since the last log, and zeroes them.
static void log_counts() {
    const ULONGLONG now = GetTickCount64();
    if (now < g_next_log) {
        return;
    }
    g_next_log = now + WSMOD_LOG_INTERVAL_MS;
    wsmod_unseen_props_log();
    wsmod_hidden_characters_log();
    if (g_log_frames == 0) {
        return;
    }
    char props[300];
    char terrain[300];
    char far_land[300];
    char asked[300];
    char rooms[300];
    char depth[200];
    describe_site(SITE_PROPS, g_log_mapped, props, sizeof props);
    describe_site(SITE_TERRAIN, g_log_mapped, terrain, sizeof terrain);
    describe_site(SITE_FAR_LAND, g_log_mapped, far_land, sizeof far_land);
    describe_site(SITE_ASKED, g_log_mapped, asked, sizeof asked);
    describe_site(SITE_ROOMS, g_log_mapped, rooms, sizeof rooms);
    wsmod_depth_readback_describe(depth, sizeof depth);
    wsmod_log("occlusion_cull: %s; %s; %s", rooms, far_land, asked);
    const double mapped = g_log_mapped ? (double)g_log_mapped : 1.0;
    wsmod_log("occlusion_cull (%s): %llu frames, a map in %llu (no camera %llu, no grid yet %llu, grid too "
              "old or another scene's %llu); grid %.0f ms old, %.0f%% of cells covered, map built in %.3f ms; "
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

/// Captures this render's depth buffer (the largest bound so far with a render target of its own size) for a later
/// frame, tagged with this render's camera, and counts how it went.
static void capture_depth() {
    g_captured = true;
    consider_bound_depth();
    ID3D11Texture2D* depth = wsmod_scene_depth_texture();
    if (!depth) {
        g_log_no_depth++;
        return;
    }
    if (g_have_camera) {
        g_log_captures[wsmod_depth_readback_capture(depth, &g_tag)]++;
    }
}

/// The main pass has drawn the G-buffer, and nothing see-through yet: during the world's scene, on the thread that
/// renders, captures the depth buffer.
static void solid_drawn() {
    if (g_in_view && !g_captured && GetCurrentThreadId() == g_render_thread) {
        capture_depth();
    }
}

/// Says once in the log when no depth good enough has come back for a while, and when it does again: until then
/// everything hidden is drawn.
///
/// @param now  The time now, in milliseconds.
static void watch_grid(const ULONGLONG now) {
    switch (wsmod_grid_watch_step(&g_grid_watch, now, g_map.levels != 0)) {
    case WSMOD_GRID_STOPPED:
        wsmod_log("occlusion_cull: the depth has come back too late or not at all for %llu s: nothing is left out for "
                  "being hidden until it does", (unsigned long long)(WSMOD_GRID_MISSED_MS / 1000));
        break;
    case WSMOD_GRID_BACK:
        wsmod_log("occlusion_cull: the depth comes back in time again");
        break;
    case WSMOD_GRID_NOTHING_NEW:
        break;
    }
}

/// Replacement for FUN_14035fc90 (see MainView). For the world's scene, on the thread that renders: reads the camera
/// and builds the map, and lets the box tests use it while the game renders (solid_drawn captures the depth
/// buffer for a later frame meanwhile). Any other scene, or a render inside one, is left to the game.
///
/// @param scene  The scene.
/// @return What the game's function returns.
static uint64_t main_view_detour(uint8_t* scene) {
    if (g_in_view || !g_immediate || scene != wsmod_world_scene()) {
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
    const ULONGLONG now = GetTickCount64();
    if (wsmod_file_switch_changed(&g_off_switch, now)) {
        wsmod_log("occlusion_cull: %s", g_off_switch.on ? "off (wsmod\\occlusion_cull_off is there)" : "on again");
        wsmod_unseen_props_pause(g_off_switch.on);
    }
    // off by the switch: no map and no capture, so the comparison is with the game as it is
    if (g_off_switch.on) {
        if (g_options.debug_log_counts) {
            g_log_frames++;
            log_counts();
        }
        return g_real_main_view(scene);
    }
    g_log_frames++;
    memset(&g_tag, 0, sizeof g_tag);
    g_tag.scene = scene;
    g_tag.ms = now;
    memcpy(&g_tag.view_projection, scene + WSMOD_SCENE_TO_CLIP, sizeof g_tag.view_projection);
    g_have_camera = wsmod_occlusion_depth_scale(&g_tag.view_projection, &g_tag.scale);
    if (g_have_camera) {
        build_map(&g_tag.view_projection);
    }
    else {
        wsmod_occlusion_map_clear(&g_map);
        g_log_no_camera++;
    }
    watch_grid(now);
    const bool culling = !g_options.debug_count_only;
    atomic_store_explicit(&g_culling, culling, memory_order_relaxed);
    wsmod_hidden_rooms_frame(culling);
    if (g_options.hide_characters) {
        wsmod_hidden_characters_frame(culling);
    }
    if (g_map.levels != 0) {
        atomic_store_explicit(&g_active_scene, (uintptr_t)scene, memory_order_release);
    }
    // note the depth buffer: the one bound now, and those bound while the game renders; the stage-1 call captures it
    g_in_view = true;
    g_captured = false;
    wsmod_scene_depth_frame_starts(now);
    consider_bound_depth();
    const uint64_t result = g_real_main_view(scene);
    g_in_view = false;
    // the game has waited for its jobs: no test is under way any more
    atomic_store_explicit(&g_active_scene, 0, memory_order_release);
    if (!g_captured) {
        g_log_no_stage++; // nothing captured: later depth could hold see-through things
    }
    wsmod_scene_depth_frame_ends();
    if (g_options.debug_log_counts) {
        log_counts();
    }
    return result;
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made,
        .device_lost = device_lost,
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
    if (!wsmod_scene_view_known() ||
        !wsmod_game_image_matches(MAIN_VIEW_RVA, MAIN_VIEW_BYTES, sizeof MAIN_VIEW_BYTES) ||
        !wsmod_game_image_matches(PROPS_CALL_RVA, PROPS_CALL_BYTES, sizeof PROPS_CALL_BYTES) ||
        !wsmod_game_image_matches(TERRAIN_CALL_RVA, TERRAIN_CALL_BYTES, sizeof TERRAIN_CALL_BYTES) ||
        !wsmod_game_image_matches(FAR_LAND_CALL_RVA, FAR_LAND_CALL_BYTES, sizeof FAR_LAND_CALL_BYTES) ||
        !wsmod_game_image_matches(ROOMS_CALL_RVA, ROOMS_CALL_BYTES, sizeof ROOMS_CALL_BYTES)) {
        wsmod_log("occlusion_cull: the scene's code is not the build this knows, nothing changed");
        return;
    }
    const uintptr_t base = wsmod_game_image_base();
    g_site_returns[SITE_PROPS] = base + PROPS_CALL_RVA + CALL_LENGTH;
    g_site_returns[SITE_TERRAIN] = base + TERRAIN_CALL_RVA + CALL_LENGTH;
    g_site_returns[SITE_FAR_LAND] = base + FAR_LAND_CALL_RVA + CALL_LENGTH;
    g_site_returns[SITE_ROOMS] = base + ROOMS_CALL_RVA + CALL_LENGTH;
    g_options = options;
    // the main thread counted: it builds the first share of the map's rows
    const uint32_t threads = wsmod_job_system_threads(options.threads_auto, options.threads,
                                                      wsmod_process_logical_cpus()) - 1;
    g_pool = threads > 0 ? wsmod_worker_pool_create(threads, "occlusion_cull map") : nullptr;
    g_shares = g_pool ? wsmod_worker_pool_threads(g_pool) + 1 : 1;
    g_next_log = GetTickCount64() + WSMOD_LOG_INTERVAL_MS;
    (void)wsmod_file_switch_init(&g_off_switch, "wsmod\\occlusion_cull_off");
    if (!wsmod_d3d11_listen("occlusion_cull", &LISTENER)) {
        wsmod_log("occlusion_cull: cannot watch the device, nothing changed");
        return;
    }
    // before the other two: it leaves nothing out until the main view builds a map
    const WSModBoxHandler handler = {.leave_out = leave_out_box};
    if (!wsmod_scene_view_handle_boxes(&handler)) {
        wsmod_log("occlusion_cull: no say over what is in view, nothing culled");
        return;
    }
    // before the main view: a map is only ever made of what this step captured
    if (!wsmod_render_stage_watch(WSMOD_STAGE_SOLID_DRAWN, solid_drawn) ||
        !wsmod_hook_install(MAIN_VIEW_RVA, (void*)main_view_detour, (void**)&g_real_main_view)) {
        wsmod_log("occlusion_cull: hook failed, nothing culled");
        return;
    }
    wsmod_hidden_rooms_init(); // (nothing is left out before the first wsmod_hidden_rooms_frame)
    wsmod_scene_view_set_box_hidden(box_hidden);
    wsmod_log("occlusion_cull: %s props, buildings, terrain tiles and far land an earlier frame's depth hides, the map "
              "built by the main thread and %zu more%s",
              options.debug_count_only ? "counting (not culling) the" : "culling the", g_shares - 1,
              options.debug_log_counts ? "; the counts are logged every 10 s" : "");
    if (options.hide_characters) {
        wsmod_hidden_characters_init();
        if (wsmod_scene_view_watch_characters(characters_listed)) {
            wsmod_log("occlusion_cull: hide_characters: %s characters hidden behind things",
                      options.debug_count_only ? "counting (not leaving out)" : "leaving out");
        }
        else {
            wsmod_log("occlusion_cull: hide_characters: the characters' list cannot be watched, all are drawn");
        }
    }
    if (wsmod_unseen_props_start(options.debug_count_only)) {
        wsmod_log("occlusion_cull: skip_unseen_shadows: %s the shadow map the props out of view whose shadows are too",
                  options.debug_count_only ? "counting (not leaving out of)" : "leaving out of");
    }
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
