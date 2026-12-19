// game_renderer - the game's renderer object as parallel_draws uses it: finding it, its lock, whether draws can be
// recorded now, and the off switch
//
// The renderer (C_140b61270 at PTR_140c65670, build 16042) is made after the game starts. On the first frame that
// finds it, this checks it is the D3D11 one this knows, that it binds constants at offsets and that its device can
// give recorded draws their constants (D3D11 feature support), makes the router and the recorders, and swaps the
// renderer's vtable for the router's. From then on each frame (the terrain loop, which runs once a frame) asks
// whether to record; the file wsmod\parallel_draws_off in the game folder, looked for once a second, puts the
// renderer's own vtable back while it is there. When something cannot be made, a command list cannot be finished,
// or the game makes a new device, the feature gives up for good and the game draws as before.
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
///
/// @param threads  How many threads record besides the main thread.
void wsmod_game_renderer_install(uint32_t threads);

/// Call once a frame, on the thread that renders (from the terrain loop): gets ready the first time it can, checks
/// the off switch, and counts the frame.
///
/// @return Whether the frame's draws may be recorded.
[[nodiscard]] bool wsmod_game_renderer_frame();

/// Call to ask whether draws may be recorded now (ready, not switched off, not given up).
///
/// @return True if they may.
[[nodiscard]] bool wsmod_game_renderer_recording();

/// Call to ask how many frames have run since the feature got ready.
///
/// @return The frames.
[[nodiscard]] uint64_t wsmod_game_renderer_frames();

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

/// Call when recording cannot go on: puts the renderer's own vtable back and records nothing more.
///
/// @param why  For the log: what went wrong.
void wsmod_game_renderer_give_up(const char* why);

#endif
