// readiness - whether draws can be recorded now: getting ready, the off switch, giving up
//
// The game makes its renderer after it starts. On the first frame that finds it, this checks that it is the D3D11 one
// this knows, that it binds constants at offsets, and that its device can give recorded draws their constants (D3D11
// feature support), makes the router and the recorders, and swaps the renderer's vtable for the router's. From then on
// each frame of the world (the terrain loop, which its scene runs once) asks whether to record; the file
// wsmod\parallel_draws_off in the game folder puts the renderer's own vtable back while it is there. When something
// cannot be made, a command list cannot be finished, or the game makes a new device, the feature gives up for good and
// the game draws as before.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_READINESS_H
#define WSMOD_PARALLEL_DRAWS_READINESS_H

#include <stdint.h>

/// Call once, from the feature's apply, after wsmod_game_renderer_install.
///
/// @param threads  How many threads record besides the main thread.
void wsmod_readiness_install(uint32_t threads);

/// Call once a frame, on the thread that renders (from the terrain loop): gets ready the first time it can and checks
/// the off switch.
///
/// @return Whether the frame's draws may be recorded.
[[nodiscard]] bool wsmod_readiness_frame();

/// Call to ask whether draws may be recorded now (ready, not switched off, not given up).
///
/// @return True if they may.
[[nodiscard]] bool wsmod_readiness_recording();

/// Call when recording cannot go on: puts the renderer's own vtable back and records nothing more.
///
/// @param why  For the log: what went wrong.
void wsmod_readiness_give_up(const char* why);

#endif
