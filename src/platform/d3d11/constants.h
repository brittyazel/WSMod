// constants - copying rows of the game's constant buffers into a buffer of WSMod's, on the GPU
//
// A feature that needs the constants a game draw uses (a camera, a shadow map's matrix) copies them while the draw's
// buffers are bound. Copying the constant buffer itself (CopySubresourceRegion) is not reliable: with NVIDIA's
// "Threaded optimization" on, such copies of the game's constant buffers, which it rewrites many times a frame, did
// not hold what its draws had read (a camera from elsewhere drew a ghost of the scene). So a compute shader reads the
// buffer bound as a constant buffer, with the offset the game bound it with, which is how the game's own shaders see
// it, into a buffer of ours; and that is copied. Where compute shaders cannot be made (a device below feature level
// 11), the buffer is copied directly.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_CONSTANTS_H
#define WSMOD_D3D11_CONSTANTS_H

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// The most bytes one copy takes: the 4096 constants a constant-buffer binding can show.
constexpr UINT WSMOD_D3D11_CONSTANTS_MAX_BYTES = 4096 * 16;

/// What copies the constants: the compute shader and the buffers it uses.
typedef struct WSModD3D11Constants WSModD3D11Constants;

/// A shader stage whose constant buffers are read or bound.
typedef enum {
    WSMOD_D3D11_CONSTANTS_VERTEX,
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
/// @param c        The context.
/// @param c1       Its ID3D11DeviceContext1, or nullptr (the binding then reads as the whole buffer).
/// @param stage    The stage.
/// @param slot     The slot.
/// @param binding  Receives the binding, its buffer with a reference for the caller.
void wsmod_d3d11_constants_get(ID3D11DeviceContext* c, ID3D11DeviceContext1* c1, WSModD3D11ConstantsStage stage,
                               UINT slot, WSModD3D11ConstantBinding* binding);

/// Call to bind a constant-buffer slot as `binding` says: with its offsets if it has a count and the context has an
/// ID3D11DeviceContext1, otherwise the whole buffer (as wsmod_d3d11_constants_get read it without one).
///
/// @param c        The context.
/// @param c1       Its ID3D11DeviceContext1, or nullptr.
/// @param stage    The stage.
/// @param slot     The slot.
/// @param binding  The binding (its buffer may be nullptr: the slot is emptied). The context takes its own reference.
void wsmod_d3d11_constants_set(ID3D11DeviceContext* c, ID3D11DeviceContext1* c1, WSModD3D11ConstantsStage stage,
                               UINT slot, const WSModD3D11ConstantBinding* binding);

/// Call once the game's device exists, to make what the copies need.
///
/// @param device  The game's device.
/// @return The copier, or nullptr if its objects could not be made (wsmod_d3d11_constants_copy then copies the buffer
///         directly).
[[nodiscard]] WSModD3D11Constants* wsmod_d3d11_constants_create(ID3D11Device* device);

/// Call at a draw to copy up to `bytes` of the constant buffer in a slot, from its row `row` (counted from the
/// binding's first constant), into `to` at `at`; no more than the binding holds, and at most
/// WSMOD_D3D11_CONSTANTS_MAX_BYTES. Only on the immediate context: the compute stage's shader, b0-b1 and u0 are put
/// back after.
///
/// @param constants  The copier, or nullptr to copy the buffer directly.
/// @param c          The immediate context.
/// @param c1         Its ID3D11DeviceContext1, for the bindings' offsets, or nullptr without one.
/// @param stage      The stage whose slot is copied (not the compute stage, which the copy uses).
/// @param slot       The constant-buffer slot.
/// @param row        The first row copied.
/// @param to         The buffer copied into (a staging buffer, or one of ours on the GPU).
/// @param at         Where in `to` the copy goes, in bytes.
/// @param bytes      The most bytes copied: a multiple of 16.
/// @param first_out  Receives the binding's first constant (0 without an offset). May be nullptr.
/// @return The bytes copied, 0 if nothing is bound or the binding holds nothing from `row`.
UINT wsmod_d3d11_constants_copy(WSModD3D11Constants* constants, ID3D11DeviceContext* c, ID3D11DeviceContext1* c1,
                                WSModD3D11ConstantsStage stage, UINT slot, UINT row, ID3D11Buffer* to, UINT at,
                                UINT bytes, UINT* first_out);

#endif
