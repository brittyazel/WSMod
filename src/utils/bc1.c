// bc1.c - see bc1.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "bc1.h"

#include <string.h>

/// Makes the four colors of a block out of its two.
///
/// @param ends     The two, as 5, 6, and 5 bits.
/// @param four     Always four colors.
/// @param palette  Receives them.
static void make_palette(const uint16_t ends[2], const bool four, int32_t palette[4][3]) {
    for (size_t i = 0; i < 2; i++) {
        const int32_t red = ends[i] >> 11;
        const int32_t green = ends[i] >> 5 & 63;
        const int32_t blue = ends[i] & 31;
        palette[i][0] = red << 3 | red >> 2;
        palette[i][1] = green << 2 | green >> 4;
        palette[i][2] = blue << 3 | blue >> 2;
    }
    const bool thirds = four || ends[0] > ends[1];
    for (size_t channel = 0; channel < 3; channel++) {
        const int32_t first = palette[0][channel];
        const int32_t second = palette[1][channel];
        palette[2][channel] = thirds ? (2 * first + second) / 3 : (first + second) / 2;
        palette[3][channel] = thirds ? (first + 2 * second) / 3 : 0;
    }
}

/// Two bits a pixel say which color.
void wsmod_bc1_unpack(const uint8_t* block, const bool four, uint8_t rgb[16][3]) {
    uint16_t ends[2];
    uint32_t which;
    memcpy(ends, block, sizeof ends);
    memcpy(&which, block + sizeof ends, sizeof which);
    int32_t palette[4][3];
    make_palette(ends, four, palette);
    for (size_t i = 0; i < 16; i++) {
        for (size_t channel = 0; channel < 3; channel++) {
            rgb[i][channel] = (uint8_t)palette[which >> 2 * i & 3][channel];
        }
    }
}

/// Three bits a pixel say which of eight: the two ends, and those between them.
void wsmod_bc3_alpha(const uint8_t* block, uint8_t alpha[16]) {
    const uint32_t first = block[0];
    const uint32_t second = block[1];
    uint32_t palette[8] = {first, second, 0, 0, 0, 0, 0, 255};
    const uint32_t between = first > second ? 6 : 4; // else the last two are 0 and 255
    for (uint32_t i = 1; i <= between; i++) {
        palette[i + 1] = ((between + 1 - i) * first + i * second) / (between + 1);
    }
    uint64_t which = 0;
    memcpy(&which, block + 2, 6);
    for (size_t i = 0; i < 16; i++) {
        alpha[i] = (uint8_t)palette[which >> 3 * i & 7];
    }
}

/// Packs one block: its two colors are the two pixels furthest from each other.
///
/// @param pixels  Its 16 pixels.
/// @param block   Receives it.
static void pack_block(const uint8_t pixels[16][3], uint8_t* block) {
    size_t first = 0;
    size_t second = 0;
    int32_t furthest = 0;
    for (size_t i = 0; i < 16; i++) {
        for (size_t k = i + 1; k < 16; k++) {
            int32_t distance = 0;
            for (size_t channel = 0; channel < 3; channel++) {
                const int32_t apart = pixels[i][channel] - pixels[k][channel];
                distance += apart * apart;
            }
            if (distance > furthest) {
                furthest = distance;
                first = i;
                second = k;
            }
        }
    }
    uint16_t ends[2];
    const size_t of[2] = {first, second};
    for (size_t i = 0; i < 2; i++) {
        const uint8_t* pixel = pixels[of[i]];
        const uint32_t red = (pixel[0] * 31u + 127) / 255;
        const uint32_t green = (pixel[1] * 63u + 127) / 255;
        const uint32_t blue = (pixel[2] * 31u + 127) / 255;
        ends[i] = (uint16_t)(red << 11 | green << 5 | blue);
    }
    if (ends[0] < ends[1]) {
        // the larger first: four colors
        const uint16_t larger = ends[1];
        ends[1] = ends[0];
        ends[0] = larger;
    }
    uint32_t which = 0;
    if (ends[0] != ends[1]) {
        int32_t palette[4][3];
        make_palette(ends, true, palette);
        for (size_t i = 0; i < 16; i++) {
            uint32_t best = 0;
            int32_t least = INT32_MAX;
            for (uint32_t choice = 0; choice < 4; choice++) {
                int32_t distance = 0;
                for (size_t channel = 0; channel < 3; channel++) {
                    const int32_t apart = pixels[i][channel] - palette[choice][channel];
                    distance += apart * apart;
                }
                if (distance < least) {
                    least = distance;
                    best = choice;
                }
            }
            which |= best << 2 * i;
        }
    }
    memcpy(block, ends, sizeof ends);
    memcpy(block + sizeof ends, &which, sizeof which);
}

/// Block by block.
void wsmod_bc1_pack(const uint8_t* rgb, const size_t side, uint8_t* blocks) {
    for (size_t y = 0; y < side; y += 4) {
        for (size_t x = 0; x < side; x += 4) {
            uint8_t pixels[16][3];
            for (size_t row = 0; row < 4; row++) {
                memcpy(pixels[row * 4], rgb + ((y + row) * side + x) * 3, 4 * 3);
            }
            pack_block(pixels, blocks);
            blocks += WSMOD_BC1_BLOCK_BYTES;
        }
    }
}
