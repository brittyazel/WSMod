// test_hdr_look.c - host unit tests of `lighting`'s `hdr_look`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lighting/hdr_look.h"
#include "graphics/lighting/hdr_sizes.h"

#include <math.h>
#include <string.h>

/// Whether two numbers are the same but for rounding.
///
/// @param first   One.
/// @param second  The other.
/// @return True if they are.
static bool same(const float first, const float second) {
    return fabsf(first - second) < 0.001f;
}

/// Without HDR everything is 0, whatever is set. In HDR white is the system's, or the standard's where that is not
/// known, and the brightest is the monitor's, but no more than 1000 nits; 450 where that is not known, as when
/// DXVK says 1499.
static void test_automatic() {
    const WSModLightingOptions options = {};
    const WSModHdrDisplay ordinary = {.white_nits = 240.0f, .peak_nits = 400.0f};
    const WSModHdrLook none = wsmod_hdr_look(&ordinary, &options);
    CHECK(none.way == WSMOD_SHOWN_SDR && none.white_nits == 0.0f && none.room == 0.0f);

    const WSModHdrDisplay windows = {.hdr = true, .white_nits = 240.0f, .peak_nits = 480.0f};
    const WSModHdrLook there = wsmod_hdr_look(&windows, &options);
    CHECK(same(there.white_nits, 240.0f) && same(there.room, 1.0f));

    const WSModHdrDisplay wine = {.hdr = true, .wine = true, .peak_nits = 1499.0f};
    const WSModHdrLook here = wsmod_hdr_look(&wine, &options);
    CHECK(same(here.white_nits, 203.0f) && same(here.room, 450.0f / 203.0f - 1.0f));

    const WSModHdrDisplay silent = {.hdr = true};
    CHECK(same(wsmod_hdr_look(&silent, &options).room, 450.0f / 203.0f - 1.0f));
    const WSModHdrDisplay bright = {.hdr = true, .white_nits = 200.0f, .peak_nits = 1600.0f};
    CHECK(same(wsmod_hdr_look(&bright, &options).room, 4.0f));
}

/// What is set goes before what the system says; a brightest below white leaves no room, not less than none.
static void test_set() {
    const WSModHdrDisplay display = {.hdr = true, .white_nits = 240.0f, .peak_nits = 480.0f};
    const WSModLightingOptions set = {.hdr_paper_white_nits = 300, .hdr_peak_nits = 1500};
    const WSModHdrLook look = wsmod_hdr_look(&display, &set);
    CHECK(same(look.white_nits, 300.0f) && same(look.room, 4.0f));

    const WSModLightingOptions dim = {.hdr_paper_white_nits = 300, .hdr_peak_nits = 200};
    CHECK(wsmod_hdr_look(&display, &dim).room == 0.0f);
}

/// Which of the three ways, for all that DXGI and Windows can say; and whose setting it is where there is no HDR.
static void test_ways() {
    static const struct {
        bool wine;
        bool hdr;
        WSModHdrSwitch windows;
        uint32_t way;
        const char* why; ///< A part of it.
    } CASES[] = {
            {true, false, WSMOD_HDR_SWITCH_UNKNOWN, WSMOD_SHOWN_SDR, "DXVK_HDR=1"},
            {true, true, WSMOD_HDR_SWITCH_UNKNOWN, WSMOD_SHOWN_HDR10, nullptr},
            {false, false, WSMOD_HDR_SWITCH_OFF, WSMOD_SHOWN_SDR, "off in Windows"},
            {false, false, WSMOD_HDR_SWITCH_ON, WSMOD_SHOWN_SDR, "dxgi.enableHDR"},
            {false, false, WSMOD_HDR_SWITCH_UNKNOWN, WSMOD_SHOWN_SDR, "not in HDR"},
            {false, true, WSMOD_HDR_SWITCH_OFF, WSMOD_SHOWN_SDR, "off in Windows"}, // DXVK says so of any monitor
            {false, true, WSMOD_HDR_SWITCH_ON, WSMOD_SHOWN_SCRGB, nullptr},
            {false, true, WSMOD_HDR_SWITCH_UNKNOWN, WSMOD_SHOWN_HDR10, nullptr}, // an old Windows
        };
    const WSModLightingOptions options = {};
    for (size_t i = 0; i < sizeof CASES / sizeof CASES[0]; i++) {
        const WSModHdrDisplay display = {
                .wine = CASES[i].wine, .hdr = CASES[i].hdr, .windows = CASES[i].windows, .peak_nits = 450.0f,
            };
        const WSModHdrLook look = wsmod_hdr_look(&display, &options);
        CHECK(look.way == CASES[i].way);
        CHECK((look.white_nits > 0.0f) == (look.way != WSMOD_SHOWN_SDR));
        CHECK(!CASES[i].why || strstr(wsmod_hdr_why_without(&display), CASES[i].why));
    }
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_automatic();
    test_set();
    test_ways();
    return check_report();
}
