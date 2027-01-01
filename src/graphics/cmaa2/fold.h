// fold - a picture that goes past white, folded into 0 to 1, for a monitor
//
// CMAA2 works on 8 bits a color, which end at 1. fold.hlsl folds the picture into that for it: in proportion up to where
// the monitor is shown light as it is, and then closer and closer together, about as the monitor shows it. An edge
// against the sun is then smoothed as it is seen, where a plain mean of the two is nearly as bright as the sun. So it goes
// by how bright the monitor is. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CMAA2_FOLD_H
#define WSMOD_CMAA2_FOLD_H

/// How a picture is folded: fold.hlsl's constant buffer `fold`.
typedef struct {
    float slope; ///< What colors are multiplied by,
    float from; ///< up to this one, in the picture's steps.
    /// The brightest color kept. What is brighter is this bright: the monitor shows no difference, and the steps lie so
    /// far apart up there that the sun, 4 to 8 times white, had patches that came and went.
    float to;
    float unused; ///< Constants come in rows of four.
} WSModFold;

/// Call to learn how a picture is folded.
///
/// @param brightest  The brightest light the monitor is given, white being 1 (game/picture_range); more than 1.
/// @return It.
[[nodiscard]] WSModFold wsmod_fold_for(float brightest);

#endif
