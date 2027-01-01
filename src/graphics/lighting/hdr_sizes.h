// hdr_sizes.h - what the shaders and the C code both need to know of HDR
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

// The three ways the finished frame is shown. hdr_look picks one, hdr_swap_chain sets the swap chain up for it, and
// hdr.hlsl writes the frame as it needs it. Where one cannot be had, the one before it is taken.
#define WSMOD_SHOWN_SDR 0 // as the game drew it, nothing past white
#define WSMOD_SHOWN_HDR10 1 // light in HDR10's steps, 10 bits a color: Linux, and Windows where the next cannot be had
#define WSMOD_SHOWN_SCRGB 2 // light as it is, 16-bit float: Windows
#define WSMOD_SHOWN_WAYS 3

// how bright 1 is in scRGB, in nits
#define WSMOD_HDR_SCRGB_NITS 80.0

#endif
