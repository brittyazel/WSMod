// test_road_textures.c - host unit tests of `foliage`'s `road_textures`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/foliage/road_textures.h"

/// Runs the checks: roads from the start, middle and end of the list, grass and numbers past it, and that a search
/// finds every entry (as many as the list has, so none is out of order).
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    CHECK(wsmod_road_texture(59) && wsmod_road_texture(113) && wsmod_road_texture(1237));
    CHECK(!wsmod_road_texture(0) && !wsmod_road_texture(2) && !wsmod_road_texture(1238) &&
        !wsmod_road_texture(UINT32_MAX));
    unsigned found = 0;
    for (uint32_t id = 0; id < 2000; id++) {
        found += wsmod_road_texture(id);
    }
    CHECK(found == 47);
    return check_report();
}
