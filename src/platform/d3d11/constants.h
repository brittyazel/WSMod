// constants - the constant buffers the game has bound, with the offsets it binds them with
//
// The game keeps many draws' constants in one buffer and binds a part of it, through ID3D11DeviceContext1. This reads
// such a binding, binds it again, and copies rows of what it shows into a buffer of WSMod's. And WSMod's own buffers of
// constants that are written anew each frame.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_CONSTANTS_H
#define WSMOD_D3D11_CONSTANTS_H

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// A shader stage whose constant buffers are read or bound.
typedef enum {
    WSMOD_D3D11_CONSTANTS_PIXEL,
    WSMOD_D3D11_CONSTANTS_COMPUTE,
} WSModD3D11ConstantsStage;

/// One constant-buffer slot's binding: the buffer, and the constants of it the binding shows (as the game binds its
/// own, through ID3D11DeviceContext1).
typedef struct {
    ID3D11Buffer* buffer; ///< nullptr: nothing bound.
    UINT first; ///< The first constant shown (0 without an offset).
    UINT count; ///< How many constants are shown; 0: the whole buffer, bound without an offset.
} WSModD3D11ConstantBinding;

/// Call to read a constant-buffer slot's binding, with its offsets when the context has an ID3D11DeviceContext1.
///
/// @param context  The context.
/// @param c1       Its ID3D11DeviceContext1, or nullptr (the binding then reads as the whole buffer).
/// @param stage    The stage.
/// @param slot     The slot.
/// @param binding  Receives the binding, its buffer with a reference for the caller.
void wsmod_d3d11_constants_get(ID3D11DeviceContext* context, ID3D11DeviceContext1* c1, WSModD3D11ConstantsStage stage,
                               UINT slot, WSModD3D11ConstantBinding* binding);

/// Call to bind a constant-buffer slot as `binding` says: with its offsets if it has a count and the context has an
/// ID3D11DeviceContext1, otherwise the whole buffer (as wsmod_d3d11_constants_get read it without one).
///
/// @param context  The context.
/// @param c1       Its ID3D11DeviceContext1, or nullptr.
/// @param stage    The stage.
/// @param slot     The slot.
/// @param binding  The binding (its buffer may be nullptr: the slot is emptied). The context takes its own reference.
void wsmod_d3d11_constants_set(ID3D11DeviceContext* context, ID3D11DeviceContext1* c1, WSModD3D11ConstantsStage stage,
                               UINT slot, const WSModD3D11ConstantBinding* binding);

/// Call at a draw to copy up to `bytes` of the constant buffer in a slot, from its row `row` (counted from the
/// binding's first constant), into `to` at `at`; no more than the binding holds.
///
/// @param context  The immediate context.
/// @param c1       Its ID3D11DeviceContext1, for the bindings' offsets, or nullptr without one.
/// @param stage    The stage whose slot is copied.
/// @param slot     The constant-buffer slot.
/// @param row      The first row copied.
/// @param to       The buffer copied into (a staging buffer, or one of ours on the GPU).
/// @param at       Where in `to` the copy goes, in bytes.
/// @param bytes    The most bytes copied: a multiple of 16.
/// @return The bytes copied, 0 if nothing is bound or the binding holds nothing from `row`.
UINT wsmod_d3d11_constants_copy(ID3D11DeviceContext* context, ID3D11DeviceContext1* c1,
                                WSModD3D11ConstantsStage stage, UINT slot, UINT row, ID3D11Buffer* to, UINT at,
                                UINT bytes);

/// Call to make a buffer of constants of WSMod's own that is written anew each frame.
///
/// @param device  The device.
/// @param size    Its size in bytes: whole rows of four floats.
/// @param buffer  Receives it.
/// @return What Direct3D returned.
[[nodiscard]] HRESULT wsmod_d3d11_constants_make(ID3D11Device* device, size_t size, ID3D11Buffer** buffer);

/// Call to write such a buffer. What it had is lost, all of it.
///
/// @param context  The immediate context.
/// @param buffer   The buffer.
/// @param data     What to write from its start on.
/// @param size     How many bytes.
/// @return False if it cannot be written.
[[nodiscard]] bool wsmod_d3d11_constants_write(ID3D11DeviceContext* context, ID3D11Buffer* buffer, const void* data,
                                               size_t size);

#endif
