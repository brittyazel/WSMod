// effect - the game's effects (particles and ribbons) in the render queue: which of them can be drawn on another
// thread. Pure C (host-testable).
//
// An effect's batch (handler draw FUN_14032c620, build 16042) has one item, whose emitter draws itself through the
// seventh function of its vtable. What the emitters share when they draw:
//   - the ribbons' draw (FUN_140323d50) works out its order in two arrays of the game's: one ribbon at a time;
//   - an emitter whose space follows the ground (EMITTER_SPACE) asks the world for its height: not looked into, and
//     none was seen in a city, so such an emitter is drawn on the thread that renders;
//   - a particle emitter makes a table the first time it is drawn (FUN_1403135b0), with memory and random numbers from
//     the game: made beforehand on the thread that renders (effect_tables).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_EFFECT_H
#define WSMOD_PARALLEL_DRAWS_EFFECT_H

#include <stdint.h>

/// What kind of emitter an effect's item has.
typedef enum {
    WSMOD_EFFECT_UNKNOWN, ///< Not one of those below.
    WSMOD_EFFECT_PARTICLES,
    WSMOD_EFFECT_RIBBON,
    WSMOD_EFFECT_DRAWLESS, ///< Its draw does nothing.
} WSModEffectKind;

/// Where a class's vtable is, for wsmod_effect_kind.
///
/// @param vtable  A vtable.
/// @return Its RVA in the game's image.
typedef uint32_t WSModEffectRvaOf(const void* vtable);

/// Call to get an item's emitter.
///
/// @param item  An effect's item in the render queue.
/// @return Its emitter; nullptr if it has none.
[[nodiscard]] void* wsmod_effect_emitter(const void* item);

/// Call to learn what kind of emitter an item has.
///
/// @param item    An effect's item in the render queue.
/// @param rva_of  Finds a vtable's RVA.
/// @return The kind.
[[nodiscard]] WSModEffectKind wsmod_effect_kind(const void* item, WSModEffectRvaOf* rva_of);

/// Call to learn whether an effect has nothing to draw, by the tests its draw starts with: no particles, or its part of
/// the model is hidden or clear.
///
/// @param item  An effect's item in the render queue.
/// @param kind  Its kind.
/// @return True if its draw returns at once.
[[nodiscard]] bool wsmod_effect_draws_nothing(const void* item, WSModEffectKind kind);

/// Call to learn whether an effect can be drawn on another thread.
///
/// @param item          An effect's item in the render queue.
/// @param kind          Its kind.
/// @param points_bytes  How much room a copy of the renderer has for one effect's points (its indices take a third of
///                      that at the most).
/// @return True if it can.
[[nodiscard]] bool wsmod_effect_recordable(const void* item, WSModEffectKind kind, uint64_t points_bytes);

#endif
