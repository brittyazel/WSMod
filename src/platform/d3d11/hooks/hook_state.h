// hook_state - what the files behind hooks.h share: the listeners, the game's context, and whether draws are played
// back
//
// Only for hooks.c and the files it is split into (create_hooks, draw_hooks, recorded_hooks, call_hooks, frame_hook,
// hook_cost). Features use hooks.h.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_HOOK_STATE_H
#define WSMOD_D3D11_HOOK_STATE_H

#include "../hooks.h"

#include <stdatomic.h>
#include <stddef.h>

/// More than all that listen, with every diagnostic on (scripts/check_limits.sh counts them).
#define WSMOD_D3D11_MAX_LISTENERS 24

/// It. The threads that record draws read the first part for every draw, so what is written while they do has a cache
/// line of its own.
typedef struct {
    const WSModD3D11Listener* listeners[WSMOD_D3D11_MAX_LISTENERS];
    const char* names[WSMOD_D3D11_MAX_LISTENERS]; ///< Of the features, for the log.
    atomic_size_t count; ///< How many there are; 0 again once the game's device was replaced.
    ID3D11DeviceContext* _Atomic context; ///< The game's immediate context; draws on any other are not passed on.
    /// Recorded command lists are being played back on the immediate context (thread that renders). Windows' D3D11
    /// runtime, when the driver does not record command lists itself (AMD's), plays one back by calling the immediate
    /// context's own methods, through these hooks: its draws were given to the listeners when they were recorded, so
    /// not again.
    alignas(64) bool playing_back;
} WSModD3D11HookState;

/// The one there is (hooks.c).
extern WSModD3D11HookState wsmod_d3d11_hook_state;

/// Tells whether a context is the game's immediate one.
///
/// @param context  The context.
/// @return True if so.
[[nodiscard]] static inline bool wsmod_d3d11_is_immediate(const ID3D11DeviceContext* context) {
    return context == atomic_load_explicit(&wsmod_d3d11_hook_state.context, memory_order_relaxed);
}

/// A method to hook: its address, its name for the log, the detour, and where the original goes.
typedef struct {
    void* target;
    const char* name;
    void* detour;
    void** original;
} WSModD3D11Method;

#endif
