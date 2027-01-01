// hdr_look - which way the finished frame is shown, and how bright, from the settings and what is known of the monitor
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

/// Whether HDR is on in Windows' display settings.
typedef enum {
    WSMOD_HDR_SWITCH_UNKNOWN, ///< It does not say: Wine, or an old Windows.
    WSMOD_HDR_SWITCH_OFF,
    WSMOD_HDR_SWITCH_ON,
} WSModHdrSwitch;

/// What is known of the monitor the game's window is on.
typedef struct {
    const void* monitor; ///< Which it is: only to compare.
    bool wine; ///< The system is Wine, not Windows.
    bool hdr; ///< DXGI says that it is in HDR. DXVK's says so of every monitor if its own setting allows HDR.
    WSModHdrSwitch windows; ///< What Windows itself says.
    float white_nits; ///< How bright Windows shows other programs' white; 0: not known.
    float peak_nits; ///< The brightest it can show; 0: not known.
} WSModHdrDisplay;

/// How frames are shown, and what their shader is given: hdr.hlsl's constant buffer `display`. All 0 is without HDR.
typedef struct {
    uint32_t way; ///< WSMOD_SHOWN_...
    float white_nits; ///< How bright white is.
    float room; ///< How far past white the monitor goes, in whites.
    float unused; ///< Constants come in rows of four.
} WSModHdrLook;

/// Call for how frames are shown.
///
/// @param display  The monitor.
/// @param options  The settings.
/// @return It.
[[nodiscard]] WSModHdrLook wsmod_hdr_look(const WSModHdrDisplay* display, const WSModLightingOptions* options);

/// Call for why a monitor is shown frames without HDR.
///
/// @param display  The monitor.
/// @return It, for the log: whose setting it is.
[[nodiscard]] const char* wsmod_hdr_why_without(const WSModHdrDisplay* display);

#endif
