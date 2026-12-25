// layer_table.c - see layer_table.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "layer_table.h"

#include <string.h>

// The file: a head of HEAD_BYTES with 64-bit numbers in it, then the columns, then the rows and after them the texts.
static constexpr char FILE_NAME[] = "LBTD";
static constexpr size_t HEAD_BYTES = 0x60;
static constexpr size_t ROW_BYTES_AT = 0x18;
static constexpr size_t COLUMNS_AT = 0x20;
static constexpr size_t ROWS_AT = 0x30;
static constexpr size_t ROWS_START_AT = 0x40;

/// The table as this knows it.
static constexpr uint64_t ROW_BYTES = 104;
static constexpr uint64_t COLUMNS = 20;

// in a row, in bytes; a text is given by how far it is from the first row
static constexpr size_t METRES = 32;
static constexpr size_t COLOR_FILE = 40;
static constexpr size_t AVERAGE = 56; ///< Blue, green, red and one more.

/// Reads a 64-bit number.
///
/// @param at  Where.
/// @return It.
static uint64_t number_at(const uint8_t* at) {
    uint64_t value;
    memcpy(&value, at, sizeof value);
    return value;
}

/// Goes through the rows, which are in no order that is to be relied on.
bool wsmod_layer_find(const void* table, const size_t size, const uint32_t number, WSModLayer* out) {
    const uint8_t* bytes = table;
    if (size < HEAD_BYTES || memcmp(bytes, FILE_NAME, 4) != 0 || number_at(bytes + ROW_BYTES_AT) != ROW_BYTES ||
        number_at(bytes + COLUMNS_AT) != COLUMNS) {
        return false;
    }
    const uint64_t rows = number_at(bytes + ROWS_AT);
    const uint64_t start = number_at(bytes + ROWS_START_AT);
    const size_t after_head = size - HEAD_BYTES;
    if (start > after_head || rows > (after_head - start) / ROW_BYTES) {
        return false;
    }
    const uint8_t* first = bytes + HEAD_BYTES + start;
    const size_t left = after_head - (size_t)start;
    for (uint64_t i = 0; i < rows; i++) {
        const uint8_t* row = first + i * ROW_BYTES;
        uint32_t id;
        memcpy(&id, row, sizeof id);
        if (id != number) {
            continue;
        }
        memset(out, 0, sizeof *out);
        memcpy(&out->metres, row + METRES, sizeof out->metres);
        for (size_t c = 0; c < 3; c++) {
            out->average[c] = row[AVERAGE + 2 - c];
        }
        uint32_t text;
        memcpy(&text, row + COLOR_FILE, sizeof text);
        size_t length = 0;
        while (length < WSMOD_LAYER_NAME_MAX - 1 && text + (length + 1) * sizeof(uint16_t) <= left) {
            memcpy(&out->file[length], first + text + length * sizeof(uint16_t), sizeof(uint16_t));
            if (out->file[length] == 0) {
                break;
            }
            length++;
        }
        out->file[length] = 0;
        return true;
    }
    return false;
}
