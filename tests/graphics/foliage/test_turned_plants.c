// test_turned_plants.c - host unit tests of `foliage`'s `turned_plants`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/foliage/turned_plants.h"

/// Runs the checks: which plants are listed, and that their angles change to any direction and back, others not;
/// and that a plant with a single angle gets a small turn, and back.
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

    // a single angle: a small turn to either side of it, and back
    const float angles[] = {0.0f, -2.705f, 3.124f};
    for (size_t i = 0; i < sizeof angles / sizeof angles[0]; i++) {
        WSModTurnRange now = {.from = angles[i], .to = angles[i]};
        CHECK(!wsmod_loosened_range(false, &now) && now.from == angles[i]);
        CHECK(wsmod_loosened_range(true, &now));
        CHECK(now.from < angles[i] - 0.174f && now.from > angles[i] - 0.175f);
        CHECK(now.to > angles[i] + 0.174f && now.to < angles[i] + 0.175f);
        CHECK(!wsmod_loosened_range(true, &now)); // once
        CHECK(wsmod_loosened_range(false, &now) && now.from == now.to);
        CHECK(now.from > angles[i] - 0.0001f && now.from < angles[i] + 0.0001f);
    }
    // what the game turns is left alone, also where the range is nearly as wide as ours
    const WSModTurnRange turned[] = {{-0.02f, 0.02f}, {0.02f, 0.0f}, {0.0f, 0.349f}, {-0.349f, 0.0f}, {3.12f, -3.12f}};
    for (size_t i = 0; i < sizeof turned / sizeof turned[0]; i++) {
        WSModTurnRange now = turned[i];
        CHECK(!wsmod_loosened_range(true, &now) && !wsmod_loosened_range(false, &now));
        CHECK(now.from == turned[i].from && now.to == turned[i].to);
    }
    return check_report();
}
