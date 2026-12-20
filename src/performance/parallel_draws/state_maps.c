// state_maps.c - the state flush, under a shared or an exclusive lock (see state_maps.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "state_maps.h"

#include "game_locks.h"
#include "recorders.h"
#include "renderer_copy.h"

#include "../../platform/clock.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"

#include <windows.h>

#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

/// The renderer's flush of its D3D11 state objects before a draw, FUN_140279030.
static constexpr uint32_t STATE_FLUSH_RVA = 0x279030;
static constexpr uint8_t STATE_FLUSH_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x18, 0x55, 0x56, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8b, 0xec, 0x48,
    };
/// The renderer's dirty bits (+0x1c08): bits 1, 2 and 4 make its state flush look up and maybe add a rasterizer,
/// depth-stencil and blend state; without them it touches no map.
static constexpr size_t RENDERER_STATE_DIRTY = 0x1c08;
static constexpr uint32_t STATE_OBJECTS_DIRTY = 0x7;
/// The three state-object maps the flush looks the wanted states up in, by dirty bit (1 rasterizer, 2 depth-stencil,
/// 4 blend), and where in the renderer the wanted state's description is. A map's header: entries (+0x00), buckets
/// (+0x08), the bucket array (+0x10), the hash function (+0x18) and the compare function (+0x20); a bucket is a chain
/// of entries: hash (+0x00), next (+0x08), the description (+0x10).
static constexpr size_t STATE_KINDS = WSMOD_RENDERER_STATE_MAP_COUNT;
static constexpr size_t STATE_MAP[STATE_KINDS] = WSMOD_RENDERER_STATE_MAPS;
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

/// FUN_140279030: binds the rasterizer, depth-stencil and blend states that `renderer`'s cache says are wanted.
typedef void StateFlush(uint8_t* renderer);
/// A state map's hash function: the hash of the description at `description`.
typedef uint64_t StateHash(const void* description);
/// A state map's compare function: nonzero when the descriptions at `description` and `stored` are the same.
typedef int32_t StateEqual(const void* description, const void* stored);

// declared through the type, so the compiler checks that the detour matches the function it replaces
static StateFlush state_flush_detour;
static StateFlush* g_real_state_flush;

static SRWLOCK g_lock = SRWLOCK_INIT;
static bool g_counting;
static atomic_ullong g_taken;
static atomic_ullong g_shared;
static atomic_ullong g_waited;
static atomic_llong g_wait_ticks;

/// Whether the description at `description` is in the state map whose header is at `map`, looked up the way the
/// flush does. Reads the map only: call with g_lock held, shared at least.
///
/// @param map          The map's header.
/// @param description  The wanted state's description.
/// @return True if an entry with its hash compares equal to it.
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

/// Whether every state that `copy`'s flush will look up (its `dirty` bits) is in `original`'s maps already, so the
/// flush only reads them. First makes the changes the flush makes to the depth-stencil description before hashing
/// it (on the copy, where the flush makes them again). Call with g_lock held, shared at least.
///
/// @param copy      The renderer whose flush runs (a copy, or the game's own): its descriptions are looked up.
/// @param original  The renderer whose maps are looked in.
/// @param dirty     The renderer's dirty bits.
/// @return True if every wanted state is in the maps.
static bool states_known(uint8_t* copy, const uint8_t* original, const uint32_t dirty) {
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
        if ((dirty & (1u << i)) != 0 && !in_state_map(original + STATE_MAP[i], copy + STATE_DESCRIPTION[i])) {
            return false;
        }
    }
    return true;
}

/// Takes the lock, shared or exclusive, counting the waits when g_counting.
///
/// @param exclusive  True for exclusive, false for shared.
static void take_lock(const bool exclusive) {
    if (!g_counting) {
        if (exclusive) {
            AcquireSRWLockExclusive(&g_lock);
        }
        else {
            AcquireSRWLockShared(&g_lock);
        }
        return;
    }
    const bool taken = exclusive ? TryAcquireSRWLockExclusive(&g_lock) : TryAcquireSRWLockShared(&g_lock);
    if (!taken) {
        const int64_t before = wsmod_clock_ticks();
        if (exclusive) {
            AcquireSRWLockExclusive(&g_lock);
        }
        else {
            AcquireSRWLockShared(&g_lock);
        }
        atomic_fetch_add_explicit(&g_waited, 1, memory_order_relaxed);
        atomic_fetch_add_explicit(&g_wait_ticks, wsmod_clock_ticks() - before, memory_order_relaxed);
    }
    atomic_fetch_add_explicit(exclusive ? &g_taken : &g_shared, 1, memory_order_relaxed);
}

/// Replacement for the state flush: with no state object to look up, or on the game's renderer while nothing
/// records, runs it as it was; otherwise under the shared lock when every wanted state is in the maps already, else
/// under the exclusive lock (on a copy, with the map headers taken from the fork's renderer and given back).
///
/// @param renderer  The renderer the flush is for: the game's or a copy.
static void state_flush_detour(uint8_t* renderer) {
    uint32_t dirty;
    memcpy(&dirty, renderer + RENDERER_STATE_DIRTY, sizeof dirty);
    if ((dirty & STATE_OBJECTS_DIRTY) == 0) {
        g_real_state_flush(renderer); // nothing to look up in the maps
        return;
    }
    WSModRendererCopy* copy = wsmod_recorders_copy_of(renderer);
    if (!copy) {
        if (!wsmod_game_locks_recording()) {
            g_real_state_flush(renderer);
            return;
        }
        // the game's own renderer while threads record (from another of the game's threads): it may add to the maps
        // they read. Like a copy: shared when it only looks states up.
        take_lock(false);
        if (states_known(renderer, renderer, dirty)) {
            g_real_state_flush(renderer);
            ReleaseSRWLockShared(&g_lock);
            return;
        }
        ReleaseSRWLockShared(&g_lock);
        take_lock(true);
        g_real_state_flush(renderer);
        ReleaseSRWLockExclusive(&g_lock);
        return;
    }
    uint8_t* original = wsmod_recorders_fork_renderer();
    take_lock(false);
    if (states_known(renderer, original, dirty)) {
        wsmod_renderer_copy_sync_maps(copy, original, WSMOD_MAPS_TO_COPY);
        g_real_state_flush(renderer);
        ReleaseSRWLockShared(&g_lock);
        return;
    }
    ReleaseSRWLockShared(&g_lock);
    take_lock(true);
    wsmod_renderer_copy_sync_maps(copy, original, WSMOD_MAPS_TO_COPY);
    g_real_state_flush(renderer);
    wsmod_renderer_copy_sync_maps(copy, original, WSMOD_MAPS_TO_ORIGINAL);
    ReleaseSRWLockExclusive(&g_lock);
}

/// Checks the bytes of the state flush.
bool wsmod_state_maps_known() {
    return wsmod_game_image_matches(STATE_FLUSH_RVA, STATE_FLUSH_BYTES, sizeof STATE_FLUSH_BYTES);
}

/// Sets g_counting and adds the flush to the list.
void wsmod_state_maps_install(const bool counting, WSModHookList* hooks) {
    g_counting = counting;
    wsmod_hook_list_add(hooks, STATE_FLUSH_RVA, (void*)state_flush_detour, (void**)&g_real_state_flush);
}

/// Swaps each counter for 0.
void wsmod_state_maps_take_cost(WSModLockCost* out) {
    out->taken = atomic_exchange_explicit(&g_taken, 0, memory_order_relaxed);
    out->shared = atomic_exchange_explicit(&g_shared, 0, memory_order_relaxed);
    out->waited = atomic_exchange_explicit(&g_waited, 0, memory_order_relaxed);
    out->wait_ticks = atomic_exchange_explicit(&g_wait_ticks, 0, memory_order_relaxed);
}
