// game_renderer - the game's renderer object as parallel_draws reaches it: the object, its context, and its lock
//
// The renderer is C_140b61270 at PTR_140c65670 (build 16042; game/renderer_layout). The game makes it after it starts.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_GAME_RENDERER_H
#define WSMOD_PARALLEL_DRAWS_GAME_RENDERER_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stdint.h>

/// Call once, from the feature's apply, before installing anything that uses the renderer.
///
/// @return False if the game's code is not the build this knows; the reason is logged.
[[nodiscard]] bool wsmod_game_renderer_known();

/// Call once, from the feature's apply, after wsmod_game_renderer_known.
void wsmod_game_renderer_install();

/// Call to get the game's renderer object.
///
/// @return The object, or nullptr if the game has not made it yet.
[[nodiscard]] uint8_t* wsmod_game_renderer_object();

/// Call to get the immediate context the renderer draws on.
///
/// @return The context, or nullptr if the game has not made the renderer yet.
[[nodiscard]] ID3D11DeviceContext* wsmod_game_renderer_context();

/// Call to ask whether the renderer has loaded its default vertex shader, which its shader flush loads from disk
/// the first time it needs it: until then, nothing is recorded.
///
/// @return True once it has.
[[nodiscard]] bool wsmod_game_renderer_shaders_loaded();

/// Call to take the renderer's lock (the game's re-entrant lock around its calls on the immediate context).
///
/// @param holder  Receives what wsmod_game_renderer_unlock needs.
void wsmod_game_renderer_lock(void** holder);

/// Call to give the renderer's lock back.
///
/// @param holder  What wsmod_game_renderer_lock gave.
void wsmod_game_renderer_unlock(void** holder);

#endif
