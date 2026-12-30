// frame_hook - the hook on the game's own function that shows a finished frame
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_FRAME_HOOK_H
#define WSMOD_D3D11_FRAME_HOOK_H

/// Call for each listener that has before_present, before the game shows its first frame: hooks the function, once. If
/// it cannot be hooked, that is logged, and no listener is told about frames.
void wsmod_d3d11_frame_hook_install();

#endif
