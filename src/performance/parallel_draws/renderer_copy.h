// renderer_copy - a copy of the game's renderer object that records onto its own deferred context
//
// The game's renderer (C_140b61270, the D3D11 wrapper at PTR_140c65670, build 16042) is one 0x21e0-byte object that
// keeps a cache of the D3D11 state it has bound and issues every draw on the immediate context, under its own lock.
// A copy is a byte-for-byte copy of it taken at a fork, with these changed:
//   - its vtable: the original methods, except that the four that hand out constants (slots 32-35, the vertex and
//     pixel shaders' Begin and End) use the copy's own ring of constant buffers instead of the game's pools, which
//     the copies must not share;
//   - its immediate context (+0x18d0) and ID3D11DeviceContext1 (+0x18d8): the copy's deferred context;
//   - its lock (+0x18e0 to +0x1900): free.
// The state cache holds counted references to game objects (texture views, samplers, shaders) that the renderer
// releases when it binds something else, so a copy takes its own reference on each at a refresh and gives them back
// with wsmod_renderer_copy_drop_references. And three of its fields head hash maps of D3D11 state objects that a
// draw may add to (rasterizer, depth-stencil and blend states), which a copy shares with the original through the
// copied pointers: wsmod_renderer_copy_sync_maps keeps the two headers the same around such a draw.
// With the deferred context given the immediate context's state at the fork (context_state), the copied cache
// matches what is bound, so the copy draws exactly as the original would have from there.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_RENDERER_COPY_H
#define WSMOD_PARALLEL_DRAWS_RENDERER_COPY_H

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

#include <stddef.h>
#include <stdint.h>

/// The renderer object's size and its methods.
#define WSMOD_RENDERER_SIZE 0x21e0u
#define WSMOD_RENDERER_SLOTS 95u

/// Fields of the renderer object.
#define WSMOD_RENDERER_DEVICE 0x18c0u ///< ID3D11Device*
#define WSMOD_RENDERER_CONTEXT 0x18d0u ///< ID3D11DeviceContext*: the immediate context
#define WSMOD_RENDERER_CONTEXT1 0x18d8u ///< ID3D11DeviceContext1*: the same context
#define WSMOD_RENDERER_LOCK 0x18e0u ///< its lock: owner thread, count, waiters, event (4 x 8 bytes)
#define WSMOD_RENDERER_CBUFFER_OFFSETS 0x1924u ///< int: constants are bound at offsets (*SetConstantBuffers1)
#define WSMOD_RENDERER_CBUFFER_REBIND 0x1940u ///< int: 0 = unbind a slot before binding it at an offset
/// Six uint32_t running counts that every draw adds to (+0x470 to +0x488: totals of draws, primitives and the like).
/// A later pass reads them: when the recorded draws were missing from the game's renderer's counts, the models of
/// the main scene came out black.
#define WSMOD_RENDERER_COUNTS_AT 0x470u
#define WSMOD_RENDERER_COUNTS 6u

/// A copy.
typedef struct WSModRendererCopy WSModRendererCopy;

/// The methods a copy uses in place of the original's, by slot (nullptr: the original's): for wsmod_router_create.
///
/// @return A static table of WSMOD_RENDERER_SLOTS entries.
[[nodiscard]] void* const* wsmod_renderer_copy_replacements();

/// Call once per copy, on the thread that renders, to make its deferred context and its ring.
///
/// @param device  The game's device.
/// @param vtable  The vtable the copy carries (wsmod_router_copy_vtable).
/// @return The copy, or nullptr if the deferred context cannot be made; the reason is logged.
[[nodiscard]] WSModRendererCopy* wsmod_renderer_copy_create(ID3D11Device* device, void* const* vtable);

/// Call at a fork, while nothing else uses the renderer: copies `renderer` into the copy, then makes the changes
/// listed above, and starts its ring afresh (the next command list writes each buffer with DISCARD first).
///
/// @param copy      The copy.
/// @param renderer  The game's renderer object.
void wsmod_renderer_copy_refresh(WSModRendererCopy* copy, const void* renderer);

/// Call after recording, before the next refresh: gives back the references to game objects that the copy's state
/// cache holds.
///
/// @param copy  The copy.
void wsmod_renderer_copy_drop_references(WSModRendererCopy* copy);

/// Which way wsmod_renderer_copy_sync_maps copies the three state-object maps' headers.
typedef enum {
    WSMOD_MAPS_TO_COPY, ///< the original's into the copy, before the copy may add to them
    WSMOD_MAPS_TO_ORIGINAL, ///< the copy's into the original, after
} WSModMapsDirection;

/// Call around anything that may add to the renderer's state-object maps on a copy, holding a lock that every
/// other user of those maps holds too.
///
/// @param copy       The copy.
/// @param renderer   The game's renderer object.
/// @param direction  Which way to copy.
void wsmod_renderer_copy_sync_maps(WSModRendererCopy* copy, void* renderer, WSModMapsDirection direction);

/// Adds to `growth` how much the copy's running counts (WSMOD_RENDERER_COUNTS_AT) grew since its refresh.
///
/// @param copy    The copy, after recording.
/// @param growth  Added to, count by count.
void wsmod_renderer_copy_count_growth(const WSModRendererCopy* copy, uint32_t growth[WSMOD_RENDERER_COUNTS]);

/// Adds `growth` to `renderer`'s running counts, as if the copies' draws had been made through it.
///
/// @param renderer  The game's renderer object.
/// @param growth    What the copies' counts grew by.
void wsmod_renderer_copy_add_counts(void* renderer, const uint32_t growth[WSMOD_RENDERER_COUNTS]);

/// Whether `object` is this copy's renderer object.
///
/// @param copy    The copy.
/// @param object  A renderer object.
/// @return True if it is the copy's.
[[nodiscard]] bool wsmod_renderer_copy_is(const WSModRendererCopy* copy, const void* object);

/// The copy as the renderer object that the router sends calls to.
///
/// @param copy  The copy.
/// @return The object.
[[nodiscard]] void* wsmod_renderer_copy_object(WSModRendererCopy* copy);

/// The copy's deferred context.
///
/// @param copy  The copy.
/// @return The context; the copy keeps the reference.
[[nodiscard]] ID3D11DeviceContext1* wsmod_renderer_copy_context(const WSModRendererCopy* copy);

/// How many times since its last refresh the copy could not hand out constants as asked (it handed out scratch
/// memory instead, so the draw that used them is wrong, but nothing crashed).
///
/// @param copy  The copy.
/// @return The count.
[[nodiscard]] uint32_t wsmod_renderer_copy_failures(const WSModRendererCopy* copy);

#endif
