// recorded_hooks.c - telling the listeners about draws recorded on other threads (see recorded_hooks.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "recorded_hooks.h"

#include "draw_hooks.h"
#include "draw_types.h"
#include "hook_state.h"

#include "../../hook.h"
#include "../../log.h"

// the deferred contexts whose draws are the game's, recorded on other threads (wsmod_d3d11_watch_deferred): one per
// parallel_draws recorder, up to 32
#define MAX_DEFERRED WSMOD_D3D11_MAX_WATCHED_DEFERRED
static ID3D11DeviceContext* _Atomic g_deferred[MAX_DEFERRED];
static atomic_size_t g_deferred_count;
static SRWLOCK g_deferred_lock = SRWLOCK_INIT; // held while one is added
static bool g_deferred_hooked;

// the deferred contexts' own draw calls, when they are not the immediate context's: only the watched contexts' draws
// are passed on
static WSModD3D11DrawCall deferred_draw_detour;
static WSModD3D11DrawIndexedCall deferred_draw_indexed_detour;
static WSModD3D11DrawInstancedCall deferred_draw_instanced_detour;
static WSModD3D11DrawIndexedInstancedCall deferred_draw_indexed_instanced_detour;
static WSModD3D11DrawCall* g_real_deferred_draw;
static WSModD3D11DrawIndexedCall* g_real_deferred_draw_indexed;
static WSModD3D11DrawInstancedCall* g_real_deferred_draw_instanced;
static WSModD3D11DrawIndexedInstancedCall* g_real_deferred_draw_indexed_instanced;

// each listener's state for the recording on each watched deferred context (recording_begin), by its index in
// g_deferred: written on the thread that renders before the recording thread starts, read by that thread
static void* g_sessions[MAX_DEFERRED][WSMOD_D3D11_MAX_LISTENERS];

/// Finds which watched deferred context `context` is.
///
/// @param context  The context.
/// @return Its index in g_deferred, or -1 if it is not watched.
static int watched_index(const ID3D11DeviceContext* context) {
    const size_t count = atomic_load_explicit(&g_deferred_count, memory_order_acquire);
    for (size_t i = 0; i < count; i++) {
        if (atomic_load_explicit(&g_deferred[i], memory_order_relaxed) == context) {
            return (int)i;
        }
    }
    return -1;
}

/// Finds the context first: for one that is not watched, nothing.
ID3D11PixelShader* wsmod_d3d11_before_recorded_draw(ID3D11DeviceContext* context, const WSModD3D11Draw* draw) {
    const int index = watched_index(context);
    if (index < 0) {
        return nullptr;
    }
    ID3D11PixelShader* instead = nullptr;
    for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
        const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
        if (listener->before_recorded_draw) {
            ID3D11PixelShader* shader = listener->before_recorded_draw(context, g_sessions[index][i], draw);
            if (!instead) {
                instead = shader;
            }
        }
    }
    return instead;
}

/// Replacement for a deferred context's own Draw: a watched context's draw goes to the listeners, and the pixel
/// shader one returned is bound for this draw alone.
///
/// @param context  The context.
/// @param count    Vertices to draw.
/// @param first    The first vertex.
static void STDMETHODCALLTYPE deferred_draw_detour(ID3D11DeviceContext* context, const UINT count, const UINT first) {
    const WSModD3D11Draw draw = {.kind = WSMOD_D3D11_DRAW, .count = count, .instances = 1, .first = first};
    ID3D11PixelShader* instead = wsmod_d3d11_before_recorded_draw(context, &draw);
    ID3D11PixelShader* game = instead ? wsmod_d3d11_swap_in(context, instead) : nullptr;
    g_real_deferred_draw(context, count, first);
    if (instead) {
        wsmod_d3d11_swap_out(context, game);
    }
}

/// Replacement for a deferred context's own DrawIndexed, as deferred_draw_detour.
///
/// @param context  The context.
/// @param count    Indices to draw.
/// @param first    The first index.
/// @param base     Added to each index.
static void STDMETHODCALLTYPE deferred_draw_indexed_detour(ID3D11DeviceContext* context, const UINT count,
                                                           const UINT first, const INT base) {
    const WSModD3D11Draw draw = {
            .kind = WSMOD_D3D11_DRAW_INDEXED, .count = count, .instances = 1, .first = first, .base = base,
        };
    ID3D11PixelShader* instead = wsmod_d3d11_before_recorded_draw(context, &draw);
    ID3D11PixelShader* game = instead ? wsmod_d3d11_swap_in(context, instead) : nullptr;
    g_real_deferred_draw_indexed(context, count, first, base);
    if (instead) {
        wsmod_d3d11_swap_out(context, game);
    }
}

/// Replacement for a deferred context's own DrawInstanced, as deferred_draw_detour.
///
/// @param context         The context.
/// @param count           Vertices to draw, per instance.
/// @param instances       How many instances.
/// @param first           The first vertex.
/// @param first_instance  The first instance.
static void STDMETHODCALLTYPE deferred_draw_instanced_detour(ID3D11DeviceContext* context, const UINT count,
                                                             const UINT instances, const UINT first,
                                                             const UINT first_instance) {
    const WSModD3D11Draw draw = {
            .kind = WSMOD_D3D11_DRAW_INSTANCED, .count = count, .instances = instances, .first = first,
            .first_instance = first_instance,
        };
    ID3D11PixelShader* instead = wsmod_d3d11_before_recorded_draw(context, &draw);
    ID3D11PixelShader* game = instead ? wsmod_d3d11_swap_in(context, instead) : nullptr;
    g_real_deferred_draw_instanced(context, count, instances, first, first_instance);
    if (instead) {
        wsmod_d3d11_swap_out(context, game);
    }
}

/// Replacement for a deferred context's own DrawIndexedInstanced, as deferred_draw_detour.
///
/// @param context         The context.
/// @param count           Indices to draw, per instance.
/// @param instances       How many instances.
/// @param first           The first index.
/// @param base            Added to each index.
/// @param first_instance  The first instance.
static void STDMETHODCALLTYPE deferred_draw_indexed_instanced_detour(ID3D11DeviceContext* context, const UINT count,
                                                                     const UINT instances, const UINT first,
                                                                     const INT base, const UINT first_instance) {
    const WSModD3D11Draw draw = {
            .kind = WSMOD_D3D11_DRAW_INDEXED_INSTANCED, .count = count, .instances = instances, .first = first,
            .base = base, .first_instance = first_instance,
        };
    ID3D11PixelShader* instead = wsmod_d3d11_before_recorded_draw(context, &draw);
    ID3D11PixelShader* game = instead ? wsmod_d3d11_swap_in(context, instead) : nullptr;
    g_real_deferred_draw_indexed_instanced(context, count, instances, first, base, first_instance);
    if (instead) {
        wsmod_d3d11_swap_out(context, game);
    }
}

/// Hooks a deferred context's four draw calls, except those it shares with the immediate context (hooked already,
/// and those detours pass a watched context's draws on too).
///
/// @param deferred  A deferred context of the game's device.
/// @return False if one could not be hooked; true also when the device's own calls were never hooked.
static bool hook_deferred(const ID3D11DeviceContext* deferred) {
    const ID3D11DeviceContext* immediate = atomic_load(&wsmod_d3d11_hook_state.context);
    if (!immediate) {
        return true; // the device's calls were never hooked: no listener is told anything
    }
    const WSModD3D11Method methods[] = {
            {
                .target = (void*)deferred->lpVtbl->Draw, .name = "deferred ID3D11DeviceContext::Draw",
                .detour = (void*)deferred_draw_detour, .original = (void**)&g_real_deferred_draw
            },
            {
                .target = (void*)deferred->lpVtbl->DrawIndexed, .name = "deferred ID3D11DeviceContext::DrawIndexed",
                .detour = (void*)deferred_draw_indexed_detour, .original = (void**)&g_real_deferred_draw_indexed
            },
            {
                .target = (void*)deferred->lpVtbl->DrawInstanced,
                .name = "deferred ID3D11DeviceContext::DrawInstanced",
                .detour = (void*)deferred_draw_instanced_detour, .original = (void**)&g_real_deferred_draw_instanced
            },
            {
                .target = (void*)deferred->lpVtbl->DrawIndexedInstanced,
                .name = "deferred ID3D11DeviceContext::DrawIndexedInstanced",
                .detour = (void*)deferred_draw_indexed_instanced_detour,
                .original = (void**)&g_real_deferred_draw_indexed_instanced
            },
        };
    const void* shared[] = {
            (void*)immediate->lpVtbl->Draw, (void*)immediate->lpVtbl->DrawIndexed,
            (void*)immediate->lpVtbl->DrawInstanced, (void*)immediate->lpVtbl->DrawIndexedInstanced,
        };
    size_t shared_count = 0;
    for (size_t i = 0; i < sizeof methods / sizeof methods[0]; i++) {
        if (methods[i].target == shared[i]) {
            shared_count++;
        }
    }
    wsmod_log("d3d11: deferred contexts share %zu of the immediate context's 4 draw methods (%s)", shared_count,
              shared_count == 4 ? "their draws come through its hooks" : "theirs are hooked apart");
    for (size_t i = 0; i < sizeof methods / sizeof methods[0]; i++) {
        if (methods[i].target == shared[i]) {
            continue;
        }
        if (!wsmod_hook_install_address(methods[i].target, methods[i].name, methods[i].detour,
                                        methods[i].original)) {
            wsmod_log("d3d11: could not hook %s; draws recorded on other threads are drawn as the game made them",
                      methods[i].name);
            return false;
        }
    }
    return true;
}

/// Under g_deferred_lock: hooks the deferred draw calls on the first call that succeeds (a failed attempt is retried
/// on the next call), then appends the context to g_deferred, its count stored with release ordering for the detours.
bool wsmod_d3d11_watch_deferred(ID3D11DeviceContext* deferred) {
    AcquireSRWLockExclusive(&g_deferred_lock);
    if (!g_deferred_hooked) {
        g_deferred_hooked = hook_deferred(deferred);
    }
    bool watched = g_deferred_hooked;
    const size_t count = atomic_load(&g_deferred_count);
    if (watched && count == MAX_DEFERRED) {
        wsmod_log("d3d11: too many deferred contexts to watch; the draws on one are drawn as the game made them");
        watched = false;
    }
    if (watched) {
        atomic_store(&g_deferred[count], deferred);
        atomic_store_explicit(&g_deferred_count, count + 1, memory_order_release);
    }
    ReleaseSRWLockExclusive(&g_deferred_lock);
    return watched;
}

/// False as soon as one listener's recording_allowed returns false.
bool wsmod_d3d11_recording_allowed(ID3D11DeviceContext* immediate) {
    for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
        const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
        if (listener->recording_allowed && !listener->recording_allowed(immediate)) {
            return false;
        }
    }
    return true;
}

/// Keeps what each listener's recording_begin returns in g_sessions, at the deferred context's index in g_deferred;
/// nothing for a context that is not watched.
void wsmod_d3d11_recording_begin(ID3D11DeviceContext* immediate, ID3D11DeviceContext* deferred) {
    const int index = watched_index(deferred);
    if (index < 0) {
        return;
    }
    for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
        const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
        g_sessions[index][i] = listener->recording_begin
                                   ? listener->recording_begin(immediate, deferred)
                                   : nullptr;
    }
}

/// Hands each listener's session to its recording_end, then clears it in g_sessions.
void wsmod_d3d11_recording_end(ID3D11DeviceContext* immediate, ID3D11DeviceContext* deferred) {
    const int index = watched_index(deferred);
    if (index < 0) {
        return;
    }
    for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
        const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
        if (listener->recording_end) {
            listener->recording_end(immediate, g_sessions[index][i]);
        }
        g_sessions[index][i] = nullptr;
    }
}

/// Tells the listeners first, then notes that draws are played back, so that these and their target binds are passed
/// over.
void wsmod_d3d11_playing_back(ID3D11DeviceContext* immediate) {
    for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
        const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
        if (listener->before_played_back) {
            listener->before_played_back(immediate);
        }
    }
    // after the listeners: what they put on the immediate context now is theirs
    wsmod_d3d11_hook_state.playing_back = true;
}

/// Notes that it is over, then tells the listeners.
void wsmod_d3d11_played_back(ID3D11DeviceContext* immediate) {
    // before the listeners: what they do now is theirs again
    wsmod_d3d11_hook_state.playing_back = false;
    for (size_t i = 0; i < wsmod_d3d11_hook_state.count; i++) {
        const WSModD3D11Listener* listener = wsmod_d3d11_hook_state.listeners[i];
        if (listener->after_played_back) {
            listener->after_played_back(immediate);
        }
    }
}
