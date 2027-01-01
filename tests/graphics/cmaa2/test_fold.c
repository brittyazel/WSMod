// test_fold.c - host unit tests of `cmaa2`'s `fold`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/cmaa2/fold.h"

#include <math.h>

/// What fold.hlsl makes of a color.
///
/// @param fold   How.
/// @param color  The color.
/// @return It, folded.
static float folded(const WSModFold* fold, const float color) {
    const float at = fold->slope * fold->from;
    const float bend = (1.0f - at) / fold->slope;
    const float over = fminf(color, fold->to) - fold->from;
    return color <= fold->from ? color * fold->slope : at + (1.0f - at) * over / (over + bend);
}

/// For monitors from barely brighter than white to far brighter: what is folded stays in 0 to 1 and in order, light up to
/// where it is shown as it is stays in proportion to the brightest, and what is kept goes past the brightest shown.
static void test_monitors() {
    static const float monitors[] = {1.05f, 1.5f, 2.25f, 5.0f, 20.0f};
    for (size_t i = 0; i < sizeof monitors / sizeof monitors[0]; i++) {
        const WSModFold fold = wsmod_fold_for(monitors[i]);
        CHECK(fabsf(powf(folded(&fold, 1.0f), 2.2f) * monitors[i] - 1.0f) < 0.001f); // white's share of the brightest
        CHECK(fold.from > 1.0f && fold.to > powf(monitors[i], 1.0f / 2.2f));
        float last = -1.0f;
        for (float color = 0.0f; color < fold.to; color += 0.01f) {
            const float value = folded(&fold, color);
            CHECK(value > last && value < 1.0f);
            last = value;
        }
        CHECK(folded(&fold, 100.0f) == folded(&fold, fold.to));
    }
    const WSModFold none = wsmod_fold_for(1.0f);
    CHECK(none.slope == 1.0f && none.from == 1.0f && none.to == 1.0f); // ends at white: as it is
    // 450 nits with white at 200
    const WSModFold usual = wsmod_fold_for(2.25f);
    CHECK(fabsf(usual.slope - 0.692f) < 0.001f);
    CHECK(fabsf(usual.from - 1.225f) < 0.001f);
    CHECK(fabsf(usual.to - 2.204f) < 0.01f);
}

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_monitors();
    return check_report();
}
