// test_shade.c - host unit tests of `d3d11/shade`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/d3d11/shade.h"

/// What was asked for only while both parts have been ready lately, and 1 as soon as one has not.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    CHECK(wsmod_shade_times(1000) == 1.0f);
    wsmod_shade_ask(1.3f);
    CHECK(wsmod_shade_times(1000) == 1.0f);
    wsmod_shade_ready(WSMOD_SHADE_SHADOWS, 1000);
    CHECK(wsmod_shade_times(1000) == 1.0f);
    wsmod_shade_ready(WSMOD_SHADE_OCCLUSION, 1010);
    CHECK(wsmod_shade_times(1010) == 1.3f && wsmod_shade_times(1200) == 1.3f);
    CHECK(wsmod_shade_times(1255) == 1.0f); // the shadows are off
    wsmod_shade_ready(WSMOD_SHADE_SHADOWS, 1255);
    CHECK(wsmod_shade_times(1256) == 1.3f && wsmod_shade_times(1261) == 1.0f); // ssao is
    wsmod_shade_ready(WSMOD_SHADE_OCCLUSION, 1261);
    CHECK(wsmod_shade_times(1262) == 1.3f);
    wsmod_shade_ask(1.0f);
    CHECK(wsmod_shade_times(1262) == 1.0f);
    return check_report();
}
