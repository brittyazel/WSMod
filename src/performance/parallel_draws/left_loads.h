// left_loads - the resources whose unfinished load the recording threads left to the thread that renders. Pure C
// (host-testable).
//
// Every bind of a resource asks for its load twice, and many draws bind the same one: a list would be full of the same
// few. This is a set, so each is in it once, however many threads leave it at once; they take no lock.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_LEFT_LOADS_H
#define WSMOD_PARALLEL_DRAWS_LEFT_LOADS_H

#include <stddef.h>

/// The slots of the set: a power of two.
#define WSMOD_LEFT_LOADS_SLOTS 1024u
/// How many resources it takes: half the slots, so a free one is found soon. (Threads that add at the same moment may
/// go over it by one each.)
#define WSMOD_LEFT_LOADS_MOST (WSMOD_LEFT_LOADS_SLOTS / 2)

/// One resource.
typedef struct {
    void* _Atomic resource; ///< nullptr: a free slot.
    size_t kind; ///< What the caller gave with it; read it only once the threads that add are done.
} WSModLeftLoad;

/// The set. All zero is empty.
typedef struct {
    WSModLeftLoad slots[WSMOD_LEFT_LOADS_SLOTS];
    _Atomic size_t count; ///< How many it holds.
} WSModLeftLoads;

/// What adding a resource came to.
typedef enum {
    WSMOD_LEFT_LOAD_ADDED,
    WSMOD_LEFT_LOAD_REPEATED, ///< It was in the set already.
    WSMOD_LEFT_LOAD_NO_ROOM, ///< The set is full: it is not in it.
} WSModLeftLoadAdded;

/// Call from any thread to add a resource.
///
/// @param loads     The set.
/// @param resource  The resource; not nullptr.
/// @param kind      Kept with it, the first time.
/// @return Whether it was added, was there already, or found no room.
WSModLeftLoadAdded wsmod_left_loads_add(WSModLeftLoads* loads, void* resource, size_t kind);

/// Does something with one resource of the set.
///
/// @param resource  The resource.
/// @param kind      What was kept with it.
typedef void WSModLeftLoadDo(void* resource, size_t kind);

/// Call once the threads that add are done, to go through the resources, in no order, and empty the set.
///
/// @param loads  The set.
/// @param act    Called for each; it must not add to the set.
void wsmod_left_loads_take(WSModLeftLoads* loads, WSModLeftLoadDo* act);

#endif
