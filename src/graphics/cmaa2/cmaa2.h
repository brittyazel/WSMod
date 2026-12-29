// cmaa2 - smoother edges: CMAA2 in place of the game's FXAA
//
// The game's last step on a frame of the world, before the interface is drawn, is FXAA (build 16042): one shader that
// looks for contrast in brightness in the finished picture and blurs across it, and at its higher levels mixes in the
// pixels around as well, so that textures and small things get softer too. CMAA2 (libs/cmaa2, by Intel, 2018) lists the
// pixels at edges, of color as well as of brightness, looks along each edge for the shape it belongs to, and writes
// only the pixels that change.
//
// FXAA's draw is found by its shader's checksum (fxaa_shaders). Right before it CMAA2 works on a copy of the picture it
// is about to read (cmaa2_passes), and the draw itself is made with a shader that shows the result in place of FXAA's:
// so never both. The game also makes small pictures with FXAA (characters' portraits); those, and any that is scaled,
// stay as they are. With FXAA off in the game's settings there is no draw to take, and no smoothing at all.
//
// CMAA2 changes only what lies along an edge, so grass, twigs, and all that is far away flickered more with it than
// with FXAA as the camera moved. So a part of the last frame is mixed in, followed by the camera's movement and the
// world's depth (last_frame, view_motion). Where that cannot be, small things that stand out are softened, by FXAA's
// own rule.
//
// Measured outside the game (2026-12-26; Radeon RX 7900 XT, DXVK, 3440x1440): 0.22 ms of the GPU, where FXAA takes 0.13
// and CMAA2 alone 0.12. On screenshots moved by parts of a pixel, against the same with 16 times the pixels, what
// flickers is 19 to 30% less than FXAA's near by and 41 to 45% less far away, where CMAA2 alone had 18 to 36% more. The
// error is smaller too. Far away it is a little softer than FXAA. SMAA was as good as CMAA2 on a still picture, and
// slower.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CMAA2_H
#define WSMOD_CMAA2_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_cmaa2_feature;

#endif
