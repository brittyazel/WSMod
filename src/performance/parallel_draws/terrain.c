// terrain.c - noting and recording the terrain's tiles (see terrain.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "terrain.h"

#include "game_renderer.h"
#include "readiness.h"
#include "record_cost.h"
#include "recorders.h"
#include "work_plan.h"

#include "../../platform/d3d11/hooks.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../utils/array.h"

#include <windows.h>

#include <stdint.h>
#include <string.h>

/// The terrain loop, FUN_1403613f0: sets up the terrain's state, then for each tile in view calls the tile draw.
static constexpr uint32_t TERRAIN_LOOP_RVA = 0x3613f0;
static constexpr uint8_t TERRAIN_LOOP_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x6c, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x57,
    };
/// The tile draw, FUN_140383920: binds one tile's textures and constants through the renderer, then draws it.
static constexpr uint32_t TILE_DRAW_RVA = 0x383920;
static constexpr uint8_t TILE_DRAW_BYTES[] = {
        0x44, 0x89, 0x4c, 0x24, 0x20, 0x44, 0x89, 0x44, 0x24, 0x18, 0x48, 0x89, 0x54, 0x24, 0x10, 0x53,
    };
/// The scene's flags (+0x84) and the callback the tile draw calls when bit 0x20 is set (+0x290, its data at +0x288):
/// code this does not know, so with it set the tiles are drawn as before.
static constexpr size_t SCENE_FLAGS = 0x84;
static constexpr uint32_t SCENE_TILE_CALLBACK_FLAG = 0x20;
static constexpr size_t SCENE_TILE_CALLBACK = 0x290;
/// Fewer tiles than this per recorder are not worth waking a thread for.
static constexpr size_t MIN_TILES_PER_RECORDER = 32;

/// FUN_1403613f0: draws the terrain tiles of the scene `scene`. Returns an HRESULT.
typedef int32_t TerrainLoop(uint8_t* scene);
/// FUN_140383920: draws one terrain tile. `textures` and the four numbers are what the loop passes every tile: a
/// texture set of the scene, the first and last texture layer for the terrain detail setting, that setting, and the
/// shader variant. `scratch` is not passed by the game: the function keeps a running sum in the stack slot after its
/// sixth argument (`mov [rsp+0x160], r13d`, entry + 0x38), so a caller must give it that slot, or the sum lands on
/// whatever the caller keeps there. Returns an HRESULT.
typedef int32_t TileDraw(void* tile, void* textures, uint32_t first_layer, uint32_t last_layer, int32_t detail,
                         int32_t variant, int32_t scratch);

// declared through the types, so the compiler checks that the detours match the functions they replace
static TerrainLoop terrain_loop_detour;
static TileDraw tile_draw_detour;

static TerrainLoop* g_real_terrain_loop;
static TileDraw* g_real_tile_draw;

/// One tile draw that the loop asked for.
typedef struct {
    void* tile;
    void* textures;
    uint32_t first_layer;
    uint32_t last_layer;
    int32_t detail;
    int32_t variant;
} TileCall;

/// The thread whose tile draws are being noted (the one running the terrain loop), or 0.
static DWORD g_noting_thread;
static TileCall* g_calls;
static size_t g_call_count;
static size_t g_call_capacity;

static WSModRecordCost g_cost = {.forks = "terrain loops", .calls = "tiles"};

/// Notes one tile draw.
///
/// @param call  The draw's arguments.
/// @return False if there is no memory for it.
static bool note_call(const TileCall* call) {
    if (!wsmod_array_reserve((void**)&g_calls, &g_call_capacity, g_call_count + 1, sizeof *g_calls, 2048)) {
        return false;
    }
    g_calls[g_call_count] = *call;
    g_call_count++;
    return true;
}

/// Draws the noted tiles from `first` to before `end` on the calling thread: through its copy while it records, on
/// the game's renderer otherwise.
///
/// @param first  The first, an index into g_calls.
/// @param end    The one after the last.
static void record_tiles(const size_t first, const size_t end) {
    for (size_t i = first; i < end; i++) {
        const TileCall* call = &g_calls[i];
        (void)g_real_tile_draw(call->tile, call->textures, call->first_layer, call->last_layer, call->detail,
                               call->variant, 0);
    }
}

/// Replacement for the tile draw: while the terrain loop runs on this thread, only notes the call. With no memory to
/// note it, draws the tiles noted so far and this one here, in the loop's order, and notes no more this loop.
///
/// @param tile         The tile.
/// @param textures     The scene's texture set.
/// @param first_layer  The first texture layer.
/// @param last_layer   The last texture layer.
/// @param detail       The terrain detail setting.
/// @param variant      The shader variant.
/// @param scratch      The stack slot the function keeps its running sum in (see TileDraw).
/// @return 0 when noted (the HRESULT for success), else what the game's tile draw returns.
static int32_t tile_draw_detour(void* tile, void* textures, const uint32_t first_layer, const uint32_t last_layer,
                                const int32_t detail, const int32_t variant, const int32_t scratch) {
    if (g_noting_thread == GetCurrentThreadId()) {
        const TileCall call = {
                .tile = tile, .textures = textures, .first_layer = first_layer, .last_layer = last_layer,
                .detail = detail, .variant = variant,
            };
        if (note_call(&call)) {
            return 0;
        }
        g_noting_thread = 0;
        record_tiles(0, g_call_count);
        g_call_count = 0;
    }
    return g_real_tile_draw(tile, textures, first_layer, last_layer, detail, variant, scratch);
}

/// Records the noted tiles on the recorders; draws them here, as the game would have, when they are too few to share
/// out, before the renderer has loaded its default vertex shader, while the scene's tile callback is set (code this
/// does not know), or when a listener of d3d11/hooks needs the draws on the immediate context (frame_probe capturing).
///
/// @param scene  The scene the terrain loop drew.
static void record_terrain(const uint8_t* scene) {
    uint32_t flags;
    void* callback;
    memcpy(&flags, scene + SCENE_FLAGS, sizeof flags);
    memcpy(&callback, scene + SCENE_TILE_CALLBACK, sizeof callback);
    const bool unknown = (flags & SCENE_TILE_CALLBACK_FLAG) != 0 && callback;
    const size_t recorders = unknown || !wsmod_game_renderer_shaders_loaded() ||
                             !wsmod_d3d11_recording_allowed(wsmod_game_renderer_context())
                                 ? 1
                                 : wsmod_work_recorders(g_call_count, MIN_TILES_PER_RECORDER, wsmod_recorders_count());
    if (recorders < 2) {
        record_tiles(0, g_call_count);
        return;
    }
    WSModForkReport report;
    if (!wsmod_recorders_fork(g_call_count, recorders, record_tiles, nullptr, nullptr, WSMOD_FORK_ORDERED_PIECES,
                              &report)) {
        wsmod_readiness_give_up("a command list of the terrain could not be finished");
    }
    wsmod_record_cost_add(&g_cost, &report);
}

/// Replacement for the terrain loop: once a frame asks readiness whether to record; if so, runs the loop with the
/// tile draws only noted, then records and plays them back.
///
/// @param scene  The scene whose tiles it draws.
/// @return The game's loop's result (an HRESULT).
static int32_t terrain_loop_detour(uint8_t* scene) {
    if (!wsmod_readiness_frame()) {
        return g_real_terrain_loop(scene);
    }
    g_call_count = 0;
    g_noting_thread = GetCurrentThreadId();
    const int32_t result = g_real_terrain_loop(scene);
    g_noting_thread = 0;
    if (g_call_count != 0) {
        record_terrain(scene);
    }
    return result;
}

/// Checks the bytes of the terrain loop and the tile draw.
bool wsmod_terrain_known() {
    return wsmod_game_image_matches(TERRAIN_LOOP_RVA, TERRAIN_LOOP_BYTES, sizeof TERRAIN_LOOP_BYTES) &&
        wsmod_game_image_matches(TILE_DRAW_RVA, TILE_DRAW_BYTES, sizeof TILE_DRAW_BYTES);
}

/// Sets the cost flag, then adds the tile draw and the terrain loop to the list.
void wsmod_terrain_install(const bool log_cost, WSModHookList* hooks) {
    g_cost.on = log_cost;
    wsmod_hook_list_add(hooks, TILE_DRAW_RVA, (void*)tile_draw_detour, (void**)&g_real_tile_draw);
    wsmod_hook_list_add(hooks, TERRAIN_LOOP_RVA, (void*)terrain_loop_detour, (void**)&g_real_terrain_loop);
}
