// test_dxbc.c - host unit tests of `dxbc`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/terrain_fine_detail/land_fixture.h"
#include "utils/dxbc.h"

#include <stdint.h>
#include <string.h>

/// The checksum of fxc's output is the one fxc wrote (one fixture's data ends past 56 bytes into its last block, the
/// other's before it, so both of the padding's cases run); sealing a changed copy writes a new one that matches again.
static void test_checksum() {
    uint8_t sum[16];
    wsmod_dxbc_checksum(LAND_FIXTURE, sizeof LAND_FIXTURE, sum);
    CHECK(memcmp(sum, LAND_FIXTURE + 4, 16) == 0);
    wsmod_dxbc_checksum(OTHER_FIXTURE, sizeof OTHER_FIXTURE, sum);
    CHECK(memcmp(sum, OTHER_FIXTURE + 4, 16) == 0);
    CHECK((sizeof LAND_FIXTURE - 20) % 64 != (sizeof OTHER_FIXTURE - 20) % 64);

    uint8_t copy[sizeof LAND_FIXTURE];
    memcpy(copy, LAND_FIXTURE, sizeof copy);
    copy[sizeof copy - 1] ^= 1;
    wsmod_dxbc_checksum(copy, sizeof copy, sum);
    CHECK(memcmp(sum, LAND_FIXTURE + 4, 16) != 0);
    wsmod_dxbc_seal(copy, sizeof copy);
    CHECK(memcmp(copy + 4, sum, 16) == 0);
}

/// A whole container is valid and its chunks are found; one cut short, with a chunk past its end or without the magic
/// is not.
static void test_framing() {
    CHECK(wsmod_dxbc_valid(LAND_FIXTURE, sizeof LAND_FIXTURE));
    WSModDxbcChunk chunk;
    CHECK(wsmod_dxbc_find(LAND_FIXTURE, sizeof LAND_FIXTURE, "SHDR", &chunk) && chunk.size % 4 == 0 &&
        chunk.data > LAND_FIXTURE && chunk.data + chunk.size <= LAND_FIXTURE + sizeof LAND_FIXTURE);
    CHECK(!wsmod_dxbc_find(LAND_FIXTURE, sizeof LAND_FIXTURE, "SHEX", &chunk));

    CHECK(!wsmod_dxbc_valid(LAND_FIXTURE, sizeof LAND_FIXTURE - 4));
    CHECK(!wsmod_dxbc_valid(nullptr, 0));
    uint8_t copy[sizeof LAND_FIXTURE];
    memcpy(copy, LAND_FIXTURE, sizeof copy);
    copy[0] = 'X';
    CHECK(!wsmod_dxbc_valid(copy, sizeof copy));
    memcpy(copy, LAND_FIXTURE, sizeof copy);
    const uint32_t past_the_end = sizeof copy;
    memcpy(copy + WSMOD_DXBC_HEADER_SIZE, &past_the_end, 4); // the first chunk's offset
    CHECK(!wsmod_dxbc_valid(copy, sizeof copy));
}

/// Runs test_checksum and test_framing.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_checksum();
    test_framing();
    return check_report();
}
