// ground_memory - how high the ground is at the places it was asked for lately. Pure C (host-testable).
//
// A place is a square of 2 cm, and 5 cm of height, as the ground asked for is the one below: on a bridge another than
// under it. An answer is good for a second to a second and a half, each place its own time, so that a crowd's do not
// all run out at once: what stands there may have been loaded or moved meanwhile.
//
// Any number of threads may use it at once without a lock. An entry is two numbers, written one after the other: the
// answer, and the place's mark mixed with it. Halves of two threads' entries do not fit each other, and say nothing. In
// doubt it knows nothing, which only costs a look at the ground.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_POSE_CULL_GROUND_MEMORY_H
#define WSMOD_POSE_CULL_GROUND_MEMORY_H

#include <stdatomic.h>
#include <stdint.h>

/// Entries: a power of two, many times the places asked for in a second, so that few share one.
#define WSMOD_GROUND_MEMORY_ENTRIES 16384
/// The side of a place, and its height, in meters.
#define WSMOD_GROUND_MEMORY_SIDE_M 0.02f
#define WSMOD_GROUND_MEMORY_HEIGHT_M 0.05f
/// How long an answer is good at least, and up to how much longer by its place, in milliseconds.
#define WSMOD_GROUND_MEMORY_GOOD_MS 1000
#define WSMOD_GROUND_MEMORY_LONGER_MS 512

/// The entries. Zero it (a static one is) before the first use.
typedef struct {
    struct {
        atomic_ullong mixed; ///< The place's mark, exclusive-or `answer`.
        atomic_ullong answer; ///< The height (a float's bits, high half) and when it was looked up (low half).
    } entries[WSMOD_GROUND_MEMORY_ENTRIES];
} WSModGroundMemory;

/// Call to get a place's mark.
///
/// @param scene  The scene it is in; only its address is used.
/// @param at     The place: x, y (up), and z, in meters.
/// @return It; 0 if one of the numbers is none, or too large for a place in the world: it is not kept then.
[[nodiscard]] uint64_t wsmod_ground_memory_mark(const void* scene, const float at[3]);

/// Call to learn the ground's height at a place.
///
/// @param memory  The entries.
/// @param mark    The place's mark.
/// @param now_ms  The time, in milliseconds (may wrap).
/// @param height  Receives it.
/// @return False if it is not known, or no longer.
[[nodiscard]] bool wsmod_ground_memory_find(WSModGroundMemory* memory, uint64_t mark, uint32_t now_ms, float* height);

/// Call to keep what was looked up.
///
/// @param memory  The entries.
/// @param mark    The place's mark.
/// @param now_ms  The time.
/// @param height  How high the ground is there.
void wsmod_ground_memory_keep(WSModGroundMemory* memory, uint64_t mark, uint32_t now_ms, float height);

#endif
