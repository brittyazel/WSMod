// simple_shapes - the simple shapes (simple_shape) on the graphics card
//
// All in one buffer, so that one draw can have any of them. Only on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_SIMPLE_SHAPES_H
#define WSMOD_LOD_SIMPLE_SHAPES_H

#include "simple_shape.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// Call once to make room for them.
///
/// @param context  The game's immediate context, which is kept.
/// @return False if it cannot be made (logged).
[[nodiscard]] bool wsmod_simple_shapes_make(ID3D11DeviceContext* context);

/// Call to put some in.
///
/// @param first   The place of the first.
/// @param shapes  Them.
/// @param count   How many; all below WSMOD_SIMPLE_SHAPES.
void wsmod_simple_shapes_put(size_t first, const WSModSimpleShape* shapes, size_t count);

/// Call to get at them, once they are made.
///
/// @return A view of the buffer.
[[nodiscard]] ID3D11ShaderResourceView* wsmod_simple_shapes_view();

#endif
