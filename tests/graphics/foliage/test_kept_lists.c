// test_kept_lists.c - host unit tests of `foliage`'s `kept_lists`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/foliage/kept_lists.h"

/// Runs the checks: roads from the start, middle, and end of the list, grass and numbers past it, and that a search
/// finds every entry (as many as the lists have, so none is out of order).
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    CHECK(wsmod_kept_road(59) && wsmod_kept_road(113) && wsmod_kept_road(1237));
    CHECK(!wsmod_kept_road(0) && !wsmod_kept_road(2) && !wsmod_kept_road(1238) &&
        !wsmod_kept_road(UINT32_MAX));
    unsigned found = 0;
    for (uint32_t id = 0; id < 2000; id++) {
        found += wsmod_kept_road(id);
    }
    CHECK(found == 47);

    CHECK(wsmod_kept_set_most(293) == 16); // Celestion's caps: they touch in the game already
    CHECK(wsmod_kept_set_most(305) == 29 && wsmod_kept_set_most(15) == 16 && wsmod_kept_set_most(542) == 16);
    CHECK(wsmod_kept_set_most(0) == WSMOD_KEPT_NO_CAP && wsmod_kept_set_most(UINT32_MAX) == WSMOD_KEPT_NO_CAP);
    // Algoroc's grass hides the ground, its flowers do so in the game; its sparse ground has no cap
    CHECK(wsmod_kept_set_most(160) == 31 && wsmod_kept_set_most(14) == 36 && wsmod_kept_set_most(60) == 16);
    CHECK(wsmod_kept_set_most(181) == WSMOD_KEPT_NO_CAP);
    found = 0;
    for (uint32_t id = 0; id < 2000; id++) {
        const uint32_t most = wsmod_kept_set_most(id);
        if (most != WSMOD_KEPT_NO_CAP) {
            found++;
        }
        CHECK(most == WSMOD_KEPT_NO_CAP || (most >= 16 && most < 112));
    }
    CHECK(found == 371);
    return check_report();
}
