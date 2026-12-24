// fog_patch.c - changing FogPS's code (see fog_patch.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "fog_patch.h"

#include "../../utils/dxbc.h"

#include <stdlib.h>
#include <string.h>

/// The first 8 bytes of each variant's checksum (bytes 4-11 of the bytecode), as a little-endian number.
static const uint64_t CHECKSUMS[WSMOD_FOG_VARIANTS] = {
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

// a DXBC container, in bytes
static constexpr size_t SIZE_AT = 24;
static constexpr size_t CHUNK_COUNT_AT = 28;

// shader model 4 code, in 32-bit words: an instruction's first has its opcode and its length; a register is two words
static constexpr uint32_t OPCODE_MASK = 0x7ff;
static constexpr uint32_t OP_DP3 = 0x10;
static constexpr uint32_t OP_CUSTOM_DATA = 0x35;
static constexpr uint32_t OP_DCL_TEMPS = 0x68;
static constexpr size_t FIRST_INSTRUCTION = 2;
static constexpr uint32_t TEMP_XYZ = 0x00100246; ///< A temporary's x, y and z, read.
static constexpr uint32_t TEMP_WRITTEN = 0x00100002; ///< A temporary, written; the channels are bits 4-7.
static constexpr uint32_t TEMP_CHANNEL = 0x0010000a; ///< One channel of a temporary, read; which one is bits 4-5.
static constexpr uint32_t TEMP_X_WRITTEN = 0x00100012;

/// What is put in after the way's length squared.
static constexpr size_t ADDED_WORDS = 25;
static constexpr size_t ADDED_BYTES = ADDED_WORDS * sizeof(uint32_t);

/// Reads a 32-bit number.
///
/// @param at  Where.
/// @return It.
static uint32_t word(const uint8_t* at) {
    uint32_t value;
    memcpy(&value, at, sizeof value);
    return value;
}

/// Writes one.
///
/// @param at     Where.
/// @param value  It.
static void put(uint8_t* at, const uint32_t value) {
    memcpy(at, &value, sizeof value);
}

/// Compares the start of the checksum with the known ones.
int wsmod_fog_variant(const void* bytecode, const size_t size) {
    if (!bytecode || size < WSMOD_DXBC_HEADER_SIZE) {
        return -1;
    }
    uint64_t checksum;
    memcpy(&checksum, (const uint8_t*)bytecode + CHECKSUM_AT, sizeof checksum);
    for (int i = 0; i < WSMOD_FOG_VARIANTS; i++) {
        if (CHECKSUMS[i] == checksum) {
            return i;
        }
    }
    return -1;
}

/// Finds, in the code, how many temporaries there are and the first dp3, which has to be of a temporary with itself
/// into one channel: the length squared of the way to the pixel (at a depth of 1).
///
/// @param code   The code.
/// @param words  Its length, in words.
/// @param temps  Receives where the number of temporaries is.
/// @param dp3    Receives where the dp3 is.
/// @return False if either is not there or not so.
static bool find(const uint8_t* code, const size_t words, size_t* temps, size_t* dp3) {
    *temps = 0;
    size_t at = FIRST_INSTRUCTION;
    while (at < words) {
        const uint32_t first = word(code + at * 4);
        const uint32_t opcode = first & OPCODE_MASK;
        if (opcode == OP_CUSTOM_DATA && at + 1 >= words) {
            return false;
        }
        const size_t length = opcode == OP_CUSTOM_DATA ? word(code + (at + 1) * 4) : first >> 24 & 0x7f;
        if (length == 0 || length > words - at) {
            return false;
        }
        if (opcode == OP_DCL_TEMPS && length == 2) {
            *temps = at + 1;
        }
        if (opcode == OP_DP3) {
            *dp3 = at;
            const uint8_t* i = code + at * 4;
            const uint32_t channels = word(i + 4) >> 4 & 0xf;
            return *temps != 0 && length == 7 && (word(i + 4) & ~0xf0u) == TEMP_WRITTEN && channels != 0 &&
                (channels & (channels - 1)) == 0 && word(i + 12) == TEMP_XYZ && word(i + 20) == TEMP_XYZ &&
                word(i + 16) == word(i + 24);
        }
        at += length;
    }
    return false;
}

/// Copies the container with room after the dp3, moves the chunks behind it, and puts in: the way's part along up
/// (cb1[3]) into a new temporary, its square off the length squared, and no less than 0, which rounding could make it.
void* wsmod_fog_patch(const void* bytecode, const size_t size, size_t* out_size) {
    WSModDxbcChunk code;
    size_t temps = 0;
    size_t dp3 = 0;
    if (!wsmod_dxbc_valid(bytecode, size) || !wsmod_dxbc_find(bytecode, size, "SHDR", &code) ||
        !find(code.data, code.size / 4, &temps, &dp3)) {
        return nullptr;
    }
    const uint8_t* from = bytecode;
    const size_t total = word(from + SIZE_AT);
    uint8_t* to = malloc(total + ADDED_BYTES);
    if (!to) {
        return nullptr;
    }
    const size_t code_at = (size_t)(code.data - from);
    const size_t added_at = code_at + (dp3 + 7) * 4;
    memcpy(to, from, added_at);
    memcpy(to + added_at + ADDED_BYTES, from + added_at, total - added_at);

    const uint32_t up_part = word(code.data + temps * 4); // the new temporary: one past the last
    const uint32_t way = word(code.data + (dp3 + 4) * 4);
    const uint32_t length_written = word(code.data + (dp3 + 1) * 4);
    const uint32_t length_register = word(code.data + (dp3 + 2) * 4);
    uint32_t channel = 0;
    while ((length_written >> 4 & 1u << channel) == 0) {
        channel++;
    }
    const uint32_t length_read = TEMP_CHANNEL | channel << 4;
    const uint32_t added[ADDED_WORDS] = {
            0x08000010, TEMP_X_WRITTEN, up_part, TEMP_XYZ, way, 0x00208246, 1, 3, // dp3 up.x, way, cb1[3]
            0x0a000032, length_written, length_register, TEMP_CHANNEL | 0x80000000, 0x41, up_part, TEMP_CHANNEL,
            up_part, length_read, length_register, // mad length, -up.x, up.x, length
            0x07000034, length_written, length_register, length_read, length_register, 0x00004001, 0, // max length, 0
        };
    static_assert(sizeof added == ADDED_BYTES);
    memcpy(to + added_at, added, sizeof added);

    put(to + code_at + temps * 4, up_part + 1);
    put(to + code_at + 4, word(to + code_at + 4) + (uint32_t)ADDED_WORDS); // the code's length, in words
    put(to + code_at - 4, word(to + code_at - 4) + (uint32_t)ADDED_BYTES); // the chunk's, in bytes
    put(to + SIZE_AT, (uint32_t)(total + ADDED_BYTES));
    const uint32_t chunks = word(from + CHUNK_COUNT_AT);
    for (uint32_t i = 0; i < chunks; i++) {
        uint8_t* offset = to + WSMOD_DXBC_HEADER_SIZE + (size_t)i * 4;
        if (word(offset) > code_at) {
            put(offset, word(offset) + (uint32_t)ADDED_BYTES);
        }
    }
    *out_size = total + ADDED_BYTES;
    wsmod_dxbc_seal(to, *out_size);
    return to;
}
