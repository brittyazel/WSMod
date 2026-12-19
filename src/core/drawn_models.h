// drawn_models - which models the scene's recorded passes drew in a frame, for a feature that asks what is visible
//
// parallel_draws notes every batch of the main scene's pass and of the shadow map's pass; the items of a model batch
// point at their model (item +0x30). Features never include each other, so when one asks (wsmod_drawn_models_want),
// parallel_draws adds those models here as it notes them, and the feature that asked ends each frame and looks its
// models up. Only the thread that renders (the game's main thread) uses it, so it takes no lock. The game's own
// cull (frustum, too small on screen) has already run on what the passes draw; nothing here tests visibility itself.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DRAWN_MODELS_H
#define WSMOD_DRAWN_MODELS_H

#include <stddef.h>

/// The recorded passes whose models are noted.
typedef enum {
    WSMOD_DRAWN_MAIN, ///< pass 0 of the main scene
    WSMOD_DRAWN_SHADOW, ///< pass 0 of the shadow map's view
    WSMOD_DRAWN_PASSES,
} WSModDrawnPass;

/// Call once, from a feature's apply: from then on parallel_draws notes the models its passes draw.
void wsmod_drawn_models_want();

/// Call to learn whether a feature asked: parallel_draws notes the models only then.
///
/// @return True once wsmod_drawn_models_want was called.
[[nodiscard]] bool wsmod_drawn_models_wanted();

/// Call for each model item a pass draws, on the thread that renders.
///
/// @param pass   Which pass.
/// @param model  The model (the item's +0x30).
void wsmod_drawn_models_add(WSModDrawnPass pass, const void* model);

/// Call when a frame ends, on the thread that renders: the models noted since the last call become the frame's, and
/// noting starts again for the next.
void wsmod_drawn_models_end_frame();

/// Call after wsmod_drawn_models_end_frame to learn whether the ended frame's pass drew a model.
///
/// @param pass   Which pass.
/// @param model  The model.
/// @return True if it drew at least one item of it.
[[nodiscard]] bool wsmod_drawn_models_contains(WSModDrawnPass pass, const void* model);

/// Call after wsmod_drawn_models_end_frame to learn how many models a pass drew in the ended frame.
///
/// @param pass  Which pass.
/// @return How many different models (0 if the pass was not recorded that frame).
[[nodiscard]] size_t wsmod_drawn_models_count(WSModDrawnPass pass);

#endif
