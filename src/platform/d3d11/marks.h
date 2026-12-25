// marks - what a feature notes on one of the game's shaders as it is made, read back at its draws
//
// The graphics features tell the game's shaders apart as the game makes them (from their bytecode) and note what they
// found on the shader itself, as private data under a GUID of their own (ID3D11DeviceChild::SetPrivateData): which
// lighting shader it is, that it reads a shadow map, a patched shader to draw with in its place. At a draw they read
// the mark of the shader bound. Reading private data takes a lock in DXVK, and draws in a row mostly share a shader,
// so a cache keeps the last shader asked about (with a reference, so its address is not reused by another while it is
// remembered) and its mark. A cache is for one thread: the immediate context's draws, or one recording's.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_MARKS_H
#define WSMOD_D3D11_MARKS_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// The most bytes a cached mark holds.
constexpr UINT WSMOD_D3D11_MARK_MAX_BYTES = 16;

/// The last object a mark was read from, with a reference, and what it held. Zero-initialised, it holds none.
typedef struct {
    ID3D11DeviceChild* last; ///< With a reference; nullptr: none yet.
    bool found; ///< `last` has the mark.
    unsigned char value[WSMOD_D3D11_MARK_MAX_BYTES]; ///< The mark's bytes, or for an interface mark its pointer.
} WSModD3D11MarkCache;

/// Call to note `size` bytes on an object under `guid` (a copy is kept).
///
/// @param object  The object (a shader).
/// @param guid    The mark's GUID.
/// @param value   What to note.
/// @param size    Its size in bytes.
/// @return False if the object would not keep it.
bool wsmod_d3d11_mark_set(ID3D11DeviceChild* object, const GUID* guid, const void* value, UINT size);

/// Call to note an interface on an object under `guid`: the object keeps a reference to it for as long as it lives.
///
/// @param object  The object (a shader).
/// @param guid    The mark's GUID.
/// @param value   The interface.
/// @return False if the object would not keep it.
bool wsmod_d3d11_mark_set_interface(ID3D11DeviceChild* object, const GUID* guid, IUnknown* value);

/// Call to read an interface wsmod_d3d11_mark_set_interface noted. Uncached: any thread may ask.
///
/// @param object  The object. May be nullptr.
/// @param guid    The mark's GUID.
/// @return The interface without a reference for the caller (the object holds one for as long as it lives), or
///         nullptr for none.
[[nodiscard]] IUnknown* wsmod_d3d11_mark_interface(ID3D11DeviceChild* object, const GUID* guid);

/// Call to read a mark wsmod_d3d11_mark_set noted, through a cache: the object asked about last is answered from it.
///
/// @param cache   The cache, for the thread asking.
/// @param object  The object. May be nullptr: no mark.
/// @param guid    The mark's GUID (the same at every call with this cache).
/// @param value   Receives the mark; left as it was if there is none.
/// @param size    The mark's size in bytes, at most WSMOD_D3D11_MARK_MAX_BYTES (the same at every call).
/// @return True if the object has the mark.
[[nodiscard]] bool wsmod_d3d11_mark_cached(WSModD3D11MarkCache* cache, ID3D11DeviceChild* object, const GUID* guid,
                                           void* value, UINT size);

/// Call before a draw to read the mark of the pixel shader bound, through a cache.
///
/// @param cache    The cache, for the thread asking.
/// @param context  The context the draw is made on.
/// @param guid     The mark's GUID (the same at every call with this cache).
/// @param value    Receives the mark; left as it was if there is none.
/// @param size     Its size in bytes, as for wsmod_d3d11_mark_cached.
/// @return True if there is a shader with the mark.
[[nodiscard]] bool wsmod_d3d11_mark_drawn(WSModD3D11MarkCache* cache, ID3D11DeviceContext* context, const GUID* guid,
                                          void* value, UINT size);

/// wsmod_d3d11_mark_interface through a cache.
///
/// @param cache   The cache, for the thread asking.
/// @param object  The object. May be nullptr: none.
/// @param guid    The mark's GUID (the same at every call with this cache).
/// @return The interface without a reference for the caller, or nullptr for none.
[[nodiscard]] IUnknown* wsmod_d3d11_mark_interface_cached(WSModD3D11MarkCache* cache, ID3D11DeviceChild* object,
                                                          const GUID* guid);

#endif
