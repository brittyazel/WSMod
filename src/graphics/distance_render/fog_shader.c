// fog_shader.c - see fog_shader.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "fog_shader.h"

#include <stdint.h>
#include <string.h>

/// The first 8 bytes of each variant's checksum (bytes 4-11 of the bytecode), as a little-endian number.
static constexpr uint64_t CHECKSUMS[] = {
        0x8fa893943c0a6746, 0xe87d89db155e255c, 0x20c382339cbfe385, 0x93bbecc528a63e04,
        0x3272efd8f663091c, 0x8cb0bcdb4a7b9d3d, 0x90cb6fa491b48f1e, 0xfeab69a76ce5c771,
        0x95224e6c5b86b576, 0x20d71ba37b22ce46, 0xc1b9b083e7f92716, 0x288cbc676e5248cf,
        0xbb71670b2964f535, 0x921ee38a0098d624, 0x29c90cb0c38479db, 0x90c695d23cbfe45e,
        0xb62726b0aeee6f10, 0x2a1beb41d9397d34, 0xbf8636e1b35bfbc0, 0x97f7163fe495e2e7,
        0xb6fffb5edda55309, 0x2d15dbf7b454f357, 0xadc13176d894865d, 0x666aa22c3548c1f6,
        0x9569a83cdbd1ceaa, 0x602a29d684fdb529, 0x8d367c93e656da6a, 0xb060a9a5c9ce5edd,
        0x9362676c586c2f0d, 0xe95ece3abf101c83, 0x5e062513d6debd85, 0x4db1b38711ec7728,
        0x57e824ef718d874d, 0x3d25259230bdff29, 0x8822630695171aaf, 0x641ffc9c13c1393a,
        0x9524bd6f560b39ec, 0xe959945a5a61e403, 0x9aa8908236aac222, 0x48a577abfe00c7df,
    };
static constexpr size_t CHECKSUM_AT = 4;

/// Compares the start of the checksum with the known ones.
bool wsmod_is_fog_shader(const void* bytecode, const size_t size) {
    uint64_t checksum;
    if (!bytecode || size < CHECKSUM_AT + sizeof checksum) {
        return false;
    }
    memcpy(&checksum, (const uint8_t*)bytecode + CHECKSUM_AT, sizeof checksum);
    for (size_t i = 0; i < sizeof CHECKSUMS / sizeof CHECKSUMS[0]; i++) {
        if (CHECKSUMS[i] == checksum) {
            return true;
        }
    }
    return false;
}
