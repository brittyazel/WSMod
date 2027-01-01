// hdr_look.c - see hdr_look.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "hdr_look.h"

#include "hdr_sizes.h"

#include <math.h>

/// White where the system does not say.
static constexpr float STANDARD_WHITE_NITS = 203.0f;
/// The brightest a monitor is given unless it is set: many say more than they can show, and light is made for no more.
static constexpr float MOST_NITS = 1000.0f;
/// What DXVK says of an HDR monitor whose own data it cannot read, as under Wine, which does not hand that on.
static constexpr float DXVK_UNKNOWN_NITS = 1499.0f;

/// A setting goes before what the system says.
WSModHdrLook wsmod_hdr_look(const WSModHdrDisplay* display, const WSModLightingOptions* options) {
    WSModHdrLook look = {};
    if (!display->hdr) {
        return look;
    }
    look.white_nits = display->white_nits > 0.0f ? display->white_nits : STANDARD_WHITE_NITS;
    if (options->hdr_paper_white_nits > 0) {
        look.white_nits = (float)options->hdr_paper_white_nits;
    }
    float peak = (float)WSMOD_HDR_USUAL_PEAK_NITS;
    if (display->peak_nits > 0.0f && display->peak_nits != DXVK_UNKNOWN_NITS) {
        peak = fminf(display->peak_nits, MOST_NITS);
    }
    if (options->hdr_peak_nits > 0) {
        peak = (float)options->hdr_peak_nits;
    }
    if (peak > look.white_nits) {
        look.room = peak / look.white_nits - 1.0f;
    }
    look.curve = display->wine ? WSMOD_HDR_CURVE_POWER : WSMOD_HDR_CURVE_SRGB;
    return look;
}
