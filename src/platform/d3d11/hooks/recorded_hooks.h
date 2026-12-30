// recorded_hooks - the draws of the game that are recorded on deferred contexts, on other threads (parallel_draws)
//
// What hooks.h has for them is here too: which contexts are watched, each listener's state for a recording, and the
// playback.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_RECORDED_HOOKS_H
#define WSMOD_D3D11_RECORDED_HOOKS_H

#include "../hooks.h"

/// Tells each listener about a draw that is not on the immediate context, if it is on a watched one. Runs on the
/// recording thread. For the immediate context's hooks: a deferred context can share its draw calls.
///
/// @param context  The context.
/// @param draw     The draw's call and arguments.
/// @return The pixel shader the first listener that returned one asked for, or nullptr.
[[nodiscard]] ID3D11PixelShader* wsmod_d3d11_before_recorded_draw(ID3D11DeviceContext* context,
                                                                  const WSModD3D11Draw* draw);

#endif
