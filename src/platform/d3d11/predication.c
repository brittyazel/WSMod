// predication.c - taking the game's predicate off its context and putting it back (see predication.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "predication.h"

#include "../com.h"

/// Reads the predicate (which takes a reference) and, only if there is one, sets none.
bool wsmod_d3d11_predication_lift(ID3D11DeviceContext* context, WSModD3D11Predication* held) {
    held->predicate = nullptr;
    held->value = FALSE;
    ID3D11DeviceContext_GetPredication(context, &held->predicate, &held->value);
    if (!held->predicate) {
        return false;
    }
    ID3D11DeviceContext_SetPredication(context, nullptr, FALSE);
    return true;
}

/// Sets the predicate with its value, then releases it; nothing if there was none.
void wsmod_d3d11_predication_restore(ID3D11DeviceContext* context, WSModD3D11Predication* held) {
    if (!held->predicate) {
        return;
    }
    ID3D11DeviceContext_SetPredication(context, held->predicate, held->value);
    WSMOD_RELEASE_CLEAR(held->predicate);
}
