// view_array - a texture's list of views by mip level, kept in one place while threads read it. Pure C (host-testable).
//
// The game keeps the views it made of a texture in an array it lengthens (FUN_1402a2ff0) when a higher mip level is
// asked for the first time: the entries go to a new array and the old one is freed. A recording thread that reads a
// view made already takes no lock, so it could read the old array as another thread, holding the lock, freed it. The
// array is therefore made as long as it can get the first time it is lengthened, when it has no entries to read yet,
// and never moves again. Only the three view getters game_locks hooks lengthen these arrays.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_VIEW_ARRAY_H
#define WSMOD_VIEW_ARRAY_H

#include <stdint.h>

/// The slots an array is given: more than the mip levels a Direct3D 11 texture can have (15), and as many as the
/// game's own getter allows (FUN_1402a1370 refuses mip 17 and up).
#define WSMOD_VIEW_ARRAY_SLOTS 17

/// The game's array, as it lies in its texture objects.
typedef struct {
    void** views; ///< One per mip level; nullptr where none is made yet.
    uint64_t count; ///< How many slots `views` has.
} WSModViewArray;

/// The game's function that lengthens an array to `count` slots (FUN_1402a2ff0), the new ones nullptr. It writes the
/// new array's address before the new count.
typedef void WSModViewArrayGrow(WSModViewArray* array, uint64_t count);

/// Call to find out, without a lock, whether the view for a mip level is made already.
///
/// @param array  The texture's array.
/// @param mip    The mip level.
/// @return True if it is: the getter only reads it then.
[[nodiscard]] bool wsmod_view_array_made(const WSModViewArray* array, uint32_t mip);

/// Call before the game's getter runs for a view that is not made yet, under the lock when threads record: if the
/// getter would lengthen the array, lengthens it to WSMOD_VIEW_ARRAY_SLOTS instead, so that it does not have to again.
///
/// @param array  The texture's array.
/// @param mip    The mip level the getter is asked for.
/// @param grow   The game's function that lengthens an array.
void wsmod_view_array_reserve(WSModViewArray* array, uint32_t mip, WSModViewArrayGrow* grow);

#endif
