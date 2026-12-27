// router - sends each call on the game's renderer object to the calling thread's own copy of it, when it has one
//
// The game reaches its renderer (the D3D11 wrapper at PTR_140c65670) only through its vtable: outside the
// wrapper's own code there are 2,108 calls through the vtable and no reads or writes of its fields. So swapping the
// object's vtable for one of thunks is enough to send every call elsewhere. Each thunk reads a TLS slot straight from
// the TEB (gs:[0x1480 + 8 * index], or, for an index past the 64 slots the TEB holds, the table that gs:[0x1780] points
// to, if the thread has one): when the calling thread has set it to a copy, the call goes to the same slot of
// the copies' vtable with the copy as `this`; when it is zero, as on every thread that never sets it, the call goes
// to the original method, as if nothing had changed. Some slots never go to a copy (`to_object`): their thunk, in the
// object's vtable and in the copies', calls the original method on the object itself, whichever thread calls and
// whatever `this` it passed: for methods whose result remembers the renderer it was made by.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_ROUTER_H
#define WSMOD_PARALLEL_DRAWS_ROUTER_H

#include <stddef.h>

/// The method table that the copies use, and the thunks that send calls to them.
typedef struct WSModRouter WSModRouter;

/// Call as the game starts, before other code has taken the TLS slots the TEB holds itself: takes the one the next
/// router will use. Without it wsmod_router_create takes one then, which costs each thunk a second read if it is a
/// later slot.
void wsmod_router_reserve();

/// Call once, on any thread, to build the thunks for an object's vtable. Nothing changes for the object yet.
///
/// @param object        The object the thunks will be installed on (wsmod_router_install): `to_object` slots call it.
/// @param original      The object's vtable.
/// @param slots         How many methods it has.
/// @param replacements  `slots` entries: for each slot, the method the copies get, or nullptr for the original.
/// @param to_object     `slots` entries: true for a slot whose calls always go to `object`'s original method, from
///                      any thread and from a copy too (its replacement, if any, is not used).
/// @return The router, or nullptr if there is no TLS slot the thunks can read or no memory; the reason is logged.
[[nodiscard]] WSModRouter* wsmod_router_create(void* object, void* const* original, size_t slots,
                                               void* const* replacements, const bool* to_object);

/// The vtable a copy must carry: the original methods, with the replacements given to wsmod_router_create.
///
/// @param router  The router.
/// @return Its table, which lasts as long as the router.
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
/// @return False if the thread's value could not be set (no memory for its expansion table): its calls still go to the
///         object itself, so a thread that records must not draw.
bool wsmod_router_set_thread_copy(const WSModRouter* router, void* copy);

/// Call to learn whether the calling thread's calls go to a copy.
///
/// @param router  The router.
/// @return The copy it set (wsmod_router_set_thread_copy), or nullptr.
[[nodiscard]] void* wsmod_router_thread_copy(const WSModRouter* router);

#endif
