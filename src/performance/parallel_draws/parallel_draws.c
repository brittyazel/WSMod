// parallel_draws.c - the terrain's draws, recorded on several threads into command lists and played back
// (see parallel_draws.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "parallel_draws.h"

#include "context_state.h"
#include "options.h"
#include "renderer_copy.h"
#include "router.h"

#include "../../platform/files.h"
#include "../../platform/game_image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/stack_trace.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

#include <stdatomic.h>
#include <stdint.h>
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
/// The texture getters that the renderer's texture bind calls (FUN_14027f460), for each of the three kinds of
/// texture: a view of the texture from a mip level, and its sampler. Each makes what it returns the first time it
/// is asked, without a lock, so they are locked while more than one thread records.
static constexpr uint32_t VIEW_RVAS[] = {0x2a1370, 0x2a4490, 0x2a7350};
static constexpr uint32_t SAMPLER_RVAS[] = {0x2a1560, 0x2a45d0, 0x2a7490};
static constexpr uint8_t VIEW_BYTES[][16] = {
        {0x40, 0x55, 0x53, 0x57, 0x48, 0x8b, 0xec, 0x48, 0x81, 0xec, 0x80, 0x00, 0x00, 0x00, 0x48, 0x83},
        {0x48, 0x89, 0x5c, 0x24, 0x20, 0x57, 0x48, 0x83, 0xec, 0x40, 0x48, 0x83, 0x79, 0x70, 0x00, 0x8b},
        {0x48, 0x89, 0x5c, 0x24, 0x20, 0x57, 0x48, 0x83, 0xec, 0x40, 0x48, 0x83, 0x79, 0x70, 0x00, 0x8b},
    };
static constexpr uint8_t SAMPLER_BYTES[][16] = {
        {0x40, 0x57, 0x48, 0x81, 0xec, 0x80, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x05, 0x40, 0xe2, 0x96, 0x00},
        {0x40, 0x57, 0x48, 0x81, 0xec, 0x80, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x05, 0xd0, 0xb1, 0x96, 0x00},
        {0x40, 0x57, 0x48, 0x81, 0xec, 0x80, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x05, 0x10, 0x83, 0x96, 0x00},
    };
static constexpr size_t TEXTURE_KINDS = 3;
/// Where each kind of texture keeps what the getters return once made: its views by mip level (an array and its
/// length) and its sampler. A getter that finds it there returns it without making anything, so only then can it
/// skip the lock.
static constexpr size_t VIEW_ARRAY[TEXTURE_KINDS] = {0x80, 0x80, 0x140};
static constexpr size_t VIEW_COUNT[TEXTURE_KINDS] = {0x88, 0x88, 0x148};
static constexpr size_t SAMPLER_FIELD[TEXTURE_KINDS] = {0xb0, 0x90, 0x150};
/// The shader getters that the renderer's shader flush calls (FUN_1402798d0): the input layout for a vertex shader
/// variant (FUN_1402a9c10), the vertex shader (FUN_1402a9a70) and the pixel shader (FUN_1402aa830). Each makes the
/// D3D11 object the first time it is asked for, without a lock, so they are locked too.
static constexpr uint32_t LAYOUT_RVA = 0x2a9c10;
static constexpr uint32_t VERTEX_SHADER_RVA = 0x2a9a70;
static constexpr uint32_t PIXEL_SHADER_RVA = 0x2aa830;
/// Where a shader set keeps them once made: input layouts at +0x50 (23 vertex formats per variant), shaders at +0x48.
static constexpr size_t LAYOUT_ARRAY = 0x50;
static constexpr uint32_t LAYOUT_FORMATS = 0x17;
static constexpr size_t SHADER_ARRAY = 0x48;
static constexpr uint8_t SHADER_GETTER_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x55,
    };
/// The scene's flags (+0x84) and the callback the tile draw calls when bit 0x20 is set (+0x290, its data at +0x288):
/// code this does not know, so with it set the tiles are recorded on the main thread alone.
static constexpr size_t SCENE_FLAGS = 0x84;
static constexpr uint32_t SCENE_TILE_CALLBACK_FLAG = 0x20;
static constexpr size_t SCENE_TILE_CALLBACK = 0x290;
/// The renderer's dirty bits (+0x1c08): bits 1, 2 and 4 make its state flush look up and maybe add a rasterizer,
/// depth-stencil and blend state; without them it touches no map.
static constexpr size_t RENDERER_STATE_DIRTY = 0x1c08;
static constexpr uint32_t STATE_OBJECTS_DIRTY = 0x7;
/// The renderer's default vertex shader (+0x2008), which its shader flush loads from disk the first time it needs
/// it: until the game has loaded it, the tiles are recorded on the main thread alone.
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
/// FUN_140279030: binds the rasterizer, depth-stencil and blend states that `renderer`'s cache says are wanted.
typedef void StateFlush(uint8_t* renderer);
/// A texture's view from mip level `mip` (made the first time it is asked for).
typedef void* TextureView(void* texture, uint32_t mip);
/// A texture's sampler (made the first time it is asked for).
typedef void* TextureSampler(void* texture);
/// A shader set's input layout for vertex shader `variant` and vertex format `format` (made the first time).
typedef void* ShaderLayout(void* shaders, uint32_t variant, int32_t format);
/// A shader set's shader `variant` (made the first time it is asked for).
typedef void* ShaderVariant(void* shaders, uint32_t variant);
/// FUN_14003d8f0: takes the lock `lock`, noting it in `holder` for the release. Returns `holder`.
typedef void* LockAcquire(void** holder, void* lock);
/// FUN_14003d880: releases the lock noted in `holder`.
typedef void LockRelease(void** holder);

// declared through the types, so the compiler checks that the detours match the functions they replace
static TerrainLoop terrain_loop_detour;
static TileDraw tile_draw_detour;
static StateFlush state_flush_detour;
static TextureView view_0_detour;
static TextureView view_1_detour;
static TextureView view_2_detour;
static TextureSampler sampler_0_detour;
static TextureSampler sampler_1_detour;
static TextureSampler sampler_2_detour;
static ShaderLayout layout_detour;
static ShaderVariant vertex_shader_detour;
static ShaderVariant pixel_shader_detour;

static TerrainLoop* g_real_terrain_loop;
static TileDraw* g_real_tile_draw;
static StateFlush* g_real_state_flush;
static TextureView* g_real_views[TEXTURE_KINDS];
static TextureSampler* g_real_samplers[TEXTURE_KINDS];
static ShaderLayout* g_real_layout;
static ShaderVariant* g_real_vertex_shader;
static ShaderVariant* g_real_pixel_shader;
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

/// One thread's share of the recording: a copy of the renderer on its own deferred context, and the tiles it draws.
/// recorders[0] is the main thread's; the others each have a thread that waits for `start`.
typedef struct {
    WSModRendererCopy* copy;
    HANDLE thread;
    HANDLE start;
    size_t first; ///< The first tile it draws,
    size_t end; ///< and the one after its last.
    ID3D11CommandList* list; ///< What it recorded, for the main thread to play back.
    HRESULT result;
    uint32_t failures; ///< Constants its copy could not hand out.
    int64_t began; ///< Performance-counter ticks when it started recording,
    int64_t ended; ///< and when its command list was finished.
} Recorder;

static Recorder g_recorders[1 + WSMOD_PARALLEL_DRAWS_MAX_THREADS];
static size_t g_recorder_count; ///< The main thread's, and the threads'.
static atomic_long g_pending; ///< Threads still recording; the last one sets g_done.
static HANDLE g_done;
/// While more than one thread records: the texture and shader getters are locked.
static atomic_bool g_threads_recording;
static SRWLOCK g_getters_lock = SRWLOCK_INIT;
/// Held while a copy's state-object maps are synced with the original's around a flush.
static SRWLOCK g_maps_lock = SRWLOCK_INIT;
/// The renderer at the fork, which every recorder copies.
static uint8_t* g_fork_renderer;

/// Made on the first terrain loop; g_broken stops trying after a failure.
static uint32_t g_threads_wanted;
static WSModRouter* g_router;
static WSModContextState* g_state;
static bool g_ready;
static bool g_broken;

/// Set once a crash has been logged, so only the first is.
static atomic_bool g_crash_logged;

/// The off switch.
static char g_off_path[WSMOD_MAX_PATH];
static bool g_off;
static ULONGLONG g_off_checked_ms;

/// What debug_log_cost adds up between two log lines (only the thread that renders writes it).
typedef struct {
    bool on;
    uint64_t loops;
    uint64_t tiles;
    uint64_t recorders; ///< summed over the loops
    uint64_t failures; ///< constants the copies could not hand out
    int64_t state_ticks; ///< reading the immediate context's state
    int64_t record_ticks; ///< from waking the threads until all had finished their command lists
    int64_t play_ticks; ///< playing them back
    int64_t wake_ticks; ///< from waking the threads until the first of them started
    int64_t main_ticks; ///< the main thread's own share
    int64_t slowest_ticks; ///< from waking the threads until the slowest finished
    ULONGLONG since_ms;
} Cost;

static Cost g_cost;

/// Ticks of the performance counter now.
static int64_t ticks() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

/// Logs and restarts the counts every 10 seconds.
static void cost_log() {
    const ULONGLONG now = GetTickCount64();
    if (g_cost.since_ms == 0) {
        g_cost.since_ms = now;
    }
    const ULONGLONG elapsed = now - g_cost.since_ms;
    if (elapsed < 10000 || g_cost.loops == 0) {
        return;
    }
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    const double ms = 1000.0 / (double)frequency.QuadPart / (double)g_cost.loops;
    wsmod_log("parallel_draws: %.0f terrain loops/s, %.0f tiles each on %.1f threads; per loop: state %.3f ms, "
              "recording %.3f ms (threads awake after %.3f ms, the main thread's share %.3f ms, the slowest done "
              "after %.3f ms), playing back %.3f ms; constants not handed out: %llu",
              (double)g_cost.loops * 1000.0 / (double)elapsed, (double)g_cost.tiles / (double)g_cost.loops,
              (double)g_cost.recorders / (double)g_cost.loops, (double)g_cost.state_ticks * ms,
              (double)g_cost.record_ticks * ms, (double)g_cost.wake_ticks * ms, (double)g_cost.main_ticks * ms,
              (double)g_cost.slowest_ticks * ms, (double)g_cost.play_ticks * ms, g_cost.failures);
    const bool on = g_cost.on;
    memset(&g_cost, 0, sizeof g_cost);
    g_cost.on = on;
    g_cost.since_ms = now;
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

/// Replacement for the tile draw: while the terrain loop runs on this thread, only notes the call.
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

/// Replacement for the state-object flush: on a copy, its maps' headers are the original's before and copied back
/// after, under a lock, so an addition is seen by every renderer (and a map that grows is not left freed under one).
static void state_flush_detour(uint8_t* renderer) {
    Recorder* recorder = recorder_of(renderer);
    uint32_t dirty;
    memcpy(&dirty, renderer + RENDERER_STATE_DIRTY, sizeof dirty);
    if (!recorder || (dirty & STATE_OBJECTS_DIRTY) == 0) {
        g_real_state_flush(renderer); // nothing to look up in the maps
        return;
    }
    AcquireSRWLockExclusive(&g_maps_lock);
    wsmod_renderer_copy_sync_maps(recorder->copy, g_fork_renderer, WSMOD_MAPS_TO_COPY);
    g_real_state_flush(renderer);
    wsmod_renderer_copy_sync_maps(recorder->copy, g_fork_renderer, WSMOD_MAPS_TO_ORIGINAL);
    ReleaseSRWLockExclusive(&g_maps_lock);
}

/// The pointer at `object` + `offset`, read once.
static void* read_pointer(const void* object, const size_t offset) {
    void* value;
    memcpy(&value, (const uint8_t*)object + offset, sizeof value);
    return value;
}

/// Entry `index` of the array of pointers at `object` + `offset`, or nullptr if there is no array.
static void* read_entry(const void* object, const size_t offset, const uint64_t index) {
    const uint8_t* array = read_pointer(object, offset);
    return array ? read_pointer(array, index * sizeof(void*)) : nullptr;
}

/// Begins a getter's call: takes the lock while threads record, unless what it returns is made already (`made`).
///
/// @return Whether it took it, for unlock_getter.
static bool lock_getter(const bool made) {
    if (made || !atomic_load_explicit(&g_threads_recording, memory_order_acquire)) {
        return false;
    }
    AcquireSRWLockExclusive(&g_getters_lock);
    return true;
}

/// Ends a getter's call.
static void unlock_getter(const bool locked) {
    if (locked) {
        ReleaseSRWLockExclusive(&g_getters_lock);
    }
}

/// A texture getter, locked while threads record.
static void* locked_view(const size_t kind, void* texture, const uint32_t mip) {
    uint64_t count;
    memcpy(&count, (const uint8_t*)texture + VIEW_COUNT[kind], sizeof count);
    const bool locked = lock_getter(mip < count && read_entry(texture, VIEW_ARRAY[kind], mip) != nullptr);
    void* view = g_real_views[kind](texture, mip);
    unlock_getter(locked);
    return view;
}

/// A sampler getter, locked while threads record.
static void* locked_sampler(const size_t kind, void* texture) {
    const bool locked = lock_getter(read_pointer(texture, SAMPLER_FIELD[kind]) != nullptr);
    void* sampler = g_real_samplers[kind](texture);
    unlock_getter(locked);
    return sampler;
}

static void* view_0_detour(void* texture, const uint32_t mip) {
    return locked_view(0, texture, mip);
}

static void* view_1_detour(void* texture, const uint32_t mip) {
    return locked_view(1, texture, mip);
}

static void* view_2_detour(void* texture, const uint32_t mip) {
    return locked_view(2, texture, mip);
}

static void* sampler_0_detour(void* texture) {
    return locked_sampler(0, texture);
}

static void* sampler_1_detour(void* texture) {
    return locked_sampler(1, texture);
}

static void* sampler_2_detour(void* texture) {
    return locked_sampler(2, texture);
}

static void* layout_detour(void* shaders, const uint32_t variant, const int32_t format) {
    const bool locked = lock_getter(read_entry(shaders, LAYOUT_ARRAY, (uint64_t)variant * LAYOUT_FORMATS +
                                                (uint64_t)(int64_t)format) != nullptr);
    void* layout = g_real_layout(shaders, variant, format);
    unlock_getter(locked);
    return layout;
}

static void* vertex_shader_detour(void* shaders, const uint32_t variant) {
    const bool locked = lock_getter(read_entry(shaders, SHADER_ARRAY, variant) != nullptr);
    void* shader = g_real_vertex_shader(shaders, variant);
    unlock_getter(locked);
    return shader;
}

static void* pixel_shader_detour(void* shaders, const uint32_t variant) {
    const bool locked = lock_getter(read_entry(shaders, SHADER_ARRAY, variant) != nullptr);
    void* shader = g_real_pixel_shader(shaders, variant);
    unlock_getter(locked);
    return shader;
}

/// Draws a recorder's tiles through its copy, from the state at the fork, into its command list.
static void record_range(Recorder* recorder) {
    recorder->began = ticks();
    ID3D11DeviceContext1* deferred = wsmod_renderer_copy_context(recorder->copy);
    wsmod_context_state_write(g_state, deferred);
    wsmod_renderer_copy_refresh(recorder->copy, g_fork_renderer);
    wsmod_router_set_thread_copy(g_router, wsmod_renderer_copy_object(recorder->copy));
    for (size_t i = recorder->first; i < recorder->end; i++) {
        const TileCall* c = &g_calls[i];
        (void)g_real_tile_draw(c->tile, c->textures, c->first_layer, c->last_layer, c->detail, c->variant, 0);
    }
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
        wsmod_log("parallel_draws: the renderer is not the D3D11 one this knows, terrain drawn as before");
        return false;
    }
    int32_t offsets;
    memcpy(&offsets, renderer + WSMOD_RENDERER_CBUFFER_OFFSETS, sizeof offsets);
    if (offsets == 0) {
        wsmod_log("parallel_draws: the renderer does not bind constants at offsets, terrain drawn as before");
        return false;
    }
    ID3D11Device* device;
    memcpy(&device, renderer + WSMOD_RENDERER_DEVICE, sizeof device);
    g_router = wsmod_router_create(vtable, WSMOD_RENDERER_SLOTS, wsmod_renderer_copy_replacements());
    g_state = wsmod_context_state_create();
    g_done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!g_router || !g_state || !g_done || !make_recorder(&g_recorders[0], device, false)) {
        wsmod_log("parallel_draws: could not make the renderer's copy, terrain drawn as before");
        return false;
    }
    g_recorder_count = 1;
    while (g_recorder_count < 1 + g_threads_wanted && make_recorder(&g_recorders[g_recorder_count], device, true)) {
        g_recorder_count++;
    }
    if (!wsmod_router_install(g_router, renderer)) {
        wsmod_log("parallel_draws: the renderer's vtable changed under it, terrain drawn as before");
        return false;
    }
    wsmod_log("parallel_draws: the terrain's draws are recorded into command lists by the main thread and %zu "
              "other threads, and played back", g_recorder_count - 1);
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
            wsmod_log("parallel_draws: the renderer's vtable is not what it was, from now on terrain is drawn as "
                      "before");
            g_ready = false;
            g_broken = true;
            return true;
        }
        g_off = off;
        wsmod_log("parallel_draws: %s", off ? "off (wsmod\\parallel_draws_off is there)" : "on again");
    }
    return g_off;
}

/// Splits the noted tiles among the recorders, records them (this thread its share, the others theirs), then plays
/// the command lists back in order on the immediate context, keeping its state.
///
/// @param scene  The scene the terrain loop drew.
static void record_and_play(const uint8_t* scene) {
    uint8_t* renderer = *g_renderer_pointer;
    ID3D11DeviceContext1* immediate;
    memcpy(&immediate, renderer + WSMOD_RENDERER_CONTEXT1, sizeof immediate);

    size_t recorders = g_recorder_count;
    const size_t worth = g_call_count / MIN_TILES_PER_RECORDER;
    if (recorders > worth) {
        recorders = worth > 0 ? worth : 1;
    }
    uint32_t flags;
    void* callback;
    memcpy(&flags, scene + SCENE_FLAGS, sizeof flags);
    memcpy(&callback, scene + SCENE_TILE_CALLBACK, sizeof callback);
    void* default_vs;
    memcpy(&default_vs, renderer + RENDERER_DEFAULT_VS, sizeof default_vs);
    if (((flags & SCENE_TILE_CALLBACK_FLAG) != 0 && callback) || !default_vs) {
        recorders = 1;
    }

    const int64_t start = ticks();
    void* holder = nullptr;
    g_lock(&holder, renderer + WSMOD_RENDERER_LOCK);
    wsmod_context_state_read(g_state, immediate);
    g_unlock(&holder);
    g_fork_renderer = renderer;
    for (size_t i = 0; i < recorders; i++) {
        g_recorders[i].first = g_call_count * i / recorders;
        g_recorders[i].end = g_call_count * (i + 1) / recorders;
    }
    const int64_t forked = ticks();

    atomic_store_explicit(&g_threads_recording, recorders > 1, memory_order_release);
    atomic_store_explicit(&g_pending, (long)(recorders - 1), memory_order_release);
    for (size_t i = 1; i < recorders; i++) {
        SetEvent(g_recorders[i].start);
    }
    record_range(&g_recorders[0]);
    if (recorders > 1) {
        WaitForSingleObject(g_done, INFINITE);
    }
    atomic_store_explicit(&g_threads_recording, false, memory_order_release);
    wsmod_context_state_clear(g_state); // each deferred context holds its own references now
    const int64_t recorded = ticks();

    bool all_finished = true;
    g_lock(&holder, renderer + WSMOD_RENDERER_LOCK);
    for (size_t i = 0; i < recorders; i++) {
        if (SUCCEEDED(g_recorders[i].result)) {
            ID3D11DeviceContext1_ExecuteCommandList(immediate, g_recorders[i].list, TRUE);
        }
        else {
            all_finished = false;
        }
    }
    g_unlock(&holder);
    uint32_t failures = 0;
    for (size_t i = 0; i < recorders; i++) {
        if (g_recorders[i].list) {
            ID3D11CommandList_Release(g_recorders[i].list);
            g_recorders[i].list = nullptr;
        }
        failures += g_recorders[i].failures;
    }
    if (!all_finished) {
        wsmod_log("parallel_draws: a command list could not be finished, from now on terrain is drawn as before");
        (void)wsmod_router_uninstall(g_router, renderer);
        g_ready = false;
        g_broken = true;
    }
    if (g_cost.on) {
        const int64_t end = ticks();
        g_cost.loops++;
        g_cost.tiles += g_call_count;
        g_cost.recorders += recorders;
        g_cost.failures += failures;
        g_cost.state_ticks += forked - start;
        g_cost.record_ticks += recorded - forked;
        g_cost.play_ticks += end - recorded;
        int64_t first_awake = recorders > 1 ? INT64_MAX : forked;
        int64_t last_done = forked;
        for (size_t i = 0; i < recorders; i++) {
            if (i > 0 && g_recorders[i].began < first_awake) {
                first_awake = g_recorders[i].began;
            }
            if (g_recorders[i].ended > last_done) {
                last_done = g_recorders[i].ended;
            }
        }
        g_cost.wake_ticks += first_awake - forked;
        g_cost.main_ticks += g_recorders[0].ended - g_recorders[0].began;
        g_cost.slowest_ticks += last_done - forked;
        cost_log();
    }
}

/// Replacement for the terrain loop: runs it with the tile draws only noted, then records and plays them back.
static int32_t terrain_loop_detour(uint8_t* scene) {
    if (!get_ready() || switched_off()) {
        return g_real_terrain_loop(scene);
    }
    g_call_count = 0;
    g_noting_thread = GetCurrentThreadId();
    const int32_t result = g_real_terrain_loop(scene);
    g_noting_thread = 0;
    if (g_call_count != 0) {
        record_and_play(scene);
    }
    return result;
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
    const bool recording = atomic_load_explicit(&g_threads_recording, memory_order_acquire);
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

/// Hooks the texture getters of the three kinds, and the shader getters.
///
/// @return False if one cannot be hooked.
static bool hook_texture_getters() {
    TextureView* const views[TEXTURE_KINDS] = {view_0_detour, view_1_detour, view_2_detour};
    TextureSampler* const samplers[TEXTURE_KINDS] = {sampler_0_detour, sampler_1_detour, sampler_2_detour};
    for (size_t i = 0; i < TEXTURE_KINDS; i++) {
        if (!wsmod_hook_install(VIEW_RVAS[i], (void*)views[i], (void**)&g_real_views[i]) ||
            !wsmod_hook_install(SAMPLER_RVAS[i], (void*)samplers[i], (void**)&g_real_samplers[i])) {
            return false;
        }
    }
    return wsmod_hook_install(LAYOUT_RVA, (void*)layout_detour, (void**)&g_real_layout) &&
        wsmod_hook_install(VERTEX_SHADER_RVA, (void*)vertex_shader_detour, (void**)&g_real_vertex_shader) &&
        wsmod_hook_install(PIXEL_SHADER_RVA, (void*)pixel_shader_detour, (void**)&g_real_pixel_shader);
}

/// Reads the settings, checks the game's code, then hooks the terrain loop, the tile draw, the state flush and the
/// texture getters.
///
/// @param settings  The [parallel_draws] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    WSModParallelDrawsOptions options;
    char error[160];
    if (!wsmod_parallel_draws_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("parallel_draws: [parallel_draws] rejected, nothing changed (%s)", error);
        return;
    }
    bool known = code_matches(TERRAIN_LOOP_RVA, TERRAIN_LOOP_BYTES, sizeof TERRAIN_LOOP_BYTES) &&
        code_matches(TILE_DRAW_RVA, TILE_DRAW_BYTES, sizeof TILE_DRAW_BYTES) &&
        code_matches(STATE_FLUSH_RVA, STATE_FLUSH_BYTES, sizeof STATE_FLUSH_BYTES) &&
        code_matches(LOCK_RVA, LOCK_BYTES, sizeof LOCK_BYTES) &&
        code_matches(UNLOCK_RVA, UNLOCK_BYTES, sizeof UNLOCK_BYTES);
    known = known && code_matches(LAYOUT_RVA, SHADER_GETTER_BYTES, sizeof SHADER_GETTER_BYTES) &&
        code_matches(VERTEX_SHADER_RVA, SHADER_GETTER_BYTES, sizeof SHADER_GETTER_BYTES) &&
        code_matches(PIXEL_SHADER_RVA, SHADER_GETTER_BYTES, sizeof SHADER_GETTER_BYTES);
    for (size_t i = 0; known && i < TEXTURE_KINDS; i++) {
        known = code_matches(VIEW_RVAS[i], VIEW_BYTES[i], sizeof VIEW_BYTES[i]) &&
            code_matches(SAMPLER_RVAS[i], SAMPLER_BYTES[i], sizeof SAMPLER_BYTES[i]);
    }
    if (!known) {
        wsmod_log("parallel_draws: the renderer's code is not the build this knows, nothing changed");
        return;
    }
    g_lock = (LockAcquire*)wsmod_game_image_rva_to_ptr(LOCK_RVA, 1);
    g_unlock = (LockRelease*)wsmod_game_image_rva_to_ptr(UNLOCK_RVA, 1);
    g_renderer_pointer = (uint8_t* const*)wsmod_game_image_rva_to_ptr(RENDERER_POINTER_RVA, sizeof(void*));
    g_renderer_vtable = (void* const*)wsmod_game_image_rva_to_ptr(RENDERER_VTABLE_RVA, sizeof(void*));
    g_threads_wanted = options.threads;
    g_cost.on = options.debug_log_cost;
    if (!wsmod_files_install_path(OFF_SWITCH_PATH, g_off_path, sizeof g_off_path)) {
        g_off_path[0] = '\0';
    }
    if (!AddVectoredExceptionHandler(1, log_crash)) {
        wsmod_log("parallel_draws: could not watch for crashes (they would not be logged)");
    }
    if (!hook_texture_getters() ||
        !wsmod_hook_install(STATE_FLUSH_RVA, (void*)state_flush_detour, (void**)&g_real_state_flush) ||
        !wsmod_hook_install(TILE_DRAW_RVA, (void*)tile_draw_detour, (void**)&g_real_tile_draw) ||
        !wsmod_hook_install(TERRAIN_LOOP_RVA, (void*)terrain_loop_detour, (void**)&g_real_terrain_loop)) {
        wsmod_log("parallel_draws: hook failed, terrain drawn as before");
        return;
    }
    wsmod_log("parallel_draws: hooked the terrain loop; recording starts with the first frame (%u threads besides the "
              "main one)", options.threads);
}

const WSModFeature wsmod_parallel_draws_feature = {
        .name = "parallel_draws",
        .enabled_by_default = false,
        .description = WSMOD_PARALLEL_DRAWS_DESCRIPTION,
        .default_settings = WSMOD_PARALLEL_DRAWS_DEFAULT_SETTINGS,
        .keys = WSMOD_PARALLEL_DRAWS_KEYS,
        .apply = apply,
    };
