// test_clip_stats.c - host unit tests of `lighting`'s `clip_stats`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lighting/clip_stats.h"

#include <string.h>

/// Two frames of different sizes are averaged by their pixels, not by frame; the largest share and the peak are the
/// worst frame's; an empty frame is left out; and taking the line starts again from none.
static void test_clip_stats() {
    char line[320];
    WSModClipStats stats = {};
    CHECK(!wsmod_clip_stats_take(&stats, line, sizeof line) && line[0] == '\0');

    const WSModClipCounts small = {
            .pixels = 1000, .clipped = 100, .above_1_25 = 80, .above_2 = 40, .above_4 = 10, .invalid = 3,
            .negative = 5, .peak = 6.5f,
        };
    const WSModClipCounts large = {.pixels = 3000, .clipped = 100, .above_1_25 = 40, .peak = 1.5f};
    const WSModClipCounts empty = {};
    wsmod_clip_stats_add(&stats, &small);
    wsmod_clip_stats_add(&stats, &large);
    wsmod_clip_stats_add(&stats, &empty);
    CHECK(wsmod_clip_stats_take(&stats, line, sizeof line));
    CHECK(strcmp(line, "5.00% of the picture is brighter than white (at most 10.00% in one frame): 3.00% above 1.25, "
                 "1.00% above 2, 0.25% above 4; the brightest 6.50; 3 pixels not numbers, 5 below black "
                 "(2 frames counted)") == 0);

    CHECK(!wsmod_clip_stats_take(&stats, line, sizeof line));
    wsmod_clip_stats_add(&stats, &large);
    CHECK(wsmod_clip_stats_take(&stats, line, sizeof line) && strstr(line, "the brightest 1.50;") &&
        strstr(line, "at most 3.33%"));
}

/// Runs test_clip_stats.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_clip_stats();
    return check_report();
}
