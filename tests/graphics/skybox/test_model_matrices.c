// test_model_matrices.c - how many models can have a matrix of ours (src/graphics/skybox/model_matrices.c); what they
// get is in test_sky_orbits.c
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../support/check.h"

#include "../../../src/graphics/skybox/model_matrices.h"
#include "../../../src/platform/game/image.h"
#include "../../../src/platform/hook.h"
#include "../../../src/platform/log.h"

#include <stdint.h>

static int g_logged;

/// Counts the lines.
void wsmod_log([[maybe_unused]] const char* format, ...) {
    g_logged++;
}

/// Not asked for here.
bool wsmod_game_image_matches_pattern([[maybe_unused]] uint32_t rva, [[maybe_unused]] const char* pattern) {
    return false;
}

/// Not asked for here.
bool wsmod_hook_install([[maybe_unused]] uint32_t rva, [[maybe_unused]] void* detour,
                        [[maybe_unused]] void** original) {
    return false;
}

int main() {
    // four skies with 8 each, and one too many, which the log says once
    for (uint64_t model = 1; model <= 32; model++) {
        CHECK(wsmod_model_matrix(model));
    }
    CHECK(g_logged == 0 && !wsmod_model_matrix(33) && !wsmod_model_matrix(34) && g_logged == 1);
    CHECK(wsmod_model_matrix(7));
    // those that were not given one lately make room
    for (int frame = 0; frame < 3; frame++) {
        CHECK(wsmod_model_matrix(7));
        wsmod_model_matrices_age();
    }
    CHECK(wsmod_model_matrix(33));
    return check_report();
}
