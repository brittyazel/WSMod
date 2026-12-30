// draw_types - the types of a context's draw calls, for the hooks on the immediate context's and on a deferred one's
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_DRAW_TYPES_H
#define WSMOD_D3D11_DRAW_TYPES_H

#include "../hooks.h"

/// ID3D11DeviceContext::Draw: draws `count` vertices from `first`.
typedef void STDMETHODCALLTYPE WSModD3D11DrawCall(ID3D11DeviceContext* context, UINT count, UINT first);
/// ID3D11DeviceContext::DrawIndexed: draws `count` indices from `first`, each added to `base`.
typedef void STDMETHODCALLTYPE WSModD3D11DrawIndexedCall(ID3D11DeviceContext* context, UINT count, UINT first,
                                                         INT base);
/// ID3D11DeviceContext::DrawInstanced: draws `instances` copies of `count` vertices from `first`.
typedef void STDMETHODCALLTYPE WSModD3D11DrawInstancedCall(ID3D11DeviceContext* context, UINT count, UINT instances,
                                                           UINT first, UINT first_instance);
/// ID3D11DeviceContext::DrawIndexedInstanced: draws `instances` copies of `count` indices from `first`.
typedef void STDMETHODCALLTYPE WSModD3D11DrawIndexedInstancedCall(ID3D11DeviceContext* context, UINT count,
                                                                  UINT instances, UINT first, INT base,
                                                                  UINT first_instance);

#endif
