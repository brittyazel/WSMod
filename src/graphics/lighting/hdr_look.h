// hdr_look - how bright the finished frame is shown in HDR, from the settings and what is known of the monitor
//
// White is as bright as the system shows other programs' white, so that the game looks as it does without HDR, and what
// is past white goes up to the brightest the monitor has. Windows says both. Under Wine white is not known, whichever
// desktop it is: there it is 203 nits, which the HDR standard (ITU-R BT.2408) and Wayland's protocol take for the white
// of ordinary pictures, and which a desktop scales along with its own. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_HDR_LOOK_H
#define WSMOD_LIGHTING_HDR_LOOK_H

#include "options.h"

#include <stdint.h>

/// What is known of the monitor the game's window is on.
typedef struct {
    bool hdr; ///< It is in HDR.
    const void* monitor; ///< Which it is: only to compare.
    bool wine; ///< The system is Wine, not Windows.
    float white_nits; ///< How bright the system shows other programs' white; 0: not known.
    float peak_nits; ///< The brightest it says it can show; 0: not known.
} WSModHdrDisplay;

/// What the frame's shader is given: hdr.hlsl's constant buffer `display`.
typedef struct {
    float white_nits; ///< How bright white is; 0: no HDR.
    float room; ///< How far past white the monitor goes, in whites.
    float strength; ///< How far light past white goes; 1: as the picture has it.
    uint32_t curve; ///< How a picture's steps become light (WSMOD_HDR_CURVE_...).
} WSModHdrLook;

/// Call for how the frame is shown.
///
/// @param display  The monitor.
/// @param options  The settings.
/// @return It; all 0 if the monitor is not in HDR.
[[nodiscard]] WSModHdrLook wsmod_hdr_look(const WSModHdrDisplay* display, const WSModLightingOptions* options);

#endif
