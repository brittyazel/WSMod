// test_blob_shadow.c - host unit tests of `shadows`' `blob_shadow`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/shadows/blob_shadow.h"
#include <stddef.h>

/// The hash is FNV-1a over the rows, whatever their pitch; only a 128x128 texture whose pixels hash to the blob's is
/// taken for it. (The game's own texture is checked against the hash outside the tests: it is not ours to keep in the
/// repository.)
static void test_blob_shadow() {
    CHECK(wsmod_blob_shadow_hash("a", 1, 1, 1) == 0xe40c292cu); // the reference value of FNV-1a 32
    CHECK(wsmod_blob_shadow_hash("", 0, 0, 0) == 0x811c9dc5u);
    static unsigned char tight[128 * 512];
    static unsigned char padded[128 * 600];
    for (size_t y = 0; y < 128; y++) {
        for (size_t x = 0; x < 512; x++) {
            tight[y * 512 + x] = (unsigned char)(x * 7 + y * 13);
            padded[y * 600 + x] = (unsigned char)(x * 7 + y * 13);
        }
        padded[y * 600 + 512] = 0xaa; // padding is not hashed
    }
    CHECK(wsmod_blob_shadow_hash(tight, 512, 128, 512) == wsmod_blob_shadow_hash(padded, 512, 128, 600));
    CHECK(!wsmod_blob_shadow_is(128, 128, tight, 512)); // other pixels
    CHECK(!wsmod_blob_shadow_is(128, 128, tight, 256)); // a pitch shorter than a row
    CHECK(!wsmod_blob_shadow_is(64, 128, tight, 512));
    CHECK(!wsmod_blob_shadow_is(128, 128, nullptr, 512));
}

/// Runs test_blob_shadow.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_blob_shadow();
    return check_report();
}
