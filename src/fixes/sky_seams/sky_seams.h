// sky_seams - the painted skies of Everstar Grove and the Cryo-Plex without the lines where their pictures meet
//
// Everstar Grove, its burned area, and the Cryo-Plex (whose sky houses can have too) have skies painted on a box around
// the viewer. Where two of its sides meet a line showed, and clouds were cut and shifted along it. The points of the
// three boxes and Everstar Grove's nine pictures are mended as they are loaded (box_edges says how), before they go to
// the graphics card. The Winterfest mall's sky is made the same way and misses nothing; the line in it is hardly there.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SKY_SEAMS_H
#define WSMOD_SKY_SEAMS_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_sky_seams_feature;

#endif
