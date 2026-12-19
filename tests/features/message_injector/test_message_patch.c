// test_message_patch.c - host unit tests of `message_injector`'s `message_patch`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "features/message_injector/message_patch.h"
#include <stdint.h>

/// Parsing edits, whole-byte and size limits, and applying them without writing out of range.
static void test_message_patch() {
    WSModMessagePatch patch;
    char err[160];
    uint8_t buffer[64] = {};
    CHECK(wsmod_message_patch_parse("", &patch, err, sizeof err) && patch.count == 0);
    CHECK(wsmod_message_patch_parse("  ", &patch, err, sizeof err) && patch.count == 0);
    CHECK(wsmod_message_patch_parse("0x10=2a000000, 0x20=01", &patch, err, sizeof err));
    CHECK(patch.count == 2 && patch.edits[0].offset == 0x10 && patch.edits[0].length == 4);
    CHECK(patch.edits[0].bytes[0] == 0x2a && patch.edits[1].offset == 0x20 && patch.edits[1].bytes[0] == 1);
    CHECK(wsmod_message_patch_apply(&patch, buffer, sizeof buffer));
    CHECK(buffer[0x10] == 0x2a && buffer[0x11] == 0 && buffer[0x20] == 1);
    CHECK(wsmod_message_patch_parse("8=Ff", &patch, err, sizeof err) && patch.edits[0].offset == 8 &&
        patch.edits[0].bytes[0] == 0xff);
    // mistakes are refused with a message
    CHECK(!wsmod_message_patch_parse("0x10", &patch, err, sizeof err) && err[0]);
    CHECK(!wsmod_message_patch_parse("0x10=", &patch, err, sizeof err));
    CHECK(!wsmod_message_patch_parse("0x10=abc", &patch, err, sizeof err)); // half a byte
    CHECK(!wsmod_message_patch_parse("0x10=zz", &patch, err, sizeof err));
    CHECK(!wsmod_message_patch_parse("=01", &patch, err, sizeof err));
    CHECK(!wsmod_message_patch_parse("-1=01", &patch, err, sizeof err));
    CHECK(!wsmod_message_patch_parse("0x10000=01", &patch, err, sizeof err));
    CHECK(!wsmod_message_patch_parse("1=01,,2=02", &patch, err, sizeof err));
    CHECK(!wsmod_message_patch_parse("1=0102030405060708090a0b0c0d0e0f1011", &patch, err, sizeof err)); // 17 bytes
    CHECK(!wsmod_message_patch_parse("1=01,2=01,3=01,4=01,5=01,6=01,7=01,8=01,9=01,10=01,11=01,12=01,13=01,14=01,"
        "15=01,16=01,17=01", &patch, err, sizeof err)); // 17 edits
    // an edit past the end changes nothing, not even the edits before it
    uint8_t small[8] = {};
    CHECK(wsmod_message_patch_parse("0=01, 6=0203040506", &patch, err, sizeof err));
    CHECK(!wsmod_message_patch_apply(&patch, small, sizeof small) && small[0] == 0);
    CHECK(wsmod_message_patch_parse("6=0203", &patch, err, sizeof err) &&
        wsmod_message_patch_apply(&patch, small, sizeof small) && small[7] == 3);
}

/// Runs test_message_patch.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_message_patch();
    return check_report();
}
