// raster_states.c - the states made so far, under a lock (see raster_states.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "raster_states.h"

#include "../../platform/com.h"

/// The game keeps few, and there are two maps.
static constexpr size_t STATES = 16;

static struct {
    ID3D11RasterizerState* game; ///< With a reference, so its address is not reused for another.
    WSModRasterChange change;
    ID3D11RasterizerState* ours;
} g_states[STATES];
static size_t g_next; ///< The entry the next one made takes.
static SRWLOCK g_lock = SRWLOCK_INIT;

/// The state, from the table or made into it. Call with g_lock held.
///
/// @param device  The game's device.
/// @param game    The game's state.
/// @param change  What is changed.
/// @return Ours, kept by the table (no reference for the caller); nullptr if it could not be made.
static ID3D11RasterizerState* state_locked(ID3D11Device* device, ID3D11RasterizerState* game,
                                           const WSModRasterChange change) {
    for (size_t i = 0; i < STATES; i++) {
        if (g_states[i].game == game && g_states[i].change.depth_bias == change.depth_bias &&
            g_states[i].change.unscissored == change.unscissored &&
            g_states[i].change.flattened == change.flattened) {
            return g_states[i].ours;
        }
    }
    D3D11_RASTERIZER_DESC desc;
    ID3D11RasterizerState_GetDesc(game, &desc);
    desc.DepthBias = change.depth_bias;
    if (change.unscissored) {
        desc.ScissorEnable = FALSE;
    }
    if (change.flattened) {
        desc.DepthClipEnable = FALSE;
    }
    ID3D11RasterizerState* ours = nullptr;
    if (FAILED(ID3D11Device_CreateRasterizerState(device, &desc, &ours)) || !ours) {
        return nullptr;
    }
    const size_t slot = g_next;
    g_next = (slot + 1) % STATES;
    WSMOD_RELEASE(g_states[slot].game);
    WSMOD_RELEASE(g_states[slot].ours);
    ID3D11RasterizerState_AddRef(game);
    g_states[slot].game = game;
    g_states[slot].change = change;
    g_states[slot].ours = ours;
    return ours;
}

/// The reference is taken under the lock: another thread may replace the entry before the caller binds the state.
ID3D11RasterizerState* wsmod_raster_states_get(ID3D11Device* device, ID3D11RasterizerState* game,
                                               const WSModRasterChange change) {
    AcquireSRWLockExclusive(&g_lock);
    ID3D11RasterizerState* ours = state_locked(device, game, change);
    if (ours) {
        ID3D11RasterizerState_AddRef(ours);
    }
    ReleaseSRWLockExclusive(&g_lock);
    return ours;
}
