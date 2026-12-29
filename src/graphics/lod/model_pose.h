// model_pose - how a model stands that has a skeleton
//
// The points of such a model are stored as they were when they were fastened to its bones. The game puts them where the
// bones are. Mostly that is where they were, but some models are turned half around by it, and some have parts that are
// stored hundreds of meters large. The box in the file's head is around the model as it stands, so that tells which.
// Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_MODEL_POSE_H
#define WSMOD_LOD_MODEL_POSE_H

#include "model_file.h"

/// Where a model's geometry has what fastens its points.
typedef struct {
    uint64_t points_at; ///< The points in the file.
    size_t stride; ///< How many bytes one has.
    size_t bones_in; ///< Where in a point the numbers of its four bones are, a byte each...
    size_t shares_in; ///< ...and how much each of them counts, the same.
    bool has_shares; ///< Else the first counts alone.
    WSModFileList parts; ///< The parts' records.
    size_t part_bytes; ///< How many bytes one has.
} WSModFastened;

/// Call to put a model's points where its bones have them, if they do not fill its box as they are and do so better
/// then.
///
/// @param file      The file.
/// @param fastened  Where to find what.
/// @param shape     Its points, all that the file has; receives their places.
void wsmod_model_pose(const WSModModelFile* file, const WSModFastened* fastened, WSModModelShape* shape);

/// Call to learn whether a shape is about as large as its file says.
///
/// @param file   The file.
/// @param shape  The shape, measured.
/// @return False if it is far larger: it was not understood.
[[nodiscard]] bool wsmod_model_in_box(const WSModModelFile* file, const WSModModelShape* shape);

#endif
