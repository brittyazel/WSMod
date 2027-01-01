// test_picture_size.c - host unit test of `game/picture_size`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/game/picture_size.h"

/// The screen's at each scale the game offers, on common screens and one whose size does not come out even; and
/// neither a character's picture nor one of another shape.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    static const uint32_t SCREENS[][2] = {
            {3440, 1440}, {1920, 1080}, {1366, 768}, {1280, 1024}, {5120, 1440}, {1701, 953},
        };
    static const float SCALES[] = {1.0f, 0.75f, 0.5f};
    for (size_t i = 0; i < sizeof SCREENS / sizeof SCREENS[0]; i++) {
        const uint32_t width = SCREENS[i][0];
        const uint32_t height = SCREENS[i][1];
        for (size_t k = 0; k < sizeof SCALES / sizeof SCALES[0]; k++) {
            const float across = (float)width * SCALES[k];
            const float down = (float)height * SCALES[k];
            CHECK(wsmod_picture_is_screens((uint32_t)across, (uint32_t)down, width, height));
            CHECK(wsmod_picture_is_screens((uint32_t)(across + 0.5f), (uint32_t)(down + 0.5f), width, height));
        }
        CHECK(!wsmod_picture_is_screens(64, 64, width, height) && !wsmod_picture_is_screens(52, 52, width, height));
        CHECK(!wsmod_picture_is_screens(1024, 1024, width, height));
        CHECK(!wsmod_picture_is_screens(width, height / 2, width, height));
        CHECK(!wsmod_picture_is_screens(0, 0, width, height));
    }
    CHECK(!wsmod_picture_is_screens(1920, 1080, 0, 0)); // before the first frame was shown
    return check_report();
}
