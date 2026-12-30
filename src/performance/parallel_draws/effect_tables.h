// effect_tables - the table a particle emitter makes the first time it is drawn, made on the thread that renders
//
// The game makes it in the emitter's draw (FUN_1403135b0, build 16042), with memory from its allocator and random
// numbers from the scene. So that no recording thread does that, it is made before a pass's effects are recorded: the
// same function, a moment earlier.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_EFFECT_TABLES_H
#define WSMOD_PARALLEL_DRAWS_EFFECT_TABLES_H

/// Call once, from the feature's apply.
///
/// @return False if the game's function is not the build this knows: effects must not be recorded then.
[[nodiscard]] bool wsmod_effect_tables_known();

/// Call on the thread that renders before a particle emitter is drawn on another: makes its table if it has none.
///
/// @param emitter  The particle emitter.
void wsmod_effect_tables_make(void* emitter);

#endif
