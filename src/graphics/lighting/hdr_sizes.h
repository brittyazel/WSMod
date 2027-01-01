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
// a color past white is shown as it is up to the first brightness, and from the second on as white of its brightness
#define WSMOD_HDR_OWN_COLOR_TO 1.4
#define WSMOD_HDR_WHITE_FROM 2.0

// how the system makes light of a picture's steps, where it shows a program without HDR
#define WSMOD_HDR_CURVE_POWER 0 // the power 2.2, as an ordinary monitor does
#define WSMOD_HDR_CURVE_SRGB 1 // sRGB's own curve, as Windows does on an HDR monitor

#endif
