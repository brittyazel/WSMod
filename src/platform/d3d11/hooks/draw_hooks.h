// draw_hooks - the hooks on the immediate context's four draw calls and two OMSetRenderTargets calls
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_DRAW_HOOKS_H
#define WSMOD_D3D11_DRAW_HOOKS_H

#include "../hooks.h"

/// Call once, as the game has made its device: hooks the calls.
///
/// @param context  The device's immediate context.
/// @return False if any could not be hooked (logged).
[[nodiscard]] bool wsmod_d3d11_draw_hooks_install(const ID3D11DeviceContext* context);

/// Binds `shader` in place of the game's pixel shader for one draw of the game's.
///
/// @param context  The context the draw is on.
/// @param shader   The shader to draw with.
/// @return The game's pixel shader, with a reference, for wsmod_d3d11_swap_out; nullptr if none was bound.
[[nodiscard]] static inline ID3D11PixelShader* wsmod_d3d11_swap_in(ID3D11DeviceContext* context,
                                                                   ID3D11PixelShader* shader) {
    ID3D11PixelShader* game = nullptr;
    ID3D11DeviceContext_PSGetShader(context, &game, nullptr, nullptr);
    ID3D11DeviceContext_PSSetShader(context, shader, nullptr, 0);
    return game;
}

/// Binds the game's pixel shader again and gives back wsmod_d3d11_swap_in's reference to it.
///
/// @param context  The context the draw was on.
/// @param game     What wsmod_d3d11_swap_in returned; may be nullptr.
static inline void wsmod_d3d11_swap_out(ID3D11DeviceContext* context, ID3D11PixelShader* game) {
    ID3D11DeviceContext_PSSetShader(context, game, nullptr, 0);
    if (game) {
        ID3D11PixelShader_Release(game);
    }
}

#endif
