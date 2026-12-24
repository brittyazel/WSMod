// light_probe - diagnostic: how the game lights the scene, in numbers
//
// Not a change to the game but a tool for finding out why its light looks as it does. Every few seconds it writes one
// frame's lighting to wsmod.log: for each draw of the sun and sky, a few lamps and the last colour pass, the constants
// the game gave the shader, with the sun's and the sky's strength worked out (light_facts), and the formats of what is
// read and drawn into. And how long the graphics card took for each part of the lighting, a frame on average.
//
// It watches the draws through d3d11/hooks, copies the constants on the GPU as they are bound and reads them back
// frames later, so nothing waits; the picture is not touched. The times include what ssao and shadows draw before a
// lighting draw: while the files wsmod\ssao_off and wsmod\shadows_off are there, they are the game's alone.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHT_PROBE_H
#define WSMOD_LIGHT_PROBE_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_light_probe_feature;

#endif
