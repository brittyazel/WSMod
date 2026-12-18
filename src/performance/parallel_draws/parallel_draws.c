// parallel_draws.c - the terrain's and the scene's models' draws, recorded on several threads into command lists
// and played back
// (see parallel_draws.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "parallel_draws.h"

#include "context_state.h"
#include "game_locks.h"
#include "options.h"
#include "pass_census.h"
#include "renderer_copy.h"
#include "router.h"

#include "../../platform/d3d11_hooks.h"
#include "../../platform/files.h"
#include "../../platform/game_image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/process.h"
#include "../../platform/stack_trace.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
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
/// The render queue's pass runner, FUN_1407c2170(queue, pass, mask): sorts the pass's items the first time, groups
/// consecutive items with the same handler into batches and calls the handler's draw once per batch.
static constexpr uint32_t PASS_RUN_RVA = 0x7c2170;
static constexpr uint8_t PASS_RUN_BYTES[] = {
        0x89, 0x54, 0x24, 0x10, 0x48, 0x89, 0x4c, 0x24, 0x08, 0x53, 0x57, 0x41, 0x54, 0x41, 0x55, 0x48,
    };
/// The pass whose models are recorded: pass 0 of the main scene (FUN_14035ff70), the call that returns to RVA
/// 0x360368. Pass 0 of the shadow map's view (returning to 0x361395) stays on the main thread, as shadows changes
/// its every draw.
static constexpr uint32_t MODEL_PASS_SITE = 0x360368;
static constexpr int32_t MODEL_PASS = 0;
/// The handlers' draws (the fourth function of each handler's vtable): the five of the model renderer's handlers (its
/// objects at +0x5d0 to +0x630), models (FUN_1403283c0) first, and FUN_1402d2ba0 (another mesh draw seen in the
/// same pass). Only the models' are recorded on other threads; the others are noted too, to keep the runner's order.
static constexpr size_t BATCH_KINDS = 6;
static constexpr size_t MODEL_KIND = 0;
static constexpr uint32_t BATCH_DRAW_RVAS[BATCH_KINDS] = {0x3283c0, 0x32abb0, 0x32af00, 0x32c4d0, 0x32c620, 0x2d2ba0};
static constexpr uint8_t BATCH_DRAW_BYTES[BATCH_KINDS][16] = {
        {0x4c, 0x8b, 0xdc, 0x49, 0x89, 0x5b, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56},
        {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48},
        {0x4c, 0x8b, 0xdc, 0x55, 0x53, 0x56, 0x57, 0x41, 0x55, 0x41, 0x57, 0x49, 0x8d, 0xab, 0x48, 0xfa},
        {0x48, 0x81, 0xec, 0xf8, 0x00, 0x00, 0x00, 0x49, 0x8b, 0x01, 0x4c, 0x8d, 0x44, 0x24, 0x40, 0x48},
        {0x40, 0x53, 0x55, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81, 0xec, 0x10},
        {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57},
    };
/// Models are recorded only after this many frames on the feature's renderer: two of their draw's helpers set up
/// static data the first time they run, which the main thread has done by then.
static constexpr uint64_t WARM_UP_FRAMES = 300;
/// Fewer batches than this per recorder are not worth waking a thread for.
static constexpr size_t MIN_BATCHES_PER_RECORDER = 8;
/// What a model batch costs to record besides its items, in items: measured at 600 m (2026-12-18), a batch takes
/// about 0.0012 ms and an item about 0.0002 ms.
static constexpr uint64_t BATCH_COST_IN_ITEMS = 6;

/// The renderer's flush of its D3D11 state objects before a draw, FUN_140279030: looks the rasterizer, depth-stencil
/// and blend states up in its three maps, making and adding any it has not made yet.
static constexpr uint32_t STATE_FLUSH_RVA = 0x279030;
static constexpr uint8_t STATE_FLUSH_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x18, 0x55, 0x56, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8b, 0xec, 0x48,
    };
/// The game's lock acquire (FUN_14003d8f0) and release (FUN_14003d880), which the renderer takes around its calls
/// on the immediate context.
static constexpr uint32_t LOCK_RVA = 0x3d8f0;
static constexpr uint8_t LOCK_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xda, 0x48, 0x8b, 0xf9,
    };
static constexpr uint32_t UNLOCK_RVA = 0x3d880;
static constexpr uint8_t UNLOCK_BYTES[] = {
        0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0x19, 0x48, 0x8b, 0x43, 0x08, 0x48, 0x83, 0xf8,
    };
/// The scene's flags (+0x84) and the callback the tile draw calls when bit 0x20 is set (+0x290, its data at +0x288):
/// code this does not know, so with it set the tiles are drawn as before.
static constexpr size_t SCENE_FLAGS = 0x84;
static constexpr uint32_t SCENE_TILE_CALLBACK_FLAG = 0x20;
static constexpr size_t SCENE_TILE_CALLBACK = 0x290;
/// The renderer's dirty bits (+0x1c08): bits 1, 2 and 4 make its state flush look up and maybe add a rasterizer,
/// depth-stencil and blend state; without them it touches no map.
static constexpr size_t RENDERER_STATE_DIRTY = 0x1c08;
static constexpr uint32_t STATE_OBJECTS_DIRTY = 0x7;
/// The three state-object maps the flush looks the wanted states up in, by dirty bit (1 rasterizer, 2 depth-stencil,
/// 4 blend), and where in the renderer the wanted state's description is. A map's header: entries (+0x00), buckets
/// (+0x08), the bucket array (+0x10), the hash function (+0x18) and the compare function (+0x20); a bucket is a chain
/// of entries: hash (+0x00), next (+0x08), the description (+0x10).
static constexpr size_t STATE_KINDS = 3;
static constexpr size_t STATE_MAP[STATE_KINDS] = {0x1c38, 0x1ca0, 0x1df0};
static constexpr size_t STATE_DESCRIPTION[STATE_KINDS] = {0x1c0c, 0x1c6c, 0x1ce8};
static constexpr size_t MAP_BUCKET_COUNT = 0x08;
static constexpr size_t MAP_BUCKETS = 0x10;
static constexpr size_t MAP_HASH = 0x18;
static constexpr size_t MAP_EQUAL = 0x20;
/// What the flush sets in the depth-stencil description before it hashes it: DepthEnable (+0x1c6c) from the write
/// mask (+0x1c70) and the comparison (+0x1c74), and with StencilEnable (+0x1c78) the back face (+0x1c90, 16 bytes)
/// from the front face (+0x1c80).
static constexpr size_t DEPTH_ENABLE = 0x1c6c;
static constexpr size_t DEPTH_WRITE_MASK = 0x1c70;
static constexpr size_t DEPTH_FUNC = 0x1c74;
static constexpr size_t STENCIL_ENABLE = 0x1c78;
static constexpr size_t STENCIL_FRONT = 0x1c80;
static constexpr size_t STENCIL_BACK = 0x1c90;
static constexpr int32_t COMPARISON_ALWAYS = 8;
/// The renderer's default vertex shader (+0x2008), which its shader flush loads from disk the first time it needs
/// it: until the game has loaded it, nothing is recorded.
static constexpr size_t RENDERER_DEFAULT_VS = 0x2008;
/// Fewer tiles than this per recorder are not worth waking a thread for.
static constexpr size_t MIN_TILES_PER_RECORDER = 32;
/// The file whose presence turns the feature off while the game runs, and how often it is looked for.
#define OFF_SWITCH_PATH "wsmod\\parallel_draws_off"
static constexpr ULONGLONG OFF_SWITCH_CHECK_MS = 1000;

/// The pointer to the renderer object (PTR_140c65670), and the vtable of the D3D11 renderer (C_140b61270).
static constexpr uint32_t RENDERER_POINTER_RVA = 0xc65670;
static constexpr uint32_t RENDERER_VTABLE_RVA = 0xb61270;

/// FUN_1403613f0: draws the terrain tiles of the scene `scene`. Returns an HRESULT.
typedef int32_t TerrainLoop(uint8_t* scene);
/// FUN_140383920: draws one terrain tile. `textures` and the four numbers are what the loop passes every tile: a
/// texture set of the scene, the first and last texture layer for the terrain detail setting, that setting, and the
/// shader variant. `scratch` is not passed by the game: the function keeps a running sum in the stack slot after its
/// sixth argument (`mov [rsp+0x160], r13d`, entry + 0x38), so a caller must give it that slot, or the sum lands on
/// whatever the caller keeps there. Returns an HRESULT.
typedef int32_t TileDraw(void* tile, void* textures, uint32_t first_layer, uint32_t last_layer, int32_t detail,
                         int32_t variant, int32_t scratch);
/// FUN_1407c2170: draws pass `pass` of the render queue `queue`, the items whose mask has a bit of `mask`. Returns an
/// HRESULT.
typedef uint64_t PassRun(void* queue, int32_t pass, uint32_t mask);
/// A handler's draw: draws `count` items of pass `pass` (`items`, which the runner reuses for the next batch).
/// `previous` is the first item of the batch before when it had the same handler, else nullptr: the draw then skips
/// state that batch set already; with nullptr it sets everything. Returns an HRESULT.
typedef uint64_t BatchDraw(void* handler, int32_t pass, uint32_t mask, void* const* items, uint64_t count,
                           void* previous);
/// FUN_140279030: binds the rasterizer, depth-stencil and blend states that `renderer`'s cache says are wanted.
typedef void StateFlush(uint8_t* renderer);
/// A state map's hash function: the hash of the description at `description`.
typedef uint64_t StateHash(const void* description);
/// A state map's compare function: nonzero when the descriptions at `description` and `stored` are the same.
typedef int32_t StateEqual(const void* description, const void* stored);
/// FUN_14003d8f0: takes the lock `lock`, noting it in `holder` for the release. Returns `holder`.
typedef void* LockAcquire(void** holder, void* lock);
/// FUN_14003d880: releases the lock noted in `holder`.
typedef void LockRelease(void** holder);

// declared through the types, so the compiler checks that the detours match the functions they replace
static TerrainLoop terrain_loop_detour;
static TileDraw tile_draw_detour;
static StateFlush state_flush_detour;
static PassRun pass_run_detour;
static BatchDraw batch_0_detour;
static BatchDraw batch_1_detour;
static BatchDraw batch_2_detour;
static BatchDraw batch_3_detour;
static BatchDraw batch_4_detour;
static BatchDraw batch_5_detour;

static TerrainLoop* g_real_terrain_loop;
static TileDraw* g_real_tile_draw;
static StateFlush* g_real_state_flush;
static PassRun* g_real_pass_run;
static BatchDraw* g_real_batch_draws[BATCH_KINDS];
static LockAcquire* g_lock;
static LockRelease* g_unlock;
static uint8_t* const* g_renderer_pointer;
static void* const* g_renderer_vtable;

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

/// One batch that the runner asked a handler to draw.
typedef struct {
    size_t kind; ///< Which handler's draw (an index into BATCH_DRAW_RVAS).
    void* handler;
    int32_t pass;
    uint32_t mask;
    size_t first_item; ///< Its items, in g_items.
    uint64_t count;
    void* previous;
} BatchCall;

/// The thread whose batches are being noted (the one running the model pass), or 0.
static DWORD g_noting_batches;
static BatchCall* g_batches;
static size_t g_batch_count;
static size_t g_batch_capacity;
static void** g_items;
static size_t g_item_count;
static size_t g_item_capacity;
/// The first batch that the recorders' ranges count from.
static size_t g_batch_base;

/// Draws the noted calls from `first` to before `end` on the calling thread (through its copy, while it records).
typedef void RecordRange(size_t first, size_t end);
/// How much drawing noted call `index` is, compared with the others, for sharing the calls out evenly.
typedef uint64_t CallWeight(size_t index);

/// One thread's share of the recording: a copy of the renderer on its own deferred context, and the calls it draws.
/// recorders[0] is the main thread's; the others each have a thread that waits for `start`.
typedef struct {
    WSModRendererCopy* copy;
    HANDLE thread;
    HANDLE start;
    size_t first; ///< The first call it draws (a tile or a batch),
    size_t end; ///< and the one after its last.
    ID3D11CommandList* list; ///< What it recorded, for the main thread to play back.
    HRESULT result;
    uint32_t failures; ///< Constants its copy could not hand out.
    int64_t began; ///< Performance-counter ticks when it started recording,
    int64_t ended; ///< and when its command list was finished.
    uint64_t weight; ///< Its calls' weight (share_out).
} Recorder;

static Recorder g_recorders[1 + WSMOD_PARALLEL_DRAWS_MAX_THREADS];
static size_t g_recorder_count; ///< The main thread's, and the threads'.
static atomic_long g_pending; ///< Threads still recording; the last one sets g_done.
static HANDLE g_done;
/// Held while a copy's state-object maps are synced with the original's around a flush; what it cost, for
/// debug_log_cost (as game_locks counts its own).
static SRWLOCK g_maps_lock = SRWLOCK_INIT;
static atomic_ullong g_maps_taken;
static atomic_ullong g_maps_shared;
static atomic_ullong g_maps_waited;
static atomic_llong g_maps_wait_ticks;
/// Whether the locks' cost is counted (debug_log_cost): the counters are shared by every thread, so they are left
/// alone otherwise.
static bool g_counting;
/// The renderer at the fork, which every recorder copies, and what each records.
static uint8_t* g_fork_renderer;
static RecordRange* g_record;
/// Made on the first terrain loop; g_broken stops trying after a failure.
static uint32_t g_threads_wanted;
static WSModRouter* g_router;
static WSModContextState* g_state;
static bool g_ready;
static bool g_broken;
static uint64_t g_frames; ///< Terrain loops run since the feature got ready: about the frames.
static bool g_census; ///< debug_log_passes

/// Set once a crash has been logged, so only the first is.
static atomic_bool g_crash_logged;

/// The off switch: a file whose presence turns the feature off while the game runs.
static char g_off_path[WSMOD_MAX_PATH];
static bool g_off;
static ULONGLONG g_off_checked_ms;

/// What debug_log_cost adds up between two log lines for one kind of recording, the terrain or the models (only the
/// thread that renders writes it).
typedef struct {
    const char* forks; ///< What a fork is, for the log: "terrain loops", "model passes".
    const char* calls; ///< What it records: "tiles", "batches".
    bool on;
    uint64_t loops;
    uint64_t tiles; ///< calls recorded, summed over the loops
    uint64_t recorders; ///< summed over the loops
    uint64_t failures; ///< constants the copies could not hand out
    int64_t state_ticks; ///< reading the immediate context's state
    int64_t record_ticks; ///< from waking the threads until all had finished their command lists
    int64_t play_ticks; ///< playing them back
    int64_t wake_ticks; ///< from waking the threads until the first of them started
    int64_t main_ticks; ///< the main thread's own share
    int64_t slowest_ticks; ///< from waking the threads until the slowest finished
    int64_t fastest_ticks; ///< from waking the threads until the fastest finished
    uint64_t maps_taken; ///< the state-object maps' lock: times taken exclusive (the flush may add a state),
    uint64_t maps_shared; ///< times taken shared (it only looks them up),
    uint64_t maps_waited; ///< times a thread waited for it,
    int64_t maps_wait_ticks; ///< and the waiting, summed over the threads
    WSModGameLocksCost game; ///< the same for game_locks' lock
    uint64_t share_calls[1 + WSMOD_PARALLEL_DRAWS_MAX_THREADS]; ///< each recorder's calls,
    uint64_t share_weight[1 + WSMOD_PARALLEL_DRAWS_MAX_THREADS]; ///< their weight,
    int64_t share_ticks[1 + WSMOD_PARALLEL_DRAWS_MAX_THREADS]; ///< and its recording time, summed over the loops
    ULONGLONG since_ms;
} Cost;

static Cost g_terrain_cost = {.forks = "terrain loops", .calls = "tiles"};
static Cost g_model_cost = {.forks = "model passes", .calls = "batches"};

/// Ticks of the performance counter now.
static int64_t ticks() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

/// Logs and restarts `cost`'s counts every 10 seconds.
static void cost_log(Cost* cost) {
    const ULONGLONG now = GetTickCount64();
    if (cost->since_ms == 0) {
        cost->since_ms = now;
    }
    const ULONGLONG elapsed = now - cost->since_ms;
    if (elapsed < 10000 || cost->loops == 0) {
        return;
    }
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    const double ms = 1000.0 / (double)frequency.QuadPart / (double)cost->loops;
    wsmod_log("parallel_draws: %.0f %s/s, %.0f %s each on %.1f threads; each: state %.3f ms, recording %.3f ms "
              "(threads awake after %.3f ms, the main thread's share %.3f ms, the slowest done after %.3f ms), "
              "playing back %.3f ms; constants not handed out: %llu",
              (double)cost->loops * 1000.0 / (double)elapsed, cost->forks, (double)cost->tiles / (double)cost->loops,
              cost->calls, (double)cost->recorders / (double)cost->loops, (double)cost->state_ticks * ms,
              (double)cost->record_ticks * ms, (double)cost->wake_ticks * ms, (double)cost->main_ticks * ms,
              (double)cost->slowest_ticks * ms, (double)cost->play_ticks * ms, cost->failures);
    wsmod_log("parallel_draws: %s, each: the fastest thread done after %.3f ms; state-object maps' lock taken shared "
              "%.1f times, exclusive %.1f times, waited for %.1f times, %.3f ms waiting; game_locks' lock taken %.1f "
              "times, waited for %.1f times, %.3f ms waiting",
              cost->forks, (double)cost->fastest_ticks * ms, (double)cost->maps_shared / (double)cost->loops,
              (double)cost->maps_taken / (double)cost->loops,
              (double)cost->maps_waited / (double)cost->loops, (double)cost->maps_wait_ticks * ms,
              (double)cost->game.taken / (double)cost->loops, (double)cost->game.waited / (double)cost->loops,
              (double)cost->game.wait_ticks * ms);
    char shares[512] = "";
    size_t used = 0;
    for (size_t i = 0; i < 1 + WSMOD_PARALLEL_DRAWS_MAX_THREADS && cost->share_calls[i] != 0 && used < sizeof shares;
         i++) {
        const int n = snprintf(shares + used, sizeof shares - used, "%s%.1f/%.0f/%.3f", i ? ", " : "",
                               (double)cost->share_calls[i] / (double)cost->loops,
                               (double)cost->share_weight[i] / (double)cost->loops,
                               (double)cost->share_ticks[i] * ms);
        used += n > 0 ? (size_t)n : sizeof shares;
    }
    wsmod_log("parallel_draws: %s, each thread's share (calls/weight/ms, the main thread's first): %s", cost->forks,
              shares);
    const Cost kept = {.forks = cost->forks, .calls = cost->calls, .on = cost->on, .since_ms = now};
    *cost = kept;
}

/// Notes one tile draw.
///
/// @return False if there is no memory for it.
static bool note_call(const TileCall* call) {
    if (g_call_count == g_call_capacity) {
        const size_t capacity = g_call_capacity ? 2 * g_call_capacity : 2048;
        TileCall* grown = realloc(g_calls, capacity * sizeof *grown);
        if (!grown) {
            return false;
        }
        g_calls = grown;
        g_call_capacity = capacity;
    }
    g_calls[g_call_count++] = *call;
    return true;
}

/// Draws the noted tiles from `first` to before `end` on the calling thread: through its copy while it records, on
/// the game's renderer otherwise.
static void record_tiles(const size_t first, const size_t end) {
    for (size_t i = first; i < end; i++) {
        const TileCall* c = &g_calls[i];
        (void)g_real_tile_draw(c->tile, c->textures, c->first_layer, c->last_layer, c->detail, c->variant, 0);
    }
}

/// Replacement for the tile draw: while the terrain loop runs on this thread, only notes the call. With no memory to
/// note it, draws the tiles noted so far and this one here, in the loop's order, and notes no more this loop.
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

/// The recorder whose copy is `renderer`, or nullptr when it is the game's own.
static Recorder* recorder_of(const void* renderer) {
    for (size_t i = 0; i < g_recorder_count; i++) {
        if (wsmod_renderer_copy_is(g_recorders[i].copy, renderer)) {
            return &g_recorders[i];
        }
    }
    return nullptr;
}

/// Whether the description at `description` is in the state map whose header is at `map`, looked up the way the
/// flush does. Reads the map only: call with g_maps_lock held, shared at least.
static bool in_state_map(const uint8_t* map, const void* description) {
    uint64_t bucket_count;
    const uint64_t* const* buckets;
    StateHash* hash;
    StateEqual* equal;
    memcpy(&bucket_count, map + MAP_BUCKET_COUNT, sizeof bucket_count);
    memcpy(&buckets, map + MAP_BUCKETS, sizeof buckets);
    memcpy(&hash, map + MAP_HASH, sizeof hash);
    memcpy(&equal, map + MAP_EQUAL, sizeof equal);
    if (bucket_count == 0 || !buckets || !hash || !equal) {
        return false;
    }
    const uint64_t wanted = hash(description);
    for (const uint64_t* entry = buckets[wanted % bucket_count]; entry; entry = (const uint64_t*)entry[1]) {
        if (entry[0] == wanted && equal(description, entry + 2) != 0) {
            return true;
        }
    }
    return false;
}

/// Whether every state that `copy`'s flush will look up (its `dirty` bits) is in the game's maps already, so the
/// flush only reads them. First makes the changes the flush makes to the depth-stencil description before hashing
/// it (on the copy, where the flush makes them again). Call with g_maps_lock held, shared at least.
static bool states_known(uint8_t* copy, const uint32_t dirty) {
    if ((dirty & 2) != 0) {
        int32_t write_mask;
        int32_t func;
        int32_t stencil;
        memcpy(&write_mask, copy + DEPTH_WRITE_MASK, sizeof write_mask);
        memcpy(&func, copy + DEPTH_FUNC, sizeof func);
        memcpy(&stencil, copy + STENCIL_ENABLE, sizeof stencil);
        const int32_t enable = write_mask == 0 && func == COMPARISON_ALWAYS ? 0 : 1;
        memcpy(copy + DEPTH_ENABLE, &enable, sizeof enable);
        if (stencil == 1) {
            memcpy(copy + STENCIL_BACK, copy + STENCIL_FRONT, 16);
        }
    }
    for (size_t i = 0; i < STATE_KINDS; i++) {
        if ((dirty & (1u << i)) != 0 && !in_state_map(g_fork_renderer + STATE_MAP[i], copy + STATE_DESCRIPTION[i])) {
            return false;
        }
    }
    return true;
}

/// Takes g_maps_lock, shared or exclusive, counting the waits for debug_log_cost.
static void take_maps_lock(const bool exclusive) {
    if (!g_counting) {
        if (exclusive) {
            AcquireSRWLockExclusive(&g_maps_lock);
        }
        else {
            AcquireSRWLockShared(&g_maps_lock);
        }
        return;
    }
    const bool taken = exclusive ? TryAcquireSRWLockExclusive(&g_maps_lock) : TryAcquireSRWLockShared(&g_maps_lock);
    if (!taken) {
        const int64_t before = ticks();
        if (exclusive) {
            AcquireSRWLockExclusive(&g_maps_lock);
        }
        else {
            AcquireSRWLockShared(&g_maps_lock);
        }
        atomic_fetch_add_explicit(&g_maps_waited, 1, memory_order_relaxed);
        atomic_fetch_add_explicit(&g_maps_wait_ticks, ticks() - before, memory_order_relaxed);
    }
    atomic_fetch_add_explicit(exclusive ? &g_maps_taken : &g_maps_shared, 1, memory_order_relaxed);
}

/// Replacement for the state-object flush. On a copy, its maps' headers are the original's before the flush. When
/// every state it wants is in the maps already (nearly always), the flush only reads them and runs under the shared
/// lock, alongside the other threads'; otherwise it may add to them and runs under the exclusive lock, and the
/// headers are copied back after, so an addition is seen by every renderer (and a map that grows is not left freed
/// under one).
static void state_flush_detour(uint8_t* renderer) {
    Recorder* recorder = recorder_of(renderer);
    uint32_t dirty;
    memcpy(&dirty, renderer + RENDERER_STATE_DIRTY, sizeof dirty);
    if ((dirty & STATE_OBJECTS_DIRTY) == 0) {
        g_real_state_flush(renderer); // nothing to look up in the maps
        return;
    }
    if (!recorder) {
        // the game's own renderer: while threads record (from another of the game's threads, as the thread that
        // renders records through its copy), it may add to the maps they read, so it waits for them
        const bool recording = wsmod_game_locks_recording();
        if (recording) {
            take_maps_lock(true);
        }
        g_real_state_flush(renderer);
        if (recording) {
            ReleaseSRWLockExclusive(&g_maps_lock);
        }
        return;
    }
    take_maps_lock(false);
    if (states_known(renderer, dirty)) {
        wsmod_renderer_copy_sync_maps(recorder->copy, g_fork_renderer, WSMOD_MAPS_TO_COPY);
        g_real_state_flush(renderer);
        ReleaseSRWLockShared(&g_maps_lock);
        return;
    }
    ReleaseSRWLockShared(&g_maps_lock);
    take_maps_lock(true);
    wsmod_renderer_copy_sync_maps(recorder->copy, g_fork_renderer, WSMOD_MAPS_TO_COPY);
    g_real_state_flush(renderer);
    wsmod_renderer_copy_sync_maps(recorder->copy, g_fork_renderer, WSMOD_MAPS_TO_ORIGINAL);
    ReleaseSRWLockExclusive(&g_maps_lock);
}

/// Records the noted model batches from `first` to before `end` (counted from g_batch_base). The first has no batch
/// before it on this thread's context, so it is drawn as the first of its pass (no `previous`): it sets everything.
static void record_batches(const size_t first, const size_t end) {
    for (size_t i = first; i < end; i++) {
        const BatchCall* b = &g_batches[g_batch_base + i];
        (void)g_real_batch_draws[b->kind](b->handler, b->pass, b->mask, &g_items[b->first_item], b->count,
                                          i == first ? nullptr : b->previous);
    }
}

/// Draws a recorder's share through its copy, from the state at the fork, into its command list.
static void record_range(Recorder* recorder) {
    recorder->began = ticks();
    ID3D11DeviceContext1* deferred = wsmod_renderer_copy_context(recorder->copy);
    wsmod_context_state_write(g_state, deferred);
    wsmod_renderer_copy_refresh(recorder->copy, g_fork_renderer);
    wsmod_router_set_thread_copy(g_router, wsmod_renderer_copy_object(recorder->copy));
    g_record(recorder->first, recorder->end);
    wsmod_router_set_thread_copy(g_router, nullptr);
    recorder->list = nullptr;
    recorder->result = ID3D11DeviceContext1_FinishCommandList(deferred, FALSE, &recorder->list);
    wsmod_renderer_copy_drop_references(recorder->copy);
    recorder->failures = wsmod_renderer_copy_failures(recorder->copy);
    recorder->ended = ticks();
}

/// A recording thread: records its share each time it is started, and the last one to finish wakes the main thread.
/// Runs for as long as the process does.
[[noreturn]] static DWORD WINAPI recorder_thread(void* parameter) {
    Recorder* recorder = parameter;
    for (;;) {
        WaitForSingleObject(recorder->start, INFINITE);
        record_range(recorder);
        if (atomic_fetch_sub_explicit(&g_pending, 1, memory_order_acq_rel) == 1) {
            SetEvent(g_done);
        }
    }
}

/// Makes a recorder: its copy and, unless it is the main thread's, its thread.
///
/// @return False if something could not be made; the reason is logged.
static bool make_recorder(Recorder* recorder, ID3D11Device* device, const bool with_thread) {
    recorder->copy = wsmod_renderer_copy_create(device, wsmod_router_copy_vtable(g_router));
    if (!recorder->copy) {
        return false;
    }
    // the graphics features (terrain_fine_detail's ground grain) are told about the draws recorded on it
    ID3D11DeviceContext* deferred = (ID3D11DeviceContext*)wsmod_renderer_copy_context(recorder->copy);
    if (!wsmod_d3d11_watch_deferred(deferred)) {
        wsmod_log("parallel_draws: the graphics features are not told about the draws recorded on other threads");
    }
    if (!with_thread) {
        return true;
    }
    recorder->start = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    recorder->thread = recorder->start ? CreateThread(nullptr, 0, recorder_thread, recorder, 0, nullptr) : nullptr;
    if (!recorder->thread) {
        wsmod_log("parallel_draws: could not start a recording thread (error %lu)", GetLastError());
        return false;
    }
    return true;
}

/// On the first terrain loop: checks the renderer, then makes the router, the recorders and the state, and installs
/// the router.
///
/// @return Whether the draws can be recorded.
static bool get_ready() {
    if (g_ready || g_broken) {
        return g_ready;
    }
    uint8_t* renderer = *g_renderer_pointer;
    if (!renderer) {
        return false; // not made yet: try again next time
    }
    g_broken = true; // unless everything below works
    void* const* vtable;
    memcpy(&vtable, renderer, sizeof vtable);
    if (vtable != g_renderer_vtable) {
        wsmod_log("parallel_draws: the renderer is not the D3D11 one this knows, the game draws as before");
        return false;
    }
    int32_t offsets;
    memcpy(&offsets, renderer + WSMOD_RENDERER_CBUFFER_OFFSETS, sizeof offsets);
    if (offsets == 0) {
        wsmod_log("parallel_draws: the renderer does not bind constants at offsets, the game draws as before");
        return false;
    }
    ID3D11Device* device;
    memcpy(&device, renderer + WSMOD_RENDERER_DEVICE, sizeof device);
    g_router = wsmod_router_create(vtable, WSMOD_RENDERER_SLOTS, wsmod_renderer_copy_replacements());
    g_state = wsmod_context_state_create();
    g_done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!g_router || !g_state || !g_done || !make_recorder(&g_recorders[0], device, false)) {
        wsmod_log("parallel_draws: could not make the renderer's copy, the game draws as before");
        return false;
    }
    g_recorder_count = 1;
    while (g_recorder_count < 1 + g_threads_wanted && make_recorder(&g_recorders[g_recorder_count], device, true)) {
        g_recorder_count++;
    }
    if (!wsmod_router_install(g_router, renderer)) {
        wsmod_log("parallel_draws: the renderer's vtable changed under it, the game draws as before");
        return false;
    }
    wsmod_log("parallel_draws: the terrain's and the main scene's models' draws are recorded into command lists by "
              "the main thread and %zu other threads, and played back", g_recorder_count - 1);
    g_broken = false;
    g_ready = true;
    return true;
}

/// Whether the off switch is set, looked for once a second; puts the renderer's own vtable back while it is.
static bool switched_off() {
    const ULONGLONG now = GetTickCount64();
    if (now - g_off_checked_ms < OFF_SWITCH_CHECK_MS) {
        return g_off;
    }
    g_off_checked_ms = now;
    const bool off = g_off_path[0] != '\0' && wsmod_files_exists(g_off_path);
    if (off != g_off) {
        uint8_t* renderer = *g_renderer_pointer;
        const bool swapped = off ? wsmod_router_uninstall(g_router, renderer)
                                 : wsmod_router_install(g_router, renderer);
        if (!swapped) {
            wsmod_log("parallel_draws: the renderer's vtable is not what it was, from now on the game draws as before");
            g_ready = false;
            g_broken = true;
            return true;
        }
        g_off = off;
        wsmod_log("parallel_draws: %s", off ? "off (wsmod\\parallel_draws_off is there)" : "on again");
    }
    return g_off;
}

/// How many recorders `count` calls are worth, at least `per_recorder` each; 1 when the renderer has not loaded its
/// default vertex shader yet (see RENDERER_DEFAULT_VS).
static size_t recorders_for(const size_t count, const size_t per_recorder) {
    void* default_vs;
    memcpy(&default_vs, *g_renderer_pointer + RENDERER_DEFAULT_VS, sizeof default_vs);
    const size_t worth = count / per_recorder;
    if (!default_vs || worth < 2) {
        return 1;
    }
    return worth < g_recorder_count ? worth : g_recorder_count;
}

/// Gives each of `recorders` recorders a run of the `count` noted calls, the runs in order and about as heavy as
/// each other by `weight` (nullptr: every call alike).
static void share_out(const size_t count, const size_t recorders, CallWeight* weight) {
    if (!weight) {
        for (size_t i = 0; i < recorders; i++) {
            g_recorders[i].first = count * i / recorders;
            g_recorders[i].end = count * (i + 1) / recorders;
            g_recorders[i].weight = g_recorders[i].end - g_recorders[i].first;
        }
        return;
    }
    uint64_t total = 0;
    for (size_t i = 0; i < count; i++) {
        total += weight(i);
    }
    size_t call = 0;
    uint64_t so_far = 0;
    for (size_t r = 0; r < recorders; r++) {
        g_recorders[r].first = call;
        const uint64_t until = total * (r + 1) / recorders;
        // at least one call each, and leave one for each recorder after this one
        while (call < count - (recorders - 1 - r) && (call == g_recorders[r].first || so_far < until)) {
            so_far += weight(call);
            call++;
        }
        g_recorders[r].end = r + 1 == recorders ? count : call;
    }
    for (size_t r = 0; r < recorders; r++) {
        g_recorders[r].weight = 0;
        for (size_t i = g_recorders[r].first; i < g_recorders[r].end; i++) {
            g_recorders[r].weight += weight(i);
        }
    }
}

/// Splits `count` noted calls among `recorders` recorders (share_out), records them with `record` (this thread its
/// share, the others theirs), then plays the command lists back in order on the immediate context, keeping its state.
static void fork_record_play(const size_t count, const size_t recorders, RecordRange* record, CallWeight* weight,
                             Cost* cost) {
    uint8_t* renderer = *g_renderer_pointer;
    ID3D11DeviceContext1* immediate;
    memcpy(&immediate, renderer + WSMOD_RENDERER_CONTEXT1, sizeof immediate);
    g_record = record;

    const int64_t start = ticks();
    void* holder = nullptr;
    g_lock(&holder, renderer + WSMOD_RENDERER_LOCK);
    wsmod_context_state_read(g_state, immediate);
    g_unlock(&holder);
    g_fork_renderer = renderer;
    share_out(count, recorders, weight);
    const int64_t forked = ticks();

    wsmod_game_locks_set_recording(recorders > 1);
    atomic_store_explicit(&g_pending, (long)(recorders - 1), memory_order_release);
    for (size_t i = 1; i < recorders; i++) {
        SetEvent(g_recorders[i].start);
    }
    record_range(&g_recorders[0]);
    if (recorders > 1) {
        WaitForSingleObject(g_done, INFINITE);
    }
    wsmod_game_locks_set_recording(false);
    wsmod_context_state_clear(g_state); // each deferred context holds its own references now
    const int64_t recorded = ticks();

    bool all_finished = true;
    uint32_t growth[WSMOD_RENDERER_COUNTS] = {};
    for (size_t i = 0; i < recorders; i++) {
        wsmod_renderer_copy_count_growth(g_recorders[i].copy, growth);
    }
    g_lock(&holder, renderer + WSMOD_RENDERER_LOCK);
    wsmod_renderer_copy_add_counts(renderer, growth); // the game's counts include the recorded draws
    for (size_t i = 0; i < recorders; i++) {
        if (SUCCEEDED(g_recorders[i].result)) {
            ID3D11DeviceContext1_ExecuteCommandList(immediate, g_recorders[i].list, TRUE);
        }
        else {
            all_finished = false;
        }
    }
    g_unlock(&holder);
    wsmod_d3d11_played_back((ID3D11DeviceContext*)immediate); // what was played back drew into the bound targets
    uint32_t failures = 0;
    for (size_t i = 0; i < recorders; i++) {
        if (g_recorders[i].list) {
            ID3D11CommandList_Release(g_recorders[i].list);
            g_recorders[i].list = nullptr;
        }
        failures += g_recorders[i].failures;
    }
    if (!all_finished) {
        wsmod_log("parallel_draws: a command list could not be finished, from now on the game draws as before");
        (void)wsmod_router_uninstall(g_router, renderer);
        g_ready = false;
        g_broken = true;
    }
    if (cost->on) {
        const int64_t end = ticks();
        cost->loops++;
        cost->tiles += count;
        cost->recorders += recorders;
        cost->failures += failures;
        cost->state_ticks += forked - start;
        cost->record_ticks += recorded - forked;
        cost->play_ticks += end - recorded;
        int64_t first_awake = recorders > 1 ? INT64_MAX : forked;
        int64_t last_done = forked;
        int64_t first_done = INT64_MAX;
        for (size_t i = 0; i < recorders; i++) {
            if (i > 0 && g_recorders[i].began < first_awake) {
                first_awake = g_recorders[i].began;
            }
            if (g_recorders[i].ended > last_done) {
                last_done = g_recorders[i].ended;
            }
            if (g_recorders[i].ended < first_done) {
                first_done = g_recorders[i].ended;
            }
        }
        cost->wake_ticks += first_awake - forked;
        cost->main_ticks += g_recorders[0].ended - g_recorders[0].began;
        cost->slowest_ticks += last_done - forked;
        cost->fastest_ticks += first_done - forked;
        for (size_t i = 0; i < recorders; i++) {
            cost->share_calls[i] += g_recorders[i].end - g_recorders[i].first;
            cost->share_weight[i] += g_recorders[i].weight;
            cost->share_ticks[i] += g_recorders[i].ended - g_recorders[i].began;
        }
        cost->maps_taken += atomic_exchange_explicit(&g_maps_taken, 0, memory_order_relaxed);
        cost->maps_shared += atomic_exchange_explicit(&g_maps_shared, 0, memory_order_relaxed);
        cost->maps_waited += atomic_exchange_explicit(&g_maps_waited, 0, memory_order_relaxed);
        cost->maps_wait_ticks += atomic_exchange_explicit(&g_maps_wait_ticks, 0, memory_order_relaxed);
        WSModGameLocksCost game;
        wsmod_game_locks_take_cost(&game);
        cost->game.taken += game.taken;
        cost->game.waited += game.waited;
        cost->game.wait_ticks += game.wait_ticks;
        cost_log(cost);
    }
}

/// Records the noted tiles on the recorders; draws them here, as the game would have, when they are too few to share
/// out or while the scene's tile callback is set (code this does not know).
///
/// @param scene  The scene the terrain loop drew.
static void record_terrain(const uint8_t* scene) {
    uint32_t flags;
    void* callback;
    memcpy(&flags, scene + SCENE_FLAGS, sizeof flags);
    memcpy(&callback, scene + SCENE_TILE_CALLBACK, sizeof callback);
    const bool unknown = (flags & SCENE_TILE_CALLBACK_FLAG) != 0 && callback;
    const size_t recorders = unknown ? 1 : recorders_for(g_call_count, MIN_TILES_PER_RECORDER);
    if (recorders < 2) {
        record_tiles(0, g_call_count);
        return;
    }
    fork_record_play(g_call_count, recorders, record_tiles, nullptr, &g_terrain_cost);
}

/// Replacement for the terrain loop: runs it with the tile draws only noted, then records and plays them back.
static int32_t terrain_loop_detour(uint8_t* scene) {
    if (!get_ready() || switched_off()) {
        g_frames += g_ready ? 1 : 0;
        return g_real_terrain_loop(scene);
    }
    g_call_count = 0;
    g_noting_thread = GetCurrentThreadId();
    const int32_t result = g_real_terrain_loop(scene);
    g_noting_thread = 0;
    if (g_call_count != 0) {
        record_terrain(scene);
    }
    g_frames++;
    return result;
}

/// Makes room for `more` entries of `size` bytes in the array `*array`, which holds `count` of `*capacity`.
///
/// @return False if there is no memory for them.
static bool grow(void** array, size_t* capacity, const size_t count, const size_t more, const size_t size) {
    if (count + more <= *capacity) {
        return true;
    }
    size_t wanted = *capacity ? 2 * *capacity : 1024;
    while (wanted < count + more) {
        wanted *= 2;
    }
    void* grown = realloc(*array, wanted * size);
    if (!grown) {
        return false;
    }
    *array = grown;
    *capacity = wanted;
    return true;
}

/// Draws the noted batches from `first` to before `end` here, on the immediate context, as the runner would have.
static void draw_batches(const size_t first, const size_t end) {
    for (size_t i = first; i < end; i++) {
        const BatchCall* b = &g_batches[i];
        (void)g_real_batch_draws[b->kind](b->handler, b->pass, b->mask, &g_items[b->first_item], b->count,
                                          b->previous);
    }
}

/// A handler's draw while the model pass runs on this thread: notes the batch (copying its items, as the runner
/// reuses their array) instead of drawing it. With no memory to note it, draws the batches noted so far and this one
/// here, in the runner's order, and notes no more this pass.
static uint64_t note_batch(const size_t kind, void* handler, const int32_t pass, const uint32_t mask,
                           void* const* items, const uint64_t count, void* previous) {
    if (g_noting_batches == GetCurrentThreadId()) {
        if (grow((void**)&g_batches, &g_batch_capacity, g_batch_count, 1, sizeof *g_batches) &&
            grow((void**)&g_items, &g_item_capacity, g_item_count, count, sizeof *g_items)) {
            memcpy(&g_items[g_item_count], items, count * sizeof *items);
            g_batches[g_batch_count++] = (BatchCall){
                    .kind = kind, .handler = handler, .pass = pass, .mask = mask, .first_item = g_item_count,
                    .count = count, .previous = previous,
                };
            g_item_count += count;
            return 0;
        }
        g_noting_batches = 0;
        draw_batches(0, g_batch_count);
        g_batch_count = 0;
        g_item_count = 0;
    }
    return g_real_batch_draws[kind](handler, pass, mask, items, count, previous);
}

static uint64_t batch_0_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(0, handler, pass, mask, items, count, previous);
}

static uint64_t batch_1_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(1, handler, pass, mask, items, count, previous);
}

static uint64_t batch_2_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(2, handler, pass, mask, items, count, previous);
}

static uint64_t batch_3_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(3, handler, pass, mask, items, count, previous);
}

static uint64_t batch_4_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(4, handler, pass, mask, items, count, previous);
}

static uint64_t batch_5_detour(void* handler, const int32_t pass, const uint32_t mask, void* const* items,
                               const uint64_t count, void* previous) {
    return note_batch(5, handler, pass, mask, items, count, previous);
}

/// A model batch's weight for share_out: its items, and what the batch itself costs (counted from g_batch_base).
static uint64_t batch_weight(const size_t index) {
    return g_batches[g_batch_base + index].count + BATCH_COST_IN_ITEMS;
}

/// Draws the noted batches of the model pass in the runner's order: other handlers' batches before the models'
/// here, the models' recorded on the recorders and played back, other handlers' batches after them here. When
/// another handler's batch comes between two of the models', or there are too few to share out, all are drawn here.
static void draw_model_pass() {
    size_t first = 0;
    while (first < g_batch_count && g_batches[first].kind != MODEL_KIND) {
        first++;
    }
    size_t end = first;
    while (end < g_batch_count && g_batches[end].kind == MODEL_KIND) {
        end++;
    }
    size_t later = end;
    while (later < g_batch_count && g_batches[later].kind != MODEL_KIND) {
        later++;
    }
    const size_t recorders = recorders_for(end - first, MIN_BATCHES_PER_RECORDER);
    if (later != g_batch_count || recorders < 2) {
        draw_batches(0, g_batch_count);
        return;
    }
    draw_batches(0, first);
    g_batch_base = first;
    fork_record_play(end - first, recorders, record_batches, batch_weight, &g_model_cost);
    draw_batches(end, g_batch_count);
}

/// Whether the model pass can be recorded now.
static bool models_recordable() {
    return g_ready && !g_off && g_recorder_count > 1 && g_frames >= WARM_UP_FRAMES;
}

/// Replacement for the render queue's pass runner: for the main scene's model pass, runs it with the handlers'
/// draws only noted, then draws them (draw_model_pass); every other pass as it was. Counts each for
/// debug_log_passes.
static uint64_t pass_run_detour(void* queue, const int32_t pass, const uint32_t mask) {
    const void* return_address = __builtin_return_address(0);
    const uint32_t site = wsmod_game_image_contains(return_address)
                              ? (uint32_t)((uintptr_t)return_address - wsmod_game_image_base())
                              : 0;
    const int64_t start = g_census ? ticks() : 0;
    uint64_t result;
    if (site == MODEL_PASS_SITE && pass == MODEL_PASS && models_recordable()) {
        g_batch_count = 0;
        g_item_count = 0;
        g_noting_batches = GetCurrentThreadId();
        result = g_real_pass_run(queue, pass, mask);
        g_noting_batches = 0;
        draw_model_pass();
    }
    else {
        result = g_real_pass_run(queue, pass, mask);
    }
    if (g_census) {
        wsmod_pass_census_add(site, queue, pass, mask, ticks() - start);
    }
    return result;
}

/// Hooks the pass runner and the handlers' draws.
///
/// @return False if one cannot be hooked; the reason is logged.
static bool hook_passes() {
    BatchDraw* const detours[BATCH_KINDS] = {
            batch_0_detour, batch_1_detour, batch_2_detour, batch_3_detour, batch_4_detour, batch_5_detour,
        };
    for (size_t i = 0; i < BATCH_KINDS; i++) {
        if (!wsmod_hook_install(BATCH_DRAW_RVAS[i], (void*)detours[i], (void**)&g_real_batch_draws[i])) {
            return false;
        }
    }
    return wsmod_hook_install(PASS_RUN_RVA, (void*)pass_run_detour, (void**)&g_real_pass_run);
}

/// Which recorder runs on the calling thread: its index, or -1 for a thread that is not a recording thread.
static int recorder_thread_index() {
    const DWORD self = GetCurrentThreadId();
    for (size_t i = 1; i < g_recorder_count; i++) {
        if (g_recorders[i].thread && GetThreadId(g_recorders[i].thread) == self) {
            return (int)i;
        }
    }
    return -1;
}

/// A vectored exception handler: logs the first access violation on a recording thread, or on any thread while
/// threads record, with its stack, then lets the exception go on as it would have.
static LONG WINAPI log_crash(EXCEPTION_POINTERS* exception) {
    const EXCEPTION_RECORD* record = exception->ExceptionRecord;
    if (record->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    const int recorder = recorder_thread_index();
    const bool recording = wsmod_game_locks_recording();
    if ((recorder < 0 && !recording) || atomic_exchange(&g_crash_logged, true)) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    char where[WSMOD_MAX_PATH + 32];
    wsmod_stack_describe_address((uint64_t)(uintptr_t)record->ExceptionAddress, where, sizeof where);
    const CONTEXT* c = exception->ContextRecord;
    wsmod_log("parallel_draws: access violation at %s (%s 0x%llx) on thread %lu (%s, threads %s recording); "
              "rax %llx rbx %llx rcx %llx rdx %llx rsi %llx rdi %llx r8 %llx r9 %llx",
              where, record->NumberParameters > 0 && record->ExceptionInformation[0] ? "writing" : "reading",
              record->NumberParameters > 1 ? (unsigned long long)record->ExceptionInformation[1] : 0ull,
              GetCurrentThreadId(), recorder < 0 ? "not a recording thread" : "a recording thread",
              recording ? "were" : "were not", c->Rax, c->Rbx, c->Rcx, c->Rdx, c->Rsi, c->Rdi, c->R8, c->R9);
    wsmod_stack_log_context("parallel_draws: the stack at the access violation", c);
    return EXCEPTION_CONTINUE_SEARCH;
}

/// Checks that `rva` holds `bytes`.
static bool code_matches(const uint32_t rva, const uint8_t* bytes, const size_t size) {
    const uint8_t* code = wsmod_game_image_rva_to_ptr(rva, size);
    return code && memcmp(code, bytes, size) == 0;
}

/// Reads the settings, checks the game's code, then hooks the game's lazy code (game_locks), the state flush, the
/// tile draw and the terrain loop.
///
/// @param settings  The [parallel_draws] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    WSModParallelDrawsOptions options;
    char error[160];
    if (!wsmod_parallel_draws_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("parallel_draws: [parallel_draws] rejected, nothing changed (%s)", error);
        return;
    }
    bool known = code_matches(PASS_RUN_RVA, PASS_RUN_BYTES, sizeof PASS_RUN_BYTES) &&
        code_matches(TERRAIN_LOOP_RVA, TERRAIN_LOOP_BYTES, sizeof TERRAIN_LOOP_BYTES) &&
        code_matches(TILE_DRAW_RVA, TILE_DRAW_BYTES, sizeof TILE_DRAW_BYTES) &&
        code_matches(STATE_FLUSH_RVA, STATE_FLUSH_BYTES, sizeof STATE_FLUSH_BYTES) &&
        code_matches(LOCK_RVA, LOCK_BYTES, sizeof LOCK_BYTES) &&
        code_matches(UNLOCK_RVA, UNLOCK_BYTES, sizeof UNLOCK_BYTES);
    for (size_t i = 0; known && i < BATCH_KINDS; i++) {
        known = code_matches(BATCH_DRAW_RVAS[i], BATCH_DRAW_BYTES[i], sizeof BATCH_DRAW_BYTES[i]);
    }
    if (!known) {
        wsmod_log("parallel_draws: the renderer's code is not the build this knows, nothing changed");
        return;
    }
    g_lock = (LockAcquire*)wsmod_game_image_rva_to_ptr(LOCK_RVA, 1);
    g_unlock = (LockRelease*)wsmod_game_image_rva_to_ptr(UNLOCK_RVA, 1);
    g_renderer_pointer = (uint8_t* const*)wsmod_game_image_rva_to_ptr(RENDERER_POINTER_RVA, sizeof(void*));
    g_renderer_vtable = (void* const*)wsmod_game_image_rva_to_ptr(RENDERER_VTABLE_RVA, sizeof(void*));
    g_threads_wanted = wsmod_parallel_draws_threads(&options, wsmod_process_physical_cores(),
                                                    (uint32_t)GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    g_terrain_cost.on = options.debug_log_cost;
    g_model_cost.on = options.debug_log_cost;
    g_census = options.debug_log_passes;
    g_counting = options.debug_log_cost;
    if (!wsmod_files_install_path(OFF_SWITCH_PATH, g_off_path, sizeof g_off_path)) {
        g_off_path[0] = '\0';
    }
    if (!AddVectoredExceptionHandler(1, log_crash)) {
        wsmod_log("parallel_draws: could not watch for crashes (they would not be logged)");
    }
    if (!wsmod_game_locks_install()) {
        wsmod_log("parallel_draws: the game's lazy code cannot be locked, nothing changed");
        return;
    }
    if (!hook_passes() ||
        !wsmod_hook_install(STATE_FLUSH_RVA, (void*)state_flush_detour, (void**)&g_real_state_flush) ||
        !wsmod_hook_install(TILE_DRAW_RVA, (void*)tile_draw_detour, (void**)&g_real_tile_draw) ||
        !wsmod_hook_install(TERRAIN_LOOP_RVA, (void*)terrain_loop_detour, (void**)&g_real_terrain_loop)) {
        wsmod_log("parallel_draws: hook failed, the game draws as before");
        return;
    }
    wsmod_log("parallel_draws: hooked the terrain loop and the render queue; recording starts with the first frame "
              "(%u threads besides the main one), the models' after %llu frames", g_threads_wanted,
              (unsigned long long)WARM_UP_FRAMES);
}

const WSModFeature wsmod_parallel_draws_feature = {
        .name = "parallel_draws",
        .enabled_by_default = false,
        .description = WSMOD_PARALLEL_DRAWS_DESCRIPTION,
        .default_settings = WSMOD_PARALLEL_DRAWS_DEFAULT_SETTINGS,
        .keys = WSMOD_PARALLEL_DRAWS_KEYS,
        .apply = apply,
    };
