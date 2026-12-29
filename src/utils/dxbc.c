// dxbc.c - DXBC container framing and checksum (see dxbc.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "dxbc.h"

#include <string.h>

/// Reads a little-endian 32-bit value.
///
/// @param bytes  The first of its four bytes.
/// @return The value.
static uint32_t read32(const uint8_t* bytes) {
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

/// Checks the magic, that the size field is within `size`, and the chunk table fits, and that each chunk's 8-byte
/// header and its data end inside the size field's length.
bool wsmod_dxbc_valid(const void* bytecode, const size_t size) {
    const uint8_t* bytes = bytecode;
    if (!bytes || size < WSMOD_DXBC_HEADER_SIZE || memcmp(bytes, "DXBC", 4) != 0) {
        return false;
    }
    const uint32_t total = read32(bytes + 24);
    const uint32_t count = read32(bytes + 28);
    if (total < WSMOD_DXBC_HEADER_SIZE || total > size || count > (total - WSMOD_DXBC_HEADER_SIZE) / 4) {
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t offset = read32(bytes + WSMOD_DXBC_HEADER_SIZE + 4 * i);
        if (offset > total - 8 || read32(bytes + offset + 4) > total - 8 - offset) {
            return false;
        }
    }
    return true;
}

/// Walks the chunk table and compares each chunk's four-letter name.
bool wsmod_dxbc_find(const void* bytecode, const size_t size, const char name[4], WSModDxbcChunk* out) {
    const uint8_t* bytes = bytecode;
    (void)size; // the table was checked against it by wsmod_dxbc_valid
    const uint32_t count = read32(bytes + 28);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t offset = read32(bytes + WSMOD_DXBC_HEADER_SIZE + 4 * i);
        if (memcmp(bytes + offset, name, 4) == 0) {
            out->data = bytes + offset + 8;
            out->size = read32(bytes + offset + 4);
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------------------
// MD5's block function (RFC 1321)

/// Rotates `x` left by `bits` bits.
///
/// @param x     The value.
/// @param bits  How many bits, 1 to 31.
/// @return The rotated value.
static uint32_t rotate_left(const uint32_t x, const int bits) {
    return x << bits | x >> (32 - bits);
}

/// Mixes one 64-byte block (sixteen little-endian words) into the state.
///
/// @param state  MD5's four state words; updated.
/// @param words  The block's sixteen words.
static void md5_block(uint32_t state[4], const uint32_t words[16]) {
    static constexpr uint32_t SINES[64] = {
            0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
            0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
            0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
            0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
            0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
            0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
            0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
            0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391,
        };
    static constexpr int TURNS[64] = {
            7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
            5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
            4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
            6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21,
        };
    // the names that the description of MD5 gives them (RFC 1321)
    uint32_t a = state[0];
    uint32_t b = state[1];
    uint32_t c = state[2];
    uint32_t d = state[3];
    for (int i = 0; i < 64; i++) {
        uint32_t mixed;
        int word;
        if (i < 16) {
            mixed = (b & c) | (~b & d);
            word = i;
        }
        else if (i < 32) {
            mixed = (d & b) | (~d & c);
            word = (5 * i + 1) % 16;
        }
        else if (i < 48) {
            mixed = b ^ c ^ d;
            word = (3 * i + 5) % 16;
        }
        else {
            mixed = c ^ (b | ~d);
            word = (7 * i) % 16;
        }
        const uint32_t next = b + rotate_left(a + mixed + SINES[i] + words[word], TURNS[i]);
        a = d;
        d = c;
        c = b;
        b = next;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
}

/// Mixes a 64-byte block given as bytes, read as sixteen little-endian words.
///
/// @param state  MD5's four state words; updated.
/// @param block  The block's 64 bytes.
static void md5_bytes(uint32_t state[4], const uint8_t block[64]) {
    uint32_t words[16];
    for (int i = 0; i < 16; i++) {
        words[i] = read32(block + 4 * i);
    }
    md5_block(state, words);
}

// DXBC's variant: the whole 64-byte blocks of the data as MD5 has them, then a last block (or two) that puts the
// length in bits at the start instead of the end, 0x80 after the data, and (bits >> 2) | 1 in the last word.
void wsmod_dxbc_checksum(const void* bytecode, const size_t size, uint8_t out[16]) {
    const uint8_t* data = (const uint8_t*)bytecode + 20;
    const size_t length = size - 20;
    const uint32_t bits = (uint32_t)(length * 8);
    const uint32_t tail_word = bits >> 2 | 1;
    uint32_t state[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};

    const size_t whole = length & ~(size_t)63;
    for (size_t i = 0; i < whole; i += 64) {
        md5_bytes(state, data + i);
    }
    const size_t rest = length - whole;
    uint8_t block[64] = {};
    if (rest >= 56) {
        // the data and the 0x80 fill this block; the lengths get one of their own
        memcpy(block, data + whole, rest);
        block[rest] = 0x80;
        md5_bytes(state, block);
        uint32_t last[16] = {};
        last[0] = bits;
        last[15] = tail_word;
        md5_block(state, last);
    }
    else {
        // the length in the first word, then the data and the 0x80, and the other length in the last word
        memcpy(block + 4, data + whole, rest);
        block[4 + rest] = 0x80;
        uint32_t words[16];
        for (int i = 0; i < 16; i++) {
            words[i] = read32(block + 4 * i);
        }
        words[0] = bits;
        words[15] = tail_word;
        md5_block(state, words);
    }
    for (int i = 0; i < 4; i++) {
        out[4 * i] = (uint8_t)state[i];
        out[4 * i + 1] = (uint8_t)(state[i] >> 8);
        out[4 * i + 2] = (uint8_t)(state[i] >> 16);
        out[4 * i + 3] = (uint8_t)(state[i] >> 24);
    }
}

/// Computes the checksum with wsmod_dxbc_checksum and copies it over bytes 4 to 19.
void wsmod_dxbc_seal(void* bytecode, const size_t size) {
    uint8_t checksum[16];
    wsmod_dxbc_checksum(bytecode, size, checksum);
    memcpy((uint8_t*)bytecode + 4, checksum, sizeof checksum);
}

/// Bytes 4 to 19 of the container.
int wsmod_dxbc_which(const void* bytecode, const size_t size, const uint8_t known[][WSMOD_DXBC_CHECKSUM_SIZE],
                     const size_t count) {
    static constexpr size_t CHECKSUM_AT = 4;
    if (!bytecode || size < CHECKSUM_AT + WSMOD_DXBC_CHECKSUM_SIZE) {
        return -1;
    }
    for (size_t i = 0; i < count; i++) {
        if (memcmp((const uint8_t*)bytecode + CHECKSUM_AT, known[i], WSMOD_DXBC_CHECKSUM_SIZE) == 0) {
            return (int)i;
        }
    }
    return -1;
}
