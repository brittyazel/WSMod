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

/// Which way a monitor is shown frames. Windows' own word goes before DXGI's, which may be DXVK's. And light goes out
/// as it is only on that word: DXVK takes it on any monitor, and on one without HDR it is far too bright.
///
/// @param display  The monitor.
/// @return WSMOD_SHOWN_...
static uint32_t way_for(const WSModHdrDisplay* display) {
    if (!display->hdr || display->windows == WSMOD_HDR_SWITCH_OFF) {
        return WSMOD_SHOWN_SDR;
    }
    return display->windows == WSMOD_HDR_SWITCH_ON ? WSMOD_SHOWN_SCRGB : WSMOD_SHOWN_HDR10;
}

/// A setting goes before what the system says.
WSModHdrLook wsmod_hdr_look(const WSModHdrDisplay* display, const WSModLightingOptions* options) {
    WSModHdrLook look = {.way = way_for(display)};
    if (look.way == WSMOD_SHOWN_SDR) {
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
    return look;
}

/// By who said no.
const char* wsmod_hdr_why_without(const WSModHdrDisplay* display) {
    if (display->wine) {
        return "the monitor is not in HDR, or DXVK does not allow it: DXVK_HDR=1";
    }
    switch (display->windows) {
    case WSMOD_HDR_SWITCH_OFF:
        return "HDR is off in Windows' display settings";
    case WSMOD_HDR_SWITCH_ON:
        return "it is on in Windows, but DXVK has to allow it too: dxgi.enableHDR = True in dxvk.conf";
    default:
        return "the monitor is not in HDR";
    }
}
