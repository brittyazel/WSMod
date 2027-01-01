// hdr_sizes.h - what hdr.hlsl, lighting.hlsl, and hdr_output.c all need to know of HDR
//
// Only #defines and comments: the shader compiler reads it too.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_HDR_SIZES_H
#define WSMOD_LIGHTING_HDR_SIZES_H

// the brightest a pixel of the game's picture can be, in its own steps: white is 1
#define WSMOD_HDR_MOST 8.0
// from here on it is as bright as the light was; between white and this it comes up to that
#define WSMOD_HDR_FULL 2.0
// up to here the shading that is cut off at white without HDR is shown whole, and past it less and less up to that
#define WSMOD_HDR_DETAIL_TO 1.4

// how much of the way from white to the monitor's brightest light goes as it is; the rest comes ever nearer to that
// (game/picture_range.h has the same for cmaa2: hdr_output.c checks that)
#define WSMOD_HDR_LEFT_ALONE 0.45

// how the system makes light of a picture's steps, where it shows a program without HDR
#define WSMOD_HDR_CURVE_POWER 0 // the power 2.2, as an ordinary monitor does
#define WSMOD_HDR_CURVE_SRGB 1 // sRGB's own curve, as Windows does on an HDR monitor

#endif
