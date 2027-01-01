// picture_light.h - what a picture's steps are as light, and how a monitor is shown light past white
//
// Only #defines and comments: lighting's and cmaa2's shaders and C code both read it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_PICTURE_LIGHT_H
#define WSMOD_GAME_PICTURE_LIGHT_H

/// What the picture's steps to this power are its light, white being 1.
#define WSMOD_PICTURE_POWER 2.2f

/// How much of the way from white to the monitor's brightest light goes as it is; the rest comes ever nearer to that.
#define WSMOD_PICTURE_LEFT_ALONE 0.45f

#endif
