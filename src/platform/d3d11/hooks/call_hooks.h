// call_hooks - the hooks on the immediate context's other calls: Dispatch, the clears, and the copies
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_CALL_HOOKS_H
#define WSMOD_D3D11_CALL_HOOKS_H

#include "../hooks.h"

/// Call once, as the game has made its device: hooks the calls if a listener has a callback for one, so that the others
/// do not pay for them. One that cannot be hooked is logged and left out: the others still work.
///
/// @param context  The device's immediate context.
void wsmod_d3d11_call_hooks_install(const ID3D11DeviceContext* context);

#endif
