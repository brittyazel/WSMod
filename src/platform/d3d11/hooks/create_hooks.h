// create_hooks - the hooks on what the game's device makes: pixel shaders, vertex shaders, and 2D textures
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_CREATE_HOOKS_H
#define WSMOD_D3D11_CREATE_HOOKS_H

#include "../hooks.h"

/// Call once, as the game has made its device: hooks the device's three Create methods.
///
/// @param device  The device.
/// @return False if any could not be hooked (logged).
[[nodiscard]] bool wsmod_d3d11_create_hooks_install(const ID3D11Device* device);

#endif
