// ssao - screen-space ambient occlusion added to the game's renderer
//
// The game lights its scene in a deferred pass and has no ambient occlusion, so creases, corners and the ground under
// things are as bright as open surfaces. This darkens them: when a lighting round of the game starts, it works out from
// the depth buffer how hidden each pixel is, smooths that, and multiplies it into the alpha of a copy of the G-buffer,
// which the game's lighting multiplies its sky light by; when the round ends, the rest of the light the round added
// gets direct_light_percent of it. That happens before fog, water, particles and the interface are drawn, so none of
// those are darkened.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SSAO_H
#define WSMOD_SSAO_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. It hooks D3D11 when the game makes its device; if anything it needs
/// is missing it logs that once and leaves the picture as it was.
extern const WSModFeature wsmod_ssao_feature;

#endif
