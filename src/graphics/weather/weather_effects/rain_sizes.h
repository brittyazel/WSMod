// rain_sizes - the boxes the rain is in, and in what steps its drops differ
//
// Read by the C code and by the shaders alike, so that neither has a copy of its own: only #defines and comments. After
// a change run tools/build_shaders.py; a test compares the compiled shaders with what they were made from.
//
// The drops are in two boxes around the camera, one in the other: what falls out of one side comes in at the other. For
// that to show nowhere, all that a drop has fallen may start anew only after a way that is a whole number of boxes for
// each drop, however much faster or more aslant than the others it falls.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WEATHER_RAIN_SIZES_H
#define WSMOD_WEATHER_RAIN_SIZES_H

/// The nearer box, in meters: along the ground, both ways, and up.
#define WSMOD_RAIN_ACROSS_M 80
#define WSMOD_RAIN_UP_M 40
/// The farther one is so many times as large, and so are the drops in it: each stands for a few.
#define WSMOD_RAIN_FAR 3
/// A drop falls faster than others, or more aslant, by whole steps of one part in so many of its speed.
#define WSMOD_RAIN_STEPS 64
/// At the most so many steps of speed, and of slant to each side.
#define WSMOD_RAIN_SPEED_STEPS 6
#define WSMOD_RAIN_SLANT_STEPS 1
/// After so many meters what has fallen starts anew.
#define WSMOD_RAIN_PERIOD_M (WSMOD_RAIN_STEPS * WSMOD_RAIN_ACROSS_M * WSMOD_RAIN_FAR)

/// Splashes are in a square around the player, so many meters across: WSMOD_RAIN_PERIOD_M is a whole number of them.
#define WSMOD_SPLASH_ACROSS_M 30
/// Each lasts so long, in seconds, and is somewhere else after. After so many turns that starts anew.
#define WSMOD_SPLASH_S 0.3
#define WSMOD_SPLASH_TURNS 4096

/// The map of roofs around the player: so many meters across, in so many spots each way (a power of 2).
#define WSMOD_ROOF_ACROSS_M 64
#define WSMOD_ROOF_TEXELS 256

#endif
