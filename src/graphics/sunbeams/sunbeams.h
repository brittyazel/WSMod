// sunbeams - beams of sunlight in the air (an experiment)
//
// The game's air is empty: the sun comes through a canopy without a trace but on the ground. This adds up how much of
// the air in front of each pixel the sun shines on, by the game's own shadow map (beam_passes), and adds that to the
// picture as light. It is only ever added, so nothing gets darker, and only where the air is sunnier than around it, so
// nothing is washed out in the open. The game has light shafts of its own, drawn only when the camera is under water:
// there are none of these there.
//
// It listens to d3d11/hooks before shadows and lighting do, so it finds the lighting draws as the game made them.
// While wsmod\sunbeams_off is there, there are none.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SUNBEAMS_H
#define WSMOD_SUNBEAMS_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_sunbeams_feature;

#endif
