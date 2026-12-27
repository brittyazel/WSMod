// game_renderer.c - the game's renderer: finding it, and its lock (see game_renderer.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "game_renderer.h"

#include "../../platform/game/image.h"
#include "../../platform/game/job_layout.h"
#include "../../platform/game/renderer_layout.h"

#include <windows.h>

#include <string.h>

/// The game's lock, which the renderer takes around its calls on the immediate context.
static WSModGameLock* g_lock;
static WSModGameUnlock* g_unlock;
static uint8_t* const* g_renderer_pointer;

/// Checks the bytes of the game's lock acquire and release.
bool wsmod_game_renderer_known() {
    return wsmod_game_image_matches(WSMOD_GAME_LOCK_RVA, WSMOD_GAME_LOCK_BYTES, sizeof WSMOD_GAME_LOCK_BYTES) &&
        wsmod_game_image_matches(WSMOD_GAME_UNLOCK_RVA, WSMOD_GAME_UNLOCK_BYTES, sizeof WSMOD_GAME_UNLOCK_BYTES);
}

/// Resolves the game's addresses.
void wsmod_game_renderer_install() {
    g_lock = (WSModGameLock*)wsmod_game_image_rva_to_ptr(WSMOD_GAME_LOCK_RVA, 1);
    g_unlock = (WSModGameUnlock*)wsmod_game_image_rva_to_ptr(WSMOD_GAME_UNLOCK_RVA, 1);
    g_renderer_pointer = (uint8_t* const*)wsmod_game_image_rva_to_ptr(WSMOD_RENDERER_POINTER_RVA, sizeof(void*));
}

/// Reads the game's pointer to the renderer (PTR_140c65670).
uint8_t* wsmod_game_renderer_object() {
    return g_renderer_pointer ? *g_renderer_pointer : nullptr;
}

/// Reads the renderer's immediate context field.
ID3D11DeviceContext* wsmod_game_renderer_context() {
    const uint8_t* renderer = wsmod_game_renderer_object();
    if (!renderer) {
        return nullptr;
    }
    ID3D11DeviceContext* context;
    memcpy(&context, renderer + WSMOD_RENDERER_CONTEXT, sizeof context);
    return context;
}

/// Whether the renderer's default vertex shader field is set.
bool wsmod_game_renderer_shaders_loaded() {
    void* default_vs;
    memcpy(&default_vs, *g_renderer_pointer + WSMOD_RENDERER_DEFAULT_VS, sizeof default_vs);
    return default_vs != nullptr;
}

/// Calls the game's lock acquire on the renderer's lock.
void wsmod_game_renderer_lock(void** holder) {
    *holder = nullptr;
    g_lock(holder, *g_renderer_pointer + WSMOD_RENDERER_LOCK);
}

/// Calls the game's lock release.
void wsmod_game_renderer_unlock(void** holder) {
    g_unlock(holder);
}
