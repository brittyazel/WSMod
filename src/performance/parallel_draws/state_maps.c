// state_maps.c - the state flush, under a shared or an exclusive lock (see state_maps.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "state_maps.h"

#include "game_locks.h"
#include "recorders.h"
#include "renderer_copy.h"
#include "state_lookup.h"

#include "../../platform/clock.h"
#include "../../platform/game/image.h"
#include "../../platform/game/renderer_layout.h"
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
/// FUN_140279030: binds the rasterizer, depth-stencil, and blend states that `renderer`'s cache says are wanted.
typedef void StateFlush(uint8_t* renderer);
// declared through the type, so the compiler checks that the detour matches the function it replaces
static StateFlush state_flush_detour;
static StateFlush* g_real_state_flush;

static SRWLOCK g_lock = SRWLOCK_INIT;
static bool g_counting;
static atomic_ullong g_taken;
static atomic_ullong g_shared;
static atomic_ullong g_waited;
static atomic_llong g_wait_ticks;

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
    memcpy(&dirty, renderer + WSMOD_RENDERER_DIRTY, sizeof dirty);
    if ((dirty & WSMOD_STATE_OBJECTS_DIRTY) == 0) {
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
        if (wsmod_state_lookup_all_known(renderer, renderer, dirty)) {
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
    if (wsmod_state_lookup_all_known(renderer, original, dirty)) {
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
