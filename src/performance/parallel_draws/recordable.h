// recordable - which of the render queue's batches can be drawn on another thread
//
// The models', the effects', and the buildings', but for those whose draw touches what the threads share: a model batch
// that draws into targets of its own (offscreen), an effect that asks the world for something (effect), a building
// still being loaded (building), and all until their draws' static data is set up. The file
// wsmod\parallel_buildings_off keeps the buildings on the thread that renders, to compare.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_RECORDABLE_H
#define WSMOD_PARALLEL_DRAWS_RECORDABLE_H

#include "batches.h"

/// Call to check, before hooking anything, that the game's code is the build this was written for.
///
/// @return False if it is not.
[[nodiscard]] bool wsmod_recordable_known();

/// Call once, from the feature's apply.
void wsmod_recordable_install();

/// Call to ask whether models can be recorded yet: until then a pass is left to the game, which gets them ready.
///
/// @return True once the model draw's static data is set up.
[[nodiscard]] bool wsmod_recordable_models_ready();

/// Call on the thread that renders, once the runner has returned, to note in each batch whether it can be recorded.
void wsmod_recordable_mark();

#endif
