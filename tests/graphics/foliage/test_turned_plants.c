// test_turned_plants.c - host unit tests of `foliage`'s `turned_plants`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/foliage/turned_plants.h"

/// Runs the checks: which plants are listed, and that their angles change to any direction and back, others not.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    WSModTurnRange game = {};
    CHECK(wsmod_turned_plant(349, 0, &game) && game.from == 0.0f && game.to == 0.0f);
    CHECK(wsmod_turned_plant(361, 0, &game) && game.from == -2.705f && game.to == -2.705f);
    CHECK(!wsmod_turned_plant(361, 1, &game)); // the pod between the two curls
    CHECK(!wsmod_turned_plant(362, 3, &game)); // faces any direction already
    CHECK(!wsmod_turned_plant(349, 5, &game) && !wsmod_turned_plant(350, 0, &game));
    unsigned found = 0;
    for (uint32_t set_id = 0; set_id < 1000; set_id++) {
        for (size_t plant = 0; plant < 6; plant++) {
            if (!wsmod_turned_plant(set_id, plant, &game)) {
                continue;
            }
            found++;
            WSModTurnRange now = game;
            CHECK(!wsmod_turned_range(game, false, &now)); // has the game's already
            CHECK(wsmod_turned_range(game, true, &now) && now.from == 0.0f && now.to > 6.28f && now.to < 6.29f);
            CHECK(!wsmod_turned_range(game, true, &now));
            CHECK(wsmod_turned_range(game, false, &now) && now.from == game.from && now.to == game.to);
        }
    }
    CHECK(found == 17);

    // not the angles listed: another plant, left alone
    WSModTurnRange unknown = {.from = 0.0f, .to = 1.0f};
    CHECK(!wsmod_turned_range(game, true, &unknown) && !wsmod_turned_range(game, false, &unknown));
    CHECK(unknown.from == 0.0f && unknown.to == 1.0f);
    return check_report();
}
