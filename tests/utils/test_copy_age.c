// test_copy_age.c - host unit tests of `utils/copy_age`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "utils/copy_age.h"

/// A frame as the game draws one: into the G-buffer, lit from it in two halves with it bound between them, the plants
/// drawn into it, and lit from it again. The copy is made twice.
static void test_frame() {
    WSModCopyAge age = {};
    for (unsigned frame = 0; frame < 3; frame++) {
        CHECK(!wsmod_copy_age_holds(&age)); // nothing yet, or an earlier frame's
        wsmod_copy_age_bound(&age, true);
        wsmod_copy_age_drawn(&age);
        wsmod_copy_age_drawn(&age);
        wsmod_copy_age_bound(&age, false);
        wsmod_copy_age_drawn(&age); // elsewhere
        CHECK(!wsmod_copy_age_holds(&age));
        wsmod_copy_age_made(&age);
        CHECK(wsmod_copy_age_holds(&age) && age.version == frame * 2 + 1);
        wsmod_copy_age_drawn(&age); // the lighting
        wsmod_copy_age_bound(&age, true); // bound, and nothing drawn into it
        CHECK(wsmod_copy_age_holds(&age));
        wsmod_copy_age_bound(&age, false);
        wsmod_copy_age_drawn(&age);
        CHECK(wsmod_copy_age_holds(&age) && age.version == frame * 2 + 1);
        wsmod_copy_age_bound(&age, true); // the plants
        const unsigned before = age.changes;
        wsmod_copy_age_drawn(&age);
        CHECK(!wsmod_copy_age_holds(&age) && age.changes != before);
        wsmod_copy_age_bound(&age, false);
        wsmod_copy_age_made(&age);
        CHECK(wsmod_copy_age_holds(&age) && age.version == frame * 2 + 2);
        wsmod_copy_age_frame_end(&age);
    }
}

/// A frame's end makes a copy old though no draw was seen, which is no change of the game's.
static void test_frame_end() {
    WSModCopyAge age = {};
    wsmod_copy_age_made(&age);
    const unsigned before = age.changes;
    wsmod_copy_age_frame_end(&age);
    CHECK(!wsmod_copy_age_holds(&age) && age.changes == before);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_frame();
    test_frame_end();
    return check_report();
}
