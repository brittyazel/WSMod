// game_locks.c - the hooks that lock the game's lazy code while threads record (see game_locks.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "game_locks.h"

#include "left_loads.h"
#include "recorders.h"
#include "view_array.h"

#include "../../platform/clock.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

// ---------------------------------------------------------------------------------------------------------------
// the functions, build 16042

/// The texture getters that the renderer's texture bind (FUN_14027f460) calls, for each of the three kinds of
/// texture: a view of the texture from a mip level, and its sampler, each made the first time it is asked for.
static constexpr size_t TEXTURE_KINDS = 3;
static constexpr uint32_t VIEW_RVAS[TEXTURE_KINDS] = {0x2a1370, 0x2a4490, 0x2a7350};
static constexpr uint32_t SAMPLER_RVAS[TEXTURE_KINDS] = {0x2a1560, 0x2a45d0, 0x2a7490};
static constexpr uint8_t VIEW_BYTES[TEXTURE_KINDS][16] = {
        {0x40, 0x55, 0x53, 0x57, 0x48, 0x8b, 0xec, 0x48, 0x81, 0xec, 0x80, 0x00, 0x00, 0x00, 0x48, 0x83},
        {0x48, 0x89, 0x5c, 0x24, 0x20, 0x57, 0x48, 0x83, 0xec, 0x40, 0x48, 0x83, 0x79, 0x70, 0x00, 0x8b},
        {0x48, 0x89, 0x5c, 0x24, 0x20, 0x57, 0x48, 0x83, 0xec, 0x40, 0x48, 0x83, 0x79, 0x70, 0x00, 0x8b},
    };
static constexpr uint8_t SAMPLER_BYTES[TEXTURE_KINDS][16] = {
        {0x40, 0x57, 0x48, 0x81, 0xec, 0x80, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x05, 0x40, 0xe2, 0x96, 0x00},
        {0x40, 0x57, 0x48, 0x81, 0xec, 0x80, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x05, 0xd0, 0xb1, 0x96, 0x00},
        {0x40, 0x57, 0x48, 0x81, 0xec, 0x80, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x05, 0x10, 0x83, 0x96, 0x00},
    };
/// The function those getters lengthen a texture's array of views with (nothing else calls it).
static constexpr uint32_t VIEW_GROW_RVA = 0x2a2ff0;
static constexpr uint8_t VIEW_GROW_BYTES[16] = {
        0x48, 0x89, 0x5c, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48,
    };
/// Where each kind of texture keeps them once made: its views by mip level (a WSModViewArray), its sampler.
static constexpr size_t VIEW_ARRAY[TEXTURE_KINDS] = {0x80, 0x80, 0x140};
static constexpr size_t SAMPLER_FIELD[TEXTURE_KINDS] = {0xb0, 0x90, 0x150};

/// The shader getters that the renderer's shader flush (FUN_1402798d0) calls: the input layout for a vertex shader
/// variant, the vertex shader and the pixel shader, each made the first time it is asked for.
static constexpr uint32_t LAYOUT_RVA = 0x2a9c10;
static constexpr uint32_t VERTEX_SHADER_RVA = 0x2a9a70;
static constexpr uint32_t PIXEL_SHADER_RVA = 0x2aa830;
static constexpr uint8_t SHADER_GETTER_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x55,
    };
/// Where a shader set keeps them once made: input layouts at +0x50 (23 vertex formats per variant), shaders at +0x48.
static constexpr size_t LAYOUT_ARRAY = 0x50;
static constexpr uint32_t LAYOUT_FORMATS = 0x17;
static constexpr size_t SHADER_ARRAY = 0x48;

/// The resources' "resolve" methods (vtable slot 4), which every getter of theirs calls first: when the resource
/// has a finished load waiting (a pointer at `pending`), they upload it, release the loader and clear the field;
/// otherwise they do nothing. Textures of the three kinds (C_140b61d40, C_140b61db0, C_140b61e20) and four buffer
/// classes (C_140b618d0, C_140b61940, C_140b619b0, C_140b61aa0). Their code begins `push rbx; sub rsp, 0x20;
/// mov rbx, rcx; mov rcx, [rcx + pending]; test rcx, rcx`.
static constexpr size_t RESOLVES = 7;
static constexpr uint32_t RESOLVE_RVAS[RESOLVES] = {
        0x2a1960, 0x2a4ae0, 0x2a7890, 0x28d470, 0x2905b0, 0x293230,
        0x297920
    };
static constexpr uint8_t RESOLVE_PENDING[RESOLVES] = {0x60, 0x60, 0x60, 0x68, 0x70, 0x68, 0x30};
static constexpr uint8_t RESOLVE_BYTES[16] = {
        0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xd9, 0x48, 0x8b, 0x49, 0x00, 0x48, 0x85, 0xc9,
    };
static constexpr size_t RESOLVE_PENDING_AT = 12; // the byte of RESOLVE_BYTES that is `pending`

/// A texture handle's (C_140b616b0) resolve (slot 4, FUN_1402890b0): the first time, it picks its texture's mip
/// level and asks for it; then it finishes its texture's waiting upload. And its texture getter (slot 7,
/// FUN_1402891f0), which calls the resolve and finishes the upload too. Nothing to do once both bits of its flags
/// (+0x24) are set and its texture source (+0x8) has no upload waiting (+0x60).
static constexpr uint32_t HANDLE_RESOLVE_RVA = 0x2890b0;
static constexpr uint32_t HANDLE_TEXTURE_RVA = 0x2891f0;
static constexpr uint8_t HANDLE_RESOLVE_BYTES[] = {
        0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x20, 0x8b, 0x41, 0x24, 0x48, 0x8b, 0xf2,
    };
static constexpr uint8_t HANDLE_TEXTURE_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x83, 0xec, 0x30, 0xf6,
    };
static constexpr size_t HANDLE_SOURCE = 0x8;
static constexpr size_t HANDLE_FLAGS = 0x24;
static constexpr uint32_t HANDLE_RESOLVED = 0x3;
static constexpr size_t SOURCE_PENDING = 0x60;

/// The shader sets' resolves (slot 4), which every bind of a set calls first: while the set's file is still loading
/// (a load job at `pending`), they wait for the job with no time limit. FUN_1402962d0 is the vertex and pixel shader
/// sets' (C_140b61ea8, C_140b61ed8: job at +0x40), FUN_1402ab7c0 C_140b61f10's (job at +0x28). The game's job wait
/// helps run jobs on a thread of its job system (the one that renders) and only waits on any other, so a recording
/// thread hands such a resolve to the thread that renders (see shader_resolve).
static constexpr size_t SHADER_RESOLVES = 2;
static constexpr uint32_t SHADER_RESOLVE_RVAS[SHADER_RESOLVES] = {0x2962d0, 0x2ab7c0};
static constexpr size_t SHADER_RESOLVE_PENDING[SHADER_RESOLVES] = {0x40, 0x28};
static constexpr uint8_t SHADER_RESOLVE_BYTES[SHADER_RESOLVES][16] = {
        {0x40, 0x56, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x83, 0x79, 0x40, 0x00, 0x4c},
        {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xd9, 0x48, 0x8b, 0x49, 0x28, 0x48, 0x85, 0xc9},
    };

/// A texture's view from mip level `mip`.
typedef void* TextureView(void* texture, uint32_t mip);
/// A texture's sampler.
typedef void* TextureSampler(void* texture);
/// A shader set's input layout for vertex shader `variant` and vertex format `format`.
typedef void* ShaderLayout(void* shaders, uint32_t variant, int32_t format);
/// A shader set's shader `variant`.
typedef void* ShaderVariant(void* shaders, uint32_t variant);
/// A resource's resolve (slot 4). `context` is the budget the game's getters pass (ResolveBudget), which
/// each resolve hands to the resource's loader.
typedef uint64_t Resolve(void* resource, void* context);
/// A texture handle's texture getter (slot 7).
typedef void* HandleTexture(void* handle);
/// A shader set's resolve (slot 4). `budget` is what the game's binds pass: how long the job may be waited for.
typedef uint64_t ShaderResolve(void* set, void* budget);

// declared through the types, so the compiler checks that the detours match the functions they replace
static TextureView view_0_detour;
static TextureView view_1_detour;
static TextureView view_2_detour;
static TextureSampler sampler_0_detour;
static TextureSampler sampler_1_detour;
static TextureSampler sampler_2_detour;
static ShaderLayout layout_detour;
static ShaderVariant vertex_shader_detour;
static ShaderVariant pixel_shader_detour;
static Resolve resolve_0_detour;
static Resolve resolve_1_detour;
static Resolve resolve_2_detour;
static Resolve resolve_3_detour;
static Resolve resolve_4_detour;
static Resolve resolve_5_detour;
static Resolve resolve_6_detour;
static Resolve handle_resolve_detour;
static HandleTexture handle_texture_detour;
static ShaderResolve shader_resolve_0_detour;
static ShaderResolve shader_resolve_1_detour;

static TextureView* g_real_views[TEXTURE_KINDS];
static WSModViewArrayGrow* g_view_grow; ///< The game's, called and not hooked.
static TextureSampler* g_real_samplers[TEXTURE_KINDS];
static ShaderLayout* g_real_layout;
static ShaderVariant* g_real_vertex_shader;
static ShaderVariant* g_real_pixel_shader;
static Resolve* g_real_resolves[RESOLVES];
static Resolve* g_real_handle_resolve;
static HandleTexture* g_real_handle_texture;
static ShaderResolve* g_real_shader_resolves[SHADER_RESOLVES];

// ---------------------------------------------------------------------------------------------------------------
// the lock: taken again by the thread that holds it

static atomic_bool g_recording;
static DWORD g_main_thread; ///< The thread that started the recording (the one that renders).
/// The recording threads (wsmod_game_locks_add_recording_thread): with the thread that renders, the only ones that
/// take the lock or leave resolves; the game's own threads (its streaming threads finishing loads) never do. A
/// recording thread missing from the list would be taken for one of the game's: it would make things without the lock
/// and wait in the game's loader. So the list has room for every recorder but the main thread's.
static constexpr size_t RECORDING_THREADS_MAX = WSMOD_MAX_RECORDERS - 1;
static DWORD g_recording_threads[RECORDING_THREADS_MAX];
static atomic_size_t g_recording_thread_count;
static SRWLOCK g_lock = SRWLOCK_INIT;
static atomic_ulong g_owner; ///< The thread that holds g_lock, or 0.
static uint32_t g_depth; ///< How many times it has taken it (only that thread reads or writes it).
static atomic_ullong g_taken;
static atomic_ullong g_waited;
static atomic_llong g_wait_ticks;

/// Whether thread `id` is one of the recording threads.
///
/// @param id  The thread's id.
/// @return True if wsmod_game_locks_add_recording_thread listed it.
static bool is_recording_thread(const DWORD id) {
    const size_t count = atomic_load_explicit(&g_recording_thread_count, memory_order_acquire);
    for (size_t i = 0; i < count; i++) {
        if (g_recording_threads[i] == id) {
            return true;
        }
    }
    return false;
}

/// Takes the lock while threads record, on the thread that renders or a recording thread, unless there is nothing to
/// make; again (one level deeper) when this thread holds it already.
///
/// @param settled  True when the function has nothing to make or finish: the lock is not taken.
/// @return Whether it took it, for leave.
static bool enter(const bool settled) {
    if (settled || !atomic_load_explicit(&g_recording, memory_order_acquire)) {
        return false;
    }
    const DWORD self = GetCurrentThreadId();
    if (self != g_main_thread && !is_recording_thread(self)) {
        return false; // one of the game's own threads: as without parallel_draws
    }
    if (atomic_load_explicit(&g_owner, memory_order_relaxed) == self) {
        g_depth++;
        return true;
    }
    if (!TryAcquireSRWLockExclusive(&g_lock)) {
        const int64_t before = wsmod_clock_ticks();
        AcquireSRWLockExclusive(&g_lock);
        atomic_fetch_add_explicit(&g_waited, 1, memory_order_relaxed);
        atomic_fetch_add_explicit(&g_wait_ticks, wsmod_clock_ticks() - before, memory_order_relaxed);
    }
    atomic_fetch_add_explicit(&g_taken, 1, memory_order_relaxed);
    atomic_store_explicit(&g_owner, self, memory_order_relaxed);
    g_depth = 1;
    return true;
}

/// Gives back what enter took: the lock is released when the outermost enter is left.
///
/// @param entered  What enter returned.
static void leave(const bool entered) {
    if (entered && --g_depth == 0) {
        atomic_store_explicit(&g_owner, 0, memory_order_relaxed);
        ReleaseSRWLockExclusive(&g_lock);
    }
}

/// Swaps each counter for 0; `shared` is always 0, as this lock is only taken exclusive.
void wsmod_game_locks_take_cost(WSModLockCost* out) {
    out->shared = 0;
    out->taken = atomic_exchange_explicit(&g_taken, 0, memory_order_relaxed);
    out->waited = atomic_exchange_explicit(&g_waited, 0, memory_order_relaxed);
    out->wait_ticks = atomic_exchange_explicit(&g_wait_ticks, 0, memory_order_relaxed);
}

/// Notes the calling thread as the one that renders when turned on, then sets the flag.
void wsmod_game_locks_set_recording(const bool on) {
    if (on) {
        g_main_thread = GetCurrentThreadId();
    }
    atomic_store_explicit(&g_recording, on, memory_order_release);
}

/// Whether the calling thread is a recording thread while threads record (not the thread that renders, nor one of
/// the game's own threads).
///
/// @return True if threads are recording and this is one of them.
static bool on_recording_thread() {
    return atomic_load_explicit(&g_recording, memory_order_acquire) && is_recording_thread(GetCurrentThreadId());
}

/// The recording threads' pool, whose caller (the thread that renders) takes the shader resolves they hand over.
static WSModWorkerPool* g_pool;
/// Set once a hand-over has been logged.
static atomic_bool g_said_handed;

/// Keeps the pool in g_pool for shader_resolve.
void wsmod_game_locks_set_pool(WSModWorkerPool* pool) {
    g_pool = pool;
}

/// Appends the id to g_recording_threads, or logs that the list is full.
void wsmod_game_locks_add_recording_thread(const DWORD id) {
    const size_t count = atomic_load_explicit(&g_recording_thread_count, memory_order_relaxed);
    if (count >= RECORDING_THREADS_MAX) {
        wsmod_log("parallel_draws: more recording threads than game_locks can tell apart (%zu); thread %lu is not "
                  "one of them", count, id);
        return;
    }
    g_recording_threads[count] = id;
    atomic_store_explicit(&g_recording_thread_count, count + 1, memory_order_release);
}

// ---------------------------------------------------------------------------------------------------------------
// resolves left to the thread that renders

// The game's resolve may wait for a streamed load to finish, and that load can need the thread that renders, which
// waits for the recording threads meanwhile: so a recording thread never waits in one. It answers "not ready" and
// leaves the resource to the thread that renders, which gives each the resolve's finishing step, without waiting, after
// the recording. The game answers the same when its caller gave it no time to wait, and nearly every caller does: a
// texture handle asks so for the finer level it is loading, and gives the level it has until then. With no limit the
// game would wait instead; debug_log_cost counts those: none of 43,923 in 3.5 minutes of travelling (2026-12-26).

/// Each resource left, with its resolve (an index into RESOLVE_RVAS).
static WSModLeftLoads g_left;
/// Set once a resource that found no room in it has been logged.
static atomic_bool g_said_no_room;

// what was left, for debug_log_cost: counted only when something is
static atomic_ullong g_left_asked;
static atomic_ullong g_left_no_limit;
static atomic_ullong g_left_no_room;
static uint64_t g_left_resources; ///< This and the next: the thread that renders only.
static uint64_t g_left_finished;

/// The resolves' time budget (the game passes one along): milliseconds to wait at most, then the counter's ticks
/// when it was given. 0 ms: do what can be done now, then answer.
typedef struct {
    uint32_t wait_ms;
    uint32_t unused;
    int64_t since;
} ResolveBudget;

/// Leaves a resolve to the thread that renders, and counts it.
///
/// @param index     Which resolve (an index into RESOLVE_RVAS).
/// @param resource  The resource it was called on: its load is waiting.
/// @param context   What the game's getter passed: its budget, which the loader reads while the load is unfinished.
static void leave_to_renderer(const size_t index, void* resource, const void* context) {
    atomic_fetch_add_explicit(&g_left_asked, 1, memory_order_relaxed);
    if (context) {
        int32_t wait_ms;
        memcpy(&wait_ms, context, sizeof wait_ms);
        if (wait_ms < 0) {
            atomic_fetch_add_explicit(&g_left_no_limit, 1, memory_order_relaxed);
        }
    }
    if (wsmod_left_loads_add(&g_left, resource, index) != WSMOD_LEFT_LOAD_NO_ROOM) {
        return;
    }
    atomic_fetch_add_explicit(&g_left_no_room, 1, memory_order_relaxed);
    if (!atomic_exchange(&g_said_no_room, true)) {
        wsmod_log("parallel_draws: more than %u resources still loading were bound in one recording; the rest are "
                  "finished in a later one (logged once)", WSMOD_LEFT_LOADS_MOST);
    }
}

/// Swaps each counter for 0.
void wsmod_game_locks_take_left(WSModLeftCost* out) {
    out->asked = atomic_exchange_explicit(&g_left_asked, 0, memory_order_relaxed);
    out->no_limit = atomic_exchange_explicit(&g_left_no_limit, 0, memory_order_relaxed);
    out->no_room = atomic_exchange_explicit(&g_left_no_room, 0, memory_order_relaxed);
    out->resources = g_left_resources;
    out->finished = g_left_finished;
    g_left_resources = 0;
    g_left_finished = 0;
}

/// Reads g_recording.
bool wsmod_game_locks_recording() {
    return atomic_load_explicit(&g_recording, memory_order_acquire);
}

// ---------------------------------------------------------------------------------------------------------------
// the detours

/// The pointer at `object` + `offset`, read once.
///
/// @param object  The game object.
/// @param offset  The field's offset in it, in bytes.
/// @return The pointer.
static void* read_pointer(const void* object, const size_t offset) {
    void* value;
    memcpy(&value, (const uint8_t*)object + offset, sizeof value);
    return value;
}

/// Entry `index` of the array of pointers at `object` + `offset`, or nullptr if there is no array.
///
/// @param object  The game object.
/// @param offset  The offset of its pointer to the array, in bytes.
/// @param index   The entry.
/// @return The entry, or nullptr.
static void* read_entry(const void* object, const size_t offset, const uint64_t index) {
    const uint8_t* array = read_pointer(object, offset);
    return array ? read_pointer(array, index * sizeof(void*)) : nullptr;
}

/// The texture view getter of texture kind `kind`, under the lock unless the view for `mip` is made already. The
/// array of views gets its full length the first time (view_array), so that those who read it without the lock never
/// see it move.
///
/// @param kind     The texture kind (an index into VIEW_RVAS).
/// @param texture  The texture.
/// @param mip      The mip level the view starts from.
/// @return What the game's getter returns: the view.
static void* locked_view(const size_t kind, void* texture, const uint32_t mip) {
    WSModViewArray* array = (WSModViewArray*)((uint8_t*)texture + VIEW_ARRAY[kind]);
    const bool made = wsmod_view_array_made(array, mip);
    const bool entered = enter(made);
    if (!made) {
        wsmod_view_array_reserve(array, mip, g_view_grow);
    }
    void* view = g_real_views[kind](texture, mip);
    leave(entered);
    return view;
}

/// The sampler getter of texture kind `kind`, under the lock unless the texture's sampler is made already.
///
/// @param kind     The texture kind (an index into SAMPLER_RVAS).
/// @param texture  The texture.
/// @return What the game's getter returns: the sampler.
static void* locked_sampler(const size_t kind, void* texture) {
    const bool entered = enter(read_pointer(texture, SAMPLER_FIELD[kind]) != nullptr);
    void* sampler = g_real_samplers[kind](texture);
    leave(entered);
    return sampler;
}

/// Resolve `index`: nothing to lock when no load is waiting; on a recording thread with one waiting, left for
/// wsmod_game_locks_finish_deferred and answered "not ready"; otherwise run under the lock.
///
/// @param index     Which resolve (an index into RESOLVE_RVAS).
/// @param resource  The resource.
/// @param context   What the game's getter passed, handed on.
/// @return The game's resolve's result, or 0 (not ready) when it was left to the thread that renders.
static uint64_t locked_resolve(const size_t index, void* resource, void* context) {
    const bool settled = read_pointer(resource, RESOLVE_PENDING[index]) == nullptr;
    if (!settled && on_recording_thread()) {
        leave_to_renderer(index, resource, context);
        return 0; // not ready
    }
    const bool entered = enter(settled);
    const uint64_t result = g_real_resolves[index](resource, context);
    leave(entered);
    return result;
}

/// Whether a texture handle has nothing left to resolve: both bits of its flags set, and its texture source there
/// with no upload waiting.
///
/// @param handle  The texture handle.
/// @return True if neither of its functions would make or finish anything.
static bool handle_resolved(const void* handle) {
    uint32_t flags;
    memcpy(&flags, (const uint8_t*)handle + HANDLE_FLAGS, sizeof flags);
    const void* source = read_pointer(handle, HANDLE_SOURCE);
    return (flags & HANDLE_RESOLVED) == HANDLE_RESOLVED && source && !read_pointer(source, SOURCE_PENDING);
}

/// Replacement for texture kind 0's view getter, FUN_1402a1370: locked_view.
///
/// @param texture  The texture.
/// @param mip      The mip level the view starts from.
/// @return The view.
static void* view_0_detour(void* texture, const uint32_t mip) {
    return locked_view(0, texture, mip);
}

/// Replacement for texture kind 1's view getter, FUN_1402a4490: locked_view.
///
/// @param texture  The texture.
/// @param mip      The mip level the view starts from.
/// @return The view.
static void* view_1_detour(void* texture, const uint32_t mip) {
    return locked_view(1, texture, mip);
}

/// Replacement for texture kind 2's view getter, FUN_1402a7350: locked_view.
///
/// @param texture  The texture.
/// @param mip      The mip level the view starts from.
/// @return The view.
static void* view_2_detour(void* texture, const uint32_t mip) {
    return locked_view(2, texture, mip);
}

/// Replacement for texture kind 0's sampler getter, FUN_1402a1560: locked_sampler.
///
/// @param texture  The texture.
/// @return The sampler.
static void* sampler_0_detour(void* texture) {
    return locked_sampler(0, texture);
}

/// Replacement for texture kind 1's sampler getter, FUN_1402a45d0: locked_sampler.
///
/// @param texture  The texture.
/// @return The sampler.
static void* sampler_1_detour(void* texture) {
    return locked_sampler(1, texture);
}

/// Replacement for texture kind 2's sampler getter, FUN_1402a7490: locked_sampler.
///
/// @param texture  The texture.
/// @return The sampler.
static void* sampler_2_detour(void* texture) {
    return locked_sampler(2, texture);
}

/// Replacement for a shader set's input layout getter, FUN_1402a9c10: under the lock unless the layout for
/// `variant` and `format` is made already.
///
/// @param shaders  The shader set.
/// @param variant  The vertex shader variant.
/// @param format   The vertex format.
/// @return The input layout.
static void* layout_detour(void* shaders, const uint32_t variant, const int32_t format) {
    const bool entered = enter(read_entry(shaders, LAYOUT_ARRAY, (uint64_t)variant * LAYOUT_FORMATS +
                                          (uint64_t)(int64_t)format) != nullptr);
    void* layout = g_real_layout(shaders, variant, format);
    leave(entered);
    return layout;
}

/// Replacement for a shader set's vertex shader getter, FUN_1402a9a70: under the lock unless the shader for
/// `variant` is made already.
///
/// @param shaders  The shader set.
/// @param variant  The shader variant.
/// @return The vertex shader.
static void* vertex_shader_detour(void* shaders, const uint32_t variant) {
    const bool entered = enter(read_entry(shaders, SHADER_ARRAY, variant) != nullptr);
    void* shader = g_real_vertex_shader(shaders, variant);
    leave(entered);
    return shader;
}

/// Replacement for a shader set's pixel shader getter, FUN_1402aa830: under the lock unless the shader for
/// `variant` is made already.
///
/// @param shaders  The shader set.
/// @param variant  The shader variant.
/// @return The pixel shader.
static void* pixel_shader_detour(void* shaders, const uint32_t variant) {
    const bool entered = enter(read_entry(shaders, SHADER_ARRAY, variant) != nullptr);
    void* shader = g_real_pixel_shader(shaders, variant);
    leave(entered);
    return shader;
}

/// Replacement for a texture's resolve FUN_1402a1960 (RESOLVE_RVAS[0]): locked_resolve.
///
/// @param resource  The resource.
/// @param context   What the game's getter passed.
/// @return The resolve's result, or 0 (not ready) when left to the thread that renders.
static uint64_t resolve_0_detour(void* resource, void* context) {
    return locked_resolve(0, resource, context);
}

/// Replacement for a texture's resolve FUN_1402a4ae0 (RESOLVE_RVAS[1]): locked_resolve.
///
/// @param resource  The resource.
/// @param context   What the game's getter passed.
/// @return The resolve's result, or 0 (not ready) when left to the thread that renders.
static uint64_t resolve_1_detour(void* resource, void* context) {
    return locked_resolve(1, resource, context);
}

/// Replacement for a texture's resolve FUN_1402a7890 (RESOLVE_RVAS[2]): locked_resolve.
///
/// @param resource  The resource.
/// @param context   What the game's getter passed.
/// @return The resolve's result, or 0 (not ready) when left to the thread that renders.
static uint64_t resolve_2_detour(void* resource, void* context) {
    return locked_resolve(2, resource, context);
}

/// Replacement for a buffer's resolve FUN_14028d470 (RESOLVE_RVAS[3]): locked_resolve.
///
/// @param resource  The resource.
/// @param context   What the game's getter passed.
/// @return The resolve's result, or 0 (not ready) when left to the thread that renders.
static uint64_t resolve_3_detour(void* resource, void* context) {
    return locked_resolve(3, resource, context);
}

/// Replacement for a buffer's resolve FUN_1402905b0 (RESOLVE_RVAS[4]): locked_resolve.
///
/// @param resource  The resource.
/// @param context   What the game's getter passed.
/// @return The resolve's result, or 0 (not ready) when left to the thread that renders.
static uint64_t resolve_4_detour(void* resource, void* context) {
    return locked_resolve(4, resource, context);
}

/// Replacement for a buffer's resolve FUN_140293230 (RESOLVE_RVAS[5]): locked_resolve.
///
/// @param resource  The resource.
/// @param context   What the game's getter passed.
/// @return The resolve's result, or 0 (not ready) when left to the thread that renders.
static uint64_t resolve_5_detour(void* resource, void* context) {
    return locked_resolve(5, resource, context);
}

/// Replacement for a buffer's resolve FUN_140297920 (RESOLVE_RVAS[6]): locked_resolve.
///
/// @param resource  The resource.
/// @param context   What the game's getter passed.
/// @return The resolve's result, or 0 (not ready) when left to the thread that renders.
static uint64_t resolve_6_detour(void* resource, void* context) {
    return locked_resolve(6, resource, context);
}

/// Replacement for a texture handle's resolve, FUN_1402890b0: under the lock unless the handle is resolved.
///
/// @param handle   The texture handle.
/// @param context  What the game's caller passed.
/// @return The resolve's result.
static uint64_t handle_resolve_detour(void* handle, void* context) {
    const bool entered = enter(handle_resolved(handle));
    const uint64_t result = g_real_handle_resolve(handle, context);
    leave(entered);
    return result;
}

/// Replacement for a texture handle's texture getter, FUN_1402891f0: under the lock unless the handle is resolved.
///
/// @param handle  The texture handle.
/// @return Its texture.
static void* handle_texture_detour(void* handle) {
    const bool entered = enter(handle_resolved(handle));
    void* texture = g_real_handle_texture(handle);
    leave(entered);
    return texture;
}

/// A shader resolve handed to the thread that renders.
typedef struct {
    size_t index; ///< Which one (an index into SHADER_RESOLVE_RVAS).
    void* set;
    void* budget;
    uint64_t result;
} ShaderHandoff;

/// Runs a handed-over shader resolve, on the thread that renders (worker_pool's caller, waiting for the recording
/// threads): as the game would have, with its job wait able to help the job along.
///
/// @param context  The ShaderHandoff: receives the result.
static void run_shader_resolve(void* context) {
    ShaderHandoff* handoff = context;
    handoff->result = g_real_shader_resolves[handoff->index](handoff->set, handoff->budget);
}

/// A shader set's resolve: when its file is still loading and this is a recording thread, handed to the thread that
/// renders and waited for here. Not while this thread holds the lock: the thread that renders may be waiting for it.
///
/// @param index   Which shader resolve (an index into SHADER_RESOLVE_RVAS).
/// @param set     The shader set.
/// @param budget  What the game's bind passed: how long the load job may be waited for.
/// @return The game's resolve's result.
static uint64_t shader_resolve(const size_t index, void* set, void* budget) {
    const bool loading = read_pointer(set, SHADER_RESOLVE_PENDING[index]) != nullptr;
    const bool holding = atomic_load_explicit(&g_owner, memory_order_relaxed) == GetCurrentThreadId();
    if (!loading || !g_pool || holding || !on_recording_thread()) {
        return g_real_shader_resolves[index](set, budget);
    }
    if (!atomic_exchange(&g_said_handed, true)) {
        wsmod_log("parallel_draws: a shader still loading was bound on a recording thread; the thread that renders "
            "waits for it (logged once)");
    }
    ShaderHandoff handoff = {.index = index, .set = set, .budget = budget, .result = 0};
    wsmod_worker_pool_hand_to_caller(g_pool, run_shader_resolve, &handoff);
    return handoff.result;
}

/// Replacement for the shader set resolve FUN_1402962d0: shader_resolve.
///
/// @param set     The shader set.
/// @param budget  What the game's bind passed.
/// @return The resolve's result.
static uint64_t shader_resolve_0_detour(void* set, void* budget) {
    return shader_resolve(0, set, budget);
}

/// Replacement for the shader set resolve FUN_1402ab7c0: shader_resolve.
///
/// @param set     The shader set.
/// @param budget  What the game's bind passed.
/// @return The resolve's result.
static uint64_t shader_resolve_1_detour(void* set, void* budget) {
    return shader_resolve(1, set, budget);
}

/// Runs the game's resolve with a 0 ms budget on a resource that was left, if its load is still waiting.
///
/// @param resource  The resource.
/// @param index     Its resolve (an index into RESOLVE_RVAS).
static void finish_left(void* resource, const size_t index) {
    g_left_resources++;
    if (read_pointer(resource, RESOLVE_PENDING[index]) != nullptr) {
        ResolveBudget budget = {.wait_ms = 0, .since = wsmod_clock_ticks()};
        (void)g_real_resolves[index](resource, &budget);
    }
    if (read_pointer(resource, RESOLVE_PENDING[index]) == nullptr) {
        g_left_finished++;
    }
}

/// finish_left on each resource left, which empties the set.
void wsmod_game_locks_finish_deferred() {
    wsmod_left_loads_take(&g_left, finish_left);
}

// ---------------------------------------------------------------------------------------------------------------
// installing

/// One function to hook.
typedef struct {
    uint32_t rva;
    const uint8_t* bytes; ///< Its first 16 bytes, checked first.
    void* detour;
    void** original;
} Target;

/// One function to hook, for wsmod_game_locks_install's list.
///
/// @param rva       Its address in the game's image.
/// @param bytes     Its first 16 bytes, as this build has them.
/// @param detour    The replacement.
/// @param original  Receives what calls the game's function.
/// @return The entry.
static Target target(const uint32_t rva, const uint8_t* bytes, void* detour, void** original) {
    const Target made = {.rva = rva, .bytes = bytes, .detour = detour, .original = original};
    return made;
}

/// Lists every getter and resolve with its detour, checks all their bytes, then adds them to the list.
bool wsmod_game_locks_install(WSModHookList* hooks) {
    uint8_t resolve_bytes[RESOLVES][16];
    Target targets[2 * TEXTURE_KINDS + 3 + RESOLVES + 2 + SHADER_RESOLVES];
    size_t n = 0;
    TextureView* const views[TEXTURE_KINDS] = {view_0_detour, view_1_detour, view_2_detour};
    TextureSampler* const samplers[TEXTURE_KINDS] = {sampler_0_detour, sampler_1_detour, sampler_2_detour};
    for (size_t i = 0; i < TEXTURE_KINDS; i++) {
        targets[n++] = target(VIEW_RVAS[i], VIEW_BYTES[i], (void*)views[i], (void**)&g_real_views[i]);
        targets[n++] = target(SAMPLER_RVAS[i], SAMPLER_BYTES[i], (void*)samplers[i], (void**)&g_real_samplers[i]);
    }
    targets[n++] = target(LAYOUT_RVA, SHADER_GETTER_BYTES, (void*)layout_detour, (void**)&g_real_layout);
    targets[n++] = target(VERTEX_SHADER_RVA, SHADER_GETTER_BYTES, (void*)vertex_shader_detour,
                          (void**)&g_real_vertex_shader);
    targets[n++] = target(PIXEL_SHADER_RVA, SHADER_GETTER_BYTES, (void*)pixel_shader_detour,
                          (void**)&g_real_pixel_shader);
    Resolve* const resolves[RESOLVES] = {
            resolve_0_detour, resolve_1_detour, resolve_2_detour, resolve_3_detour, resolve_4_detour,
            resolve_5_detour, resolve_6_detour,
        };
    for (size_t i = 0; i < RESOLVES; i++) {
        memcpy(resolve_bytes[i], RESOLVE_BYTES, sizeof RESOLVE_BYTES);
        resolve_bytes[i][RESOLVE_PENDING_AT] = RESOLVE_PENDING[i];
        targets[n++] = target(RESOLVE_RVAS[i], resolve_bytes[i], (void*)resolves[i], (void**)&g_real_resolves[i]);
    }
    targets[n++] = target(HANDLE_RESOLVE_RVA, HANDLE_RESOLVE_BYTES, (void*)handle_resolve_detour,
                          (void**)&g_real_handle_resolve);
    targets[n++] = target(HANDLE_TEXTURE_RVA, HANDLE_TEXTURE_BYTES, (void*)handle_texture_detour,
                          (void**)&g_real_handle_texture);
    ShaderResolve* const shader_resolves[SHADER_RESOLVES] = {shader_resolve_0_detour, shader_resolve_1_detour};
    for (size_t i = 0; i < SHADER_RESOLVES; i++) {
        targets[n++] = target(SHADER_RESOLVE_RVAS[i], SHADER_RESOLVE_BYTES[i], (void*)shader_resolves[i],
                              (void**)&g_real_shader_resolves[i]);
    }
    static_assert(sizeof targets / sizeof targets[0] == 2 * TEXTURE_KINDS + 3 + RESOLVES + 2 + SHADER_RESOLVES,
                  "every target listed");

    for (size_t i = 0; i < n; i++) {
        if (!wsmod_game_image_matches(targets[i].rva, targets[i].bytes, 16)) {
            wsmod_log("parallel_draws: the game's code at RVA 0x%x is not the build this knows", targets[i].rva);
            return false;
        }
    }
    if (!wsmod_game_image_matches(VIEW_GROW_RVA, VIEW_GROW_BYTES, sizeof VIEW_GROW_BYTES)) {
        wsmod_log("parallel_draws: the game's code at RVA 0x%x is not the build this knows", VIEW_GROW_RVA);
        return false;
    }
    g_view_grow = (WSModViewArrayGrow*)wsmod_game_image_rva_to_ptr(VIEW_GROW_RVA, sizeof VIEW_GROW_BYTES);
    for (size_t i = 0; i < n; i++) {
        wsmod_hook_list_add(hooks, targets[i].rva, targets[i].detour, targets[i].original);
    }
    return true;
}
