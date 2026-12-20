// renderer_copy - a copy of the game's renderer object that records onto its own deferred context
//
// The game's renderer (C_140b61270, the D3D11 wrapper at PTR_140c65670, build 16042) is one 0x21e0-byte object that
// keeps a cache of the D3D11 state it has bound and issues every draw on the immediate context, under its own lock.
// A copy is a byte-for-byte copy of it taken at a fork (wsmod_renderer_copy_refresh); with the deferred context given
// the immediate context's state at the fork (platform's d3d11/state), the copied cache matches what is bound, so the
// copy draws exactly as the original would have from there. What happens to each part of the object:
//
//   +0x0000          vtable           the router's table for copies: the original methods, except slots 32-35
//                                     (the vertex and pixel shaders' constants Begin and End), which use the copy's
//                                     own ring of constant buffers (below), 63-64 (render-target pushes, which a
//                                     copy must never make: logged if one is), and 4-25 (the factories), which always
//                                     run on the game's renderer (wsmod_renderer_copy_game_only)
//   +0x2190/+0x2198  render targets   stacks of nodes linked through the renderer that a copy shares with the game's:
//                                     a push or pop on a copy corrupts the game's (render_queue keeps the batches that
//                                     would on the thread that renders)
//   +0x0008-+0x18c0  the base class   copied, as is; the draws read it. Within it:
//     +0x0470-+0x0488  running counts six uint32_t totals every draw adds to (draws, primitives and the like). A
//                                     later pass reads them: carried back after playback, the game's renderer gets
//                                     what each copy's counts grew by (wsmod_renderer_copy_count_growth, _add_counts).
//                                     Without it the main scene's models came out black.
//     +0x011c, +0x014c, +0x02fc       written by the terrain's draws too; not carried back, nothing seen to read them
//   +0x18c0          device           copied: shared, thread-safe
//   +0x18d0/+0x18d8  contexts         the copy's deferred context (ID3D11DeviceContext and ID3D11DeviceContext1)
//   +0x18e0-+0x1900  lock             zeroed: the copy's own, free
//   +0x1924, +0x1940, +0x1a70         read: constants bound at offsets, unbind before binding, pad to the minimum size
//   +0x1c08-+0x2030  state cache      copied; the copy's own from then on. The game's renderer keeps its own cache,
//                                     which matches the immediate context again after playback (its state is kept).
//                                     Within it:
//     +0x1c38, +0x1ca0, +0x1df0       the heads (0x28 bytes) of hash maps of rasterizer, depth-stencil and blend
//                                     states, shared through the copied pointers: a flush may add to them, so the
//                                     copy's heads are synced with the original's around one (state_maps,
//                                     wsmod_renderer_copy_sync_maps)
//     +0x1e30 (20), +0x1ef8 (20)      texture views and samplers, counted references that the renderer releases
//     +0x1ff0, +0x2008, +0x2018, +0x2028  shaders, counted too: the copy takes its own reference on each at a refresh
//                                     and gives them back after recording (wsmod_renderer_copy_drop_references)
//   +0x2030-+0x2110  constant pools   the buffer each slot writes (13 per stage) and the open slot: cleared, so
//                                     nothing reaches the game's pools from a copy, which uses its ring instead
//   +0x2110          pool object      copied, never reached (the ring is used instead)
//   +0x2118-+0x21e0  the rest of the cache (topology at +0x21b8): copied, the copy's own
//
// A field the draws change that the game reads after the pass must be carried back to the game's renderer, as the
// running counts are: the copy's changes are lost when the next fork refreshes it.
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
/// The D3D11 renderer's vtable (C_140b61270), as an RVA.
#define WSMOD_RENDERER_VTABLE_RVA 0xb61270u
/// The three maps of D3D11 state objects in the renderer (rasterizer, depth-stencil, blend: the state flush's dirty
/// bits 1, 2 and 4), each a header of WSMOD_RENDERER_STATE_MAP_SIZE bytes: an initializer for an array of
/// WSMOD_RENDERER_STATE_MAP_COUNT offsets.
#define WSMOD_RENDERER_STATE_MAPS {0x1c38u, 0x1ca0u, 0x1df0u}
#define WSMOD_RENDERER_STATE_MAP_COUNT 3u
#define WSMOD_RENDERER_STATE_MAP_SIZE 0x28u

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

/// The slots whose calls must never reach a copy, for wsmod_router_create: the renderer's factories (slots 4-25),
/// which make textures, buffers and shader sets that remember the renderer they were made by (+0x10) and later queue
/// their loads' work on its list (+0x1aa8), which the game drains on its own renderer only.
///
/// @return A static table of WSMOD_RENDERER_SLOTS entries.
[[nodiscard]] const bool* wsmod_renderer_copy_game_only();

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

/// Call after recording, before its command list is finished: unmaps constants still open (a Begin without its End),
/// counted as a failure. Windows' D3D11 fails FinishCommandList on a deferred context with a resource still mapped,
/// and the whole command list would be lost (DXVK lets it through).
///
/// @param copy  The copy.
void wsmod_renderer_copy_close(WSModRendererCopy* copy);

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
