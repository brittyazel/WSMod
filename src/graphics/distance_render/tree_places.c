// tree_places.c - see tree_places.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "tree_places.h"

#include "tree_file.h"

#include <math.h>
#include <string.h>

// The file: "area", backwards, a number, then parts of a name, a size and that many bytes.
static constexpr char FILE_NAME[] = "aera";
static constexpr char THINGS_NAME[] = "pORP";
static constexpr size_t PARTS_AT = 8;
static constexpr size_t PART_HEAD_BYTES = 8;

/// The part of the things: how many, then a record for each. A name's place is counted from the count on.
static constexpr size_t RECORD_BYTES = 104;
static constexpr size_t RECORD_NAME = 0x14;
static constexpr size_t RECORD_SCALE = 0x1c;
static constexpr size_t RECORD_TURN = 0x20;
static constexpr size_t RECORD_PLACE = 0x30;
static constexpr size_t RECORD_TINT = 0x50; ///< Blue, green, red and one more.

/// What the name of a tree's file has in it, and what one that is only a piece of a tree has.
static constexpr uint16_t FOLDER[] = u"\\natural\\tree\\";
static constexpr uint16_t MODEL[] = u".m3";
static constexpr uint16_t PIECE[] = u"parts";

/// Whether a name has some text in it, small or large letters.
///
/// @param name  The name, with an end.
/// @param text  The text, in small letters, with an end.
/// @return True if so.
static bool has_text(const uint16_t* name, const uint16_t* text) {
    for (; *name != 0; name++) {
        size_t i = 0;
        while (text[i] != 0 && (name[i] >= 'A' && name[i] <= 'Z' ? name[i] + ('a' - 'A') : name[i]) == text[i]) {
            i++;
        }
        if (text[i] == 0) {
            return true;
        }
    }
    return false;
}

/// Reads a record.
///
/// @param part     The part it is in.
/// @param size     That part's size.
/// @param record   It.
/// @param square   The file's square.
/// @param found    Called if it is a tree of that square.
/// @param context  Handed to it.
static void read_record(const uint8_t* part, const size_t size, const uint8_t* record, const WSModSquare square,
                        WSModTreeFound* found, void* context) {
    uint32_t name_at;
    uint16_t name[WSMOD_TREE_NAME_MAX];
    memcpy(&name_at, record + RECORD_NAME, sizeof name_at);
    if (name_at >= size) {
        return;
    }
    const size_t left = size - name_at < sizeof name - sizeof name[0] ? size - name_at : sizeof name - sizeof name[0];
    const size_t characters = left / sizeof name[0];
    memcpy(name, part + name_at, characters * sizeof name[0]);
    name[characters] = 0;
    if (!has_text(name, FOLDER) || !has_text(name, MODEL) || has_text(name, PIECE)) {
        return;
    }
    WSModTreePlace place;
    uint8_t tint[4];
    memcpy(&place.scale, record + RECORD_SCALE, sizeof place.scale);
    memcpy(place.turn, record + RECORD_TURN, sizeof place.turn);
    memcpy(place.at, record + RECORD_PLACE, sizeof place.at);
    memcpy(tint, record + RECORD_TINT, sizeof tint);
    constexpr float most = (float)WSMOD_MIDDLE_SQUARE * WSMOD_SQUARE_M;
    if (!(fabsf(place.at[0]) < most) || !(fabsf(place.at[1]) < most) || !(fabsf(place.at[2]) < most) ||
        !(place.scale > 0.0f && place.scale < 100.0f)) {
        return;
    }
    const WSModSquare in = wsmod_square_at(place.at[0], place.at[2]);
    if (in.column != square.column || in.row != square.row) {
        return;
    }
    for (size_t i = 0; i < 3; i++) {
        place.tint[i] = (float)tint[2 - i] / 255.0f;
    }
    found(context, name, &place);
}

/// Finds the part, then goes through its records.
void wsmod_tree_places_read(const void* file, const size_t size, const WSModSquare square, WSModTreeFound* found,
                            void* context) {
    const uint8_t* bytes = file;
    if (size < PARTS_AT || memcmp(bytes, FILE_NAME, 4) != 0) {
        return;
    }
    size_t at = PARTS_AT;
    while (size - at >= PART_HEAD_BYTES) {
        const uint8_t* part = bytes + at + PART_HEAD_BYTES;
        uint32_t part_size;
        memcpy(&part_size, bytes + at + 4, sizeof part_size);
        if (part_size > size - at - PART_HEAD_BYTES) {
            return;
        }
        uint32_t count = 0;
        if (memcmp(bytes + at, THINGS_NAME, 4) == 0 && part_size >= sizeof count) {
            memcpy(&count, part, sizeof count);
            const size_t room = (part_size - sizeof count) / RECORD_BYTES;
            for (size_t i = 0; i < count && i < room; i++) {
                read_record(part, part_size, part + sizeof count + i * RECORD_BYTES, square, found, context);
            }
            return;
        }
        at += PART_HEAD_BYTES + part_size;
    }
}
