// readback - copies from the GPU for the CPU to read a few draws or frames later, without waiting for them
//
// A readback holds a ring of slots, each a staging resource the CPU can map and a fence (d3d11/fence) set after the
// copies into it. begin() hands out the next slot unless its copies are still on their way, the caller copies into the
// slot's resource, and end() sets the fence and counts the slot as on its way. map() maps the oldest slot on its way
// once its fence is reached (with D3D11_MAP_FLAG_DO_NOT_WAIT besides), and unmap() frees it. Nothing waits: a slot
// stays taken until the GPU is done with it, and begin() returns WSMOD_D3D11_READBACK_NONE meanwhile, so the ring needs
// as many slots as copies in flight over the frames the GPU is behind. A feature keeps whatever it wants to know about
// a copy (what it holds, how much) in an array of its own, indexed by the slot. Used from the thread that renders, on
// the context the copies are on.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_READBACK_H
#define WSMOD_D3D11_READBACK_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stddef.h>

/// What begin() and map() return when they hand out no slot.
constexpr int WSMOD_D3D11_READBACK_NONE = -1;

/// A readback: its ring of slots.
typedef struct WSModD3D11Readback WSModD3D11Readback;

/// Call to make a readback whose slots are staging buffers of `bytes` each.
///
/// @param device  The device.
/// @param bytes   Each slot's size, in bytes.
/// @param slots   How many copies may be in flight at once.
/// @return The readback, or nullptr if a buffer could not be made.
[[nodiscard]] WSModD3D11Readback* wsmod_d3d11_readback_create_buffers(ID3D11Device* device, UINT bytes, size_t slots);

/// Call to make a readback whose slots are staging textures like `desc` (its usage, bind, CPU access and misc flags are
/// set for a staging texture the CPU reads).
///
/// @param device  The device.
/// @param desc    The texture copied from, or one like it.
/// @param slots   How many copies may be in flight at once.
/// @return The readback, or nullptr if a texture could not be made.
[[nodiscard]] WSModD3D11Readback* wsmod_d3d11_readback_create_textures(ID3D11Device* device,
                                                                       const D3D11_TEXTURE2D_DESC* desc, size_t slots);

/// Call to give back a readback's resources and queries (copies still on their way are dropped).
///
/// @param readback  The readback. May be nullptr.
void wsmod_d3d11_readback_destroy(WSModD3D11Readback* readback);

/// Call before the copies: the slot they go into.
///
/// @param readback  The readback. May be nullptr: no slot.
/// @return The next slot, or WSMOD_D3D11_READBACK_NONE while its last copies are still on their way. Until end(), the
///         same slot is returned again.
[[nodiscard]] int wsmod_d3d11_readback_begin(WSModD3D11Readback* readback);

/// The staging resource of a slot, to copy into.
///
/// @param readback  The readback.
/// @param slot      A slot begin() returned.
/// @return Its resource (no reference for the caller); nullptr for WSMOD_D3D11_READBACK_NONE.
[[nodiscard]] ID3D11Resource* wsmod_d3d11_readback_resource(const WSModD3D11Readback* readback, int slot);

/// The staging buffer of a slot, for a readback made by wsmod_d3d11_readback_create_buffers.
///
/// @param readback  The readback.
/// @param slot      A slot begin() returned.
/// @return Its buffer (no reference for the caller); nullptr for WSMOD_D3D11_READBACK_NONE, or if the slots are
///         textures.
[[nodiscard]] ID3D11Buffer* wsmod_d3d11_readback_buffer(const WSModD3D11Readback* readback, int slot);

/// Call after the copies into a slot: sets its fence on `context`, and the next begin() hands out the slot after it.
///
/// @param readback  The readback begin() was given.
/// @param context   The context the copies went on.
/// @param slot      What begin() returned.
void wsmod_d3d11_readback_end(WSModD3D11Readback* readback, ID3D11DeviceContext* context, int slot);

/// Call to read what has arrived: maps the oldest slot on its way, if the GPU has finished its copies, without waiting.
/// Call unmap() for it before map() again.
///
/// @param readback  The readback. May be nullptr: nothing.
/// @param context   The context the copies went on.
/// @param mapped    Receives the mapping.
/// @return The slot mapped, or WSMOD_D3D11_READBACK_NONE if none is on its way or the oldest has not arrived (the
///         later ones have not either).
[[nodiscard]] int wsmod_d3d11_readback_map(WSModD3D11Readback* readback, ID3D11DeviceContext* context,
                                           D3D11_MAPPED_SUBRESOURCE* mapped);

/// Call when done reading a slot map() mapped: unmaps it and frees it for begin().
///
/// @param readback  The readback.
/// @param context   The same context.
/// @param slot      What map() returned.
void wsmod_d3d11_readback_unmap(WSModD3D11Readback* readback, ID3D11DeviceContext* context, int slot);

/// Whether any slot's copies are on their way (ended, and not yet mapped and unmapped).
///
/// @param readback  The readback. May be nullptr: none.
/// @return True if one is.
[[nodiscard]] bool wsmod_d3d11_readback_pending(const WSModD3D11Readback* readback);

#endif
