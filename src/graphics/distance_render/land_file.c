// land_file.c - see land_file.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "land_file.h"

#include "../../utils/bc1.h"

#include <string.h>

// The file: "area", backward, a number, then parts of a name, a size, and that many bytes. The first has the cells.
static constexpr size_t CELLS_AT = 16;
static constexpr char FILE_NAME[] = "aera";
static constexpr char CELLS_NAME[] = "KNHC";
static_assert(sizeof FILE_NAME == 5 && sizeof CELLS_NAME == 5);

/// How large each part of a cell's record is that comes before or is one of those used, by its flag; 0: not known.
static constexpr size_t PART_BYTES[] = {
        722, 16, 8450, 8450, 0, 0, 64, 16, 0, 0, 0, 578, 0, 4624, 2312, 8450, 4096, 2312, 2312, 2312, 2312, 1, 16,
    };
static constexpr size_t PARTS = sizeof PART_BYTES / sizeof PART_BYTES[0];
static constexpr size_t HEIGHTS_PART = 0; ///< 19 x 19 heights of 16 bits, one row and column more on each side.
static constexpr size_t LAYERS_PART = 1;
static constexpr size_t TINT_PART = 13; ///< 68 x 68 pixels, BC3; the last four are the next cell's.
static constexpr size_t SHARES_PART = 17; ///< The same, BC1.
/// A byte whose lowest bit says whether the sea is over the cell; without it it is. FUN_14037cb70 puts it at the
/// square's + 0x460.
static constexpr size_t SEA_PART = 21;
static constexpr size_t WAVES_PART = 22; ///< The numbers of its four kinds of wave.
/// How much there is of the first three kinds, as SHARES_PART; the rest is the fourth.
static constexpr size_t WAVE_SHARES_PART = 19;

static constexpr size_t HEIGHTS_ACROSS = 19;
static constexpr size_t CELL_HEIGHTS = WSMOD_LAND_HEIGHTS / WSMOD_LAND_CELLS;
static constexpr size_t CELL_PIXELS = WSMOD_LAND_PIXELS / WSMOD_LAND_CELLS;
static constexpr size_t BLOCKS_ACROSS = 17;
/// No texture has a number this high: what is read there is something else.
static constexpr uint32_t MOST_LAYERS = 1 << 16;

/// Copies a cell's heights without the rim.
///
/// @param part  The heights.
/// @param cell  Which cell.
/// @param out   Receives them.
static void read_heights(const uint8_t* part, const size_t cell, WSModLandGround* out) {
    const size_t top = cell / WSMOD_LAND_CELLS * CELL_HEIGHTS;
    const size_t left = cell % WSMOD_LAND_CELLS * CELL_HEIGHTS;
    for (size_t y = 0; y < CELL_HEIGHTS; y++) {
        for (size_t x = 0; x < CELL_HEIGHTS; x++) {
            uint16_t height; // in 1/8 m, the highest bit is something else
            memcpy(&height, part + ((y + 1) * HEIGHTS_ACROSS + x + 1) * sizeof height, sizeof height);
            out->heights[top + y][left + x] = (uint16_t)((height & 0x7fff) << 1);
        }
    }
}

/// Unpacks a cell's picture at half its size.
///
/// @param blocks  Its blocks.
/// @param stride  How far one block's colors are from the next's: 8 for BC1, 16 for BC3.
/// @param cell    Which cell.
/// @param out     Receives it.
static void read_picture(const uint8_t* blocks, const size_t stride, const size_t cell,
                         uint8_t out[WSMOD_LAND_PIXELS][WSMOD_LAND_PIXELS][3]) {
    const bool four = stride != WSMOD_BC1_BLOCK_BYTES;
    const size_t top = cell / WSMOD_LAND_CELLS * CELL_PIXELS;
    const size_t left = cell % WSMOD_LAND_CELLS * CELL_PIXELS;
    for (size_t y = 0; y < CELL_PIXELS / 2; y++) {
        for (size_t x = 0; x < CELL_PIXELS / 2; x++) {
            uint8_t rgb[16][3];
            wsmod_bc1_unpack(blocks + (y * BLOCKS_ACROSS + x) * stride, four, rgb);
            for (size_t i = 0; i < 4; i++) {
                // each 2 x 2 of the block's 4 x 4 become one
                const size_t corner = i / 2 * 8 + i % 2 * 2;
                uint8_t* pixel = out[top + y * 2 + i / 2][left + x * 2 + i % 2];
                for (size_t channel = 0; channel < 3; channel++) {
                    const int upper = rgb[corner][channel] + rgb[corner + 1][channel];
                    const int lower = rgb[corner + 4][channel] + rgb[corner + 5][channel];
                    pixel[channel] = (uint8_t)((upper + lower + 2) / 4);
                }
            }
        }
    }
}

/// Reads the waves of a cell of the sea. How much of each kind there is changes slowly from place to place: a quarter
/// of the blocks is enough for the whole cell's.
///
/// @param kinds   The numbers of the kinds.
/// @param blocks  How much there is of the first three.
/// @param out     Receives them.
static void read_waves(const uint8_t* kinds, const uint8_t* blocks, WSModCellWaves* out) {
    memcpy(out->kinds, kinds, sizeof out->kinds);
    uint32_t sums[3] = {};
    uint32_t pixels = 0;
    for (size_t y = 0; y < BLOCKS_ACROSS; y += 2) {
        for (size_t x = 0; x < BLOCKS_ACROSS; x += 2) {
            uint8_t rgb[16][3];
            wsmod_bc1_unpack(blocks + (y * BLOCKS_ACROSS + x) * WSMOD_BC1_BLOCK_BYTES, false, rgb);
            for (size_t i = 0; i < 16; i++) {
                for (size_t channel = 0; channel < 3; channel++) {
                    sums[channel] += rgb[i][channel];
                }
            }
            pixels += 16;
        }
    }
    uint32_t left = 255;
    for (size_t channel = 0; channel < 3; channel++) {
        out->shares[channel] = (uint8_t)((sums[channel] + pixels / 2) / pixels);
        left -= out->shares[channel] < left ? out->shares[channel] : left;
    }
    out->shares[3] = (uint8_t)left;
}

/// Reads a cell's record.
///
/// @param record  It, from its flags on.
/// @param size    Its size in bytes.
/// @param cell    Which cell.
/// @param out     Receives its ground.
static void read_cell(const uint8_t* record, const size_t size, const size_t cell, WSModLandGround* out) {
    uint32_t flags;
    if (size < sizeof flags) {
        return;
    }
    memcpy(&flags, record, sizeof flags);
    const uint8_t* parts[PARTS] = {};
    size_t at = sizeof flags;
    for (size_t part = 0; part < PARTS; part++) {
        if (!(flags >> part & 1)) {
            continue;
        }
        if (PART_BYTES[part] == 0 || PART_BYTES[part] > size - at) {
            return;
        }
        parts[part] = record + at;
        at += PART_BYTES[part];
    }
    out->sea[cell] = !parts[SEA_PART] || (*parts[SEA_PART] & 1) != 0;
    if (out->sea[cell] && parts[WAVES_PART] && parts[WAVE_SHARES_PART]) {
        read_waves(parts[WAVES_PART], parts[WAVE_SHARES_PART], &out->waves[cell]);
    }
    if (!parts[LAYERS_PART]) {
        return;
    }
    if (parts[HEIGHTS_PART]) {
        // else it stays flat
        read_heights(parts[HEIGHTS_PART], cell, out);
    }
    memcpy(out->layers[cell], parts[LAYERS_PART], sizeof out->layers[cell]);
    for (size_t i = 0; i < WSMOD_CELL_LAYERS; i++) {
        if (out->layers[cell][i] >= MOST_LAYERS) {
            out->layers[cell][i] = 0;
        }
    }
    if (parts[TINT_PART]) {
        read_picture(parts[TINT_PART] + WSMOD_BC1_BLOCK_BYTES, 2 * WSMOD_BC1_BLOCK_BYTES, cell, out->tint);
    }
    if (parts[SHARES_PART]) {
        read_picture(parts[SHARES_PART], WSMOD_BC1_BLOCK_BYTES, cell, out->shares);
    }
}

/// Goes through the records: each says how many cells without one come before it, and how long it is.
bool wsmod_land_file_read(const void* file, const size_t size, WSModLandGround* out) {
    memset(out, 0, sizeof *out);
    memset(out->tint, 128, sizeof out->tint);
    for (size_t i = 0; i < sizeof out->heights / sizeof out->heights[0][0]; i++) {
        out->heights[i / WSMOD_LAND_HEIGHTS][i % WSMOD_LAND_HEIGHTS] = WSMOD_LAND_FLAT;
    }
    const uint8_t* bytes = file;
    uint32_t cells_size;
    if (size < CELLS_AT || memcmp(bytes, FILE_NAME, 4) != 0 || memcmp(bytes + 8, CELLS_NAME, 4) != 0) {
        return false;
    }
    memcpy(&cells_size, bytes + CELLS_AT - sizeof cells_size, sizeof cells_size);
    const size_t end = cells_size < size - CELLS_AT ? CELLS_AT + cells_size : size;
    size_t at = CELLS_AT;
    size_t cell = 0;
    uint32_t head;
    while (end - at >= sizeof head) {
        memcpy(&head, bytes + at, sizeof head);
        at += sizeof head;
        const size_t record_size = head & 0xffffff;
        cell += head >> 24;
        if (record_size > end - at || cell >= WSMOD_LAND_CELLS * WSMOD_LAND_CELLS) {
            break;
        }
        read_cell(bytes + at, record_size, cell, out);
        at += record_size;
        cell++;
    }
    return true;
}
