// model_points - the points of a model's shape as it is loaded, for the features that change some
//
// FUN_14030dbb0 makes what is drawn of a model from its file, once that is read (build 16042), on whatever thread loads
// it. This module owns the single hook on it: a feature says which file it means, and is given the points before they
// go to the graphics card.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_MODEL_POINTS_H
#define WSMOD_GAME_MODEL_POINTS_H

#include <stdint.h>

/// The points, in the memory of the file.
typedef struct {
    uint8_t* bytes; ///< nullptr if they cannot be read.
    uint32_t count;
    uint16_t size; ///< How many bytes one has.
} WSModModelPoints;

/// What a feature does with them. Check the count and the size first: they say whether it is the file that is known.
///
/// @param points  They.
typedef void WSModModelPointsChange(const WSModModelPoints* points);

/// Call from a feature's apply to change a model's points each time it is loaded. The first call installs the hook.
///
/// @param name    The file's name or a part of it, in lower case; kept, not copied.
/// @param change  What to do.
/// @return False if the game's code is not known, the hook cannot be installed, or there are too many. The reason is in
///         the log.
[[nodiscard]] bool wsmod_model_points_change(const char* name, WSModModelPointsChange* change);

#endif
