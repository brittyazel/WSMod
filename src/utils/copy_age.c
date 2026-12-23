// copy_age.c - the counts (see copy_age.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "copy_age.h"

/// Keeps it.
void wsmod_copy_age_bound(WSModCopyAge* age, const bool bound) {
    age->bound = bound;
}

/// A change, if it is bound.
void wsmod_copy_age_drawn(WSModCopyAge* age) {
    if (age->bound) {
        age->changes++;
    }
}

/// The copy is an earlier frame's from now on.
void wsmod_copy_age_frame_end(WSModCopyAge* age) {
    age->this_frame = false;
}

/// Made in this frame, and nothing drawn since.
bool wsmod_copy_age_holds(const WSModCopyAge* age) {
    return age->this_frame && age->copied == age->changes;
}

/// Another version.
void wsmod_copy_age_made(WSModCopyAge* age) {
    age->this_frame = true;
    age->copied = age->changes;
    age->version++;
}
