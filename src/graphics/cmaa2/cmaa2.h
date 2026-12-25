// cmaa2 - smoother edges: CMAA2 in place of the game's FXAA
//
// The game's last step on a frame of the world, before the interface is drawn, is FXAA (build 16042): one shader that
// looks for contrast in brightness in the finished picture and blurs across it, and at its higher levels mixes in the
// pixels around as well, so that textures and small things get softer too. CMAA2 (libs/cmaa2, by Intel, 2018) lists the
// pixels at edges, of colour as well as of brightness, looks along each edge for the shape it belongs to, and writes
// only the pixels that change.
//
// FXAA's draw is found by its shader's checksum (fxaa_shaders). Right before it CMAA2 works on a copy of the picture it
// is about to read (cmaa2_passes), and the draw itself is made with a shader that shows the result in place of FXAA's:
// so never both. The game also makes small pictures with FXAA (characters' portraits); those, and any that is scaled,
// stay as they are. With FXAA off in the game's settings there is no draw to take, and no smoothing at all.
//
// Measured outside the game (2026-12-25; Radeon RX 7900 XT, DXVK, 3440x1440): 0.11 ms of the GPU, as FXAA takes; and on
// a drawn picture, against the same drawn 64 times as finely, an error of 2.2 of 255 to FXAA's 4.2 and 5.7 with
// neither. SMAA was as good (2.0) and took 0.15 ms. In the game all three look alike at that resolution.
//
// Like FXAA it knows only the one frame: what shimmers while the camera moves still does.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CMAA2_H
#define WSMOD_CMAA2_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_cmaa2_feature;

#endif
