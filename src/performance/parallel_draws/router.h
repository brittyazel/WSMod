// router - sends each call on the game's renderer object to the calling thread's own copy of it, when it has one
//
// The game reaches its renderer (the D3D11 wrapper at PTR_140c65670) only through its vtable: outside the
// wrapper's own code there are 2,108 calls through the vtable and no reads or writes of its fields. So swapping the
// object's vtable for one of thunks is enough to send every call elsewhere. Each thunk reads a TLS slot straight from
// the TEB (gs:[0x1480 + 8 * index]): when the calling thread has set it to a copy, the call goes to the same slot of
// the copies' vtable with the copy as `this`; when it is zero, as on every thread that never sets it, the call goes
// to the original method, as if nothing had changed.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_ROUTER_H
#define WSMOD_PARALLEL_DRAWS_ROUTER_H

#include <stddef.h>

/// The method table that the copies use, and the thunks that send calls to them.
typedef struct WSModRouter WSModRouter;

/// Call once, on any thread, to build the thunks for an object's vtable. Nothing changes for the object yet.
///
/// @param original      The object's vtable.
/// @param slots         How many methods it has.
/// @param replacements  `slots` entries: for each slot, the method the copies get, or nullptr for the original.
/// @return The router, or nullptr if there is no TLS slot the thunks can read or no memory; the reason is logged.
[[nodiscard]] WSModRouter* wsmod_router_create(void* const* original, size_t slots, void* const* replacements);

/// The vtable a copy must carry: the original methods, with the replacements given to wsmod_router_create.
///
/// @param router  The router.
/// @return Its static table.
[[nodiscard]] void* const* wsmod_router_copy_vtable(const WSModRouter* router);

/// Call to swap the object's vtable for the thunks. From then on, calls made on a thread that has set its copy go to
/// the copy.
///
/// @param router  The router.
/// @param object  The object whose vtable was given to wsmod_router_create.
/// @return False if the object no longer has that vtable.
[[nodiscard]] bool wsmod_router_install(const WSModRouter* router, void* object);

/// Call to put the object's own vtable back (calls then go to the original methods on every thread).
///
/// @param router  The router.
/// @param object  The object given to wsmod_router_install.
/// @return False if the object did not have the thunks.
[[nodiscard]] bool wsmod_router_uninstall(const WSModRouter* router, void* object);

/// Call to send the calling thread's calls on the object to `copy`, or, with nullptr, back to the object itself.
///
/// @param router  The router.
/// @param copy    The copy, or nullptr.
void wsmod_router_set_thread_copy(const WSModRouter* router, void* copy);

#endif
