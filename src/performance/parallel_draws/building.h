// building - the pieces of the game's buildings (its "interiors") in the render queue. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_BUILDING_H
#define WSMOD_PARALLEL_DRAWS_BUILDING_H

/// Call to learn whether a building's file is still being loaded. Its draw (FUN_1402d8010, build 16042) then finishes
/// the load if it is done by now: it sets up what was read and lets go of the load (FUN_1402d2330), which two threads
/// must not do at once. A file gets its load as it is made; the game's functions that touch it later only finish it and
/// let go of it, so a file without one stays so.
///
/// @param item  A building's item in the render queue.
/// @return True if it is, or if the item does not lead to a building.
[[nodiscard]] bool wsmod_building_loading(const void* item);

#endif
