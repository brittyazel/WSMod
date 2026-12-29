// test_fxaa_shaders.c - host unit tests of `cmaa2`'s `fxaa_shaders`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/cmaa2/fxaa_shaders.h"

#include <string.h>

/// The first, sixth (its highest level), and last of the game's are found by their checksums (bytes 4 to 19); one that
/// shows FXAA's edges, another shader, and too few bytes are not.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    static const char* const SMOOTHING[] = {
            "\x56\x96\xc4\x18\xcb\x19\x74\x42\x19\xf2\x78\xf5\x73\xb5\x8d\x34",
            "\x1a\x55\xb4\x14\x28\x4a\x59\x81\xa5\x4d\x7b\xe3\xc0\xbf\x84\x18",
            "\x2b\x10\x2a\x38\xa2\x28\xbc\x66\x1b\xc1\x68\xbe\xb0\xf0\x9f\xa4",
        };
    unsigned char code[32] = {'D', 'X', 'B', 'C'};
    CHECK(!wsmod_cmaa2_is_fxaa(code, sizeof code) && !wsmod_cmaa2_is_fxaa(nullptr, sizeof code));
    for (size_t i = 0; i < sizeof SMOOTHING / sizeof SMOOTHING[0]; i++) {
        memcpy(code + 4, SMOOTHING[i], 16);
        CHECK(wsmod_cmaa2_is_fxaa(code, sizeof code));
        CHECK(!wsmod_cmaa2_is_fxaa(code, 19));
    }
    memcpy(code + 4, "\xdc\x67\x33\xee\x9b\x35\xb6\x9f\xe0\x54\x25\xbf\xb0\x0a\xc1\x3a", 16);
    CHECK(!wsmod_cmaa2_is_fxaa(code, sizeof code));
    return check_report();
}
