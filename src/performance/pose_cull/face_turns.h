// face_turns - when each character's face was last worked out, so each is once in a while. Pure C (host-testable).
//
// One entry a character, found by its address: an entry another character took says nothing, and the face is then due.
// Doubt always costs a face worked out, never one left out for long. Any number of threads may ask at once, each about
// another character.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_POSE_CULL_FACE_TURNS_H
#define WSMOD_POSE_CULL_FACE_TURNS_H

#include <stdatomic.h>
#include <stdint.h>

/// Entries: a power of two, many times the characters there are, so that few share one.
#define WSMOD_FACE_TURNS_ENTRIES 4096

/// The entries. Zero it (a static one is) before the first use.
typedef struct {
    atomic_ullong entries[WSMOD_FACE_TURNS_ENTRIES]; ///< The character's mark (high half) and the time (low half).
} WSModFaceTurns;

/// Call to learn whether a character's face is due, and to note that it is worked out now if so. The first time a
/// character is asked about it is due, and its next turn comes early by a share of the period of its own, so that a
/// crowd seen at once does not come due at once.
///
/// @param turns      The entries.
/// @param character  The character; only its address is used.
/// @param now_ms     The time, in milliseconds (may wrap).
/// @param period_ms  How long after one turn the next is due; not 0.
/// @return True if its face is to be worked out now.
[[nodiscard]] bool wsmod_face_turns_due(WSModFaceTurns* turns, const void* character, uint32_t now_ms,
                                        uint32_t period_ms);

#endif
