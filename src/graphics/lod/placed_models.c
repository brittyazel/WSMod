// placed_models.c - see placed_models.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "placed_models.h"

#include "model_shape.h"

#include <math.h>
#include <string.h>

// The file: "area", backward, a number, then parts of a name, a size, and that many bytes.
static constexpr char FILE_NAME[] = "aera";
static constexpr char THINGS_NAME[] = "pORP";
static constexpr size_t PARTS_AT = 8;
static constexpr size_t PART_HEAD_BYTES = 8;

/// The part of the things: how many, then a record for each. A name's place is counted from the count on.
static constexpr size_t RECORD_BYTES = 104;
static constexpr size_t RECORD_NAME = 0x14;
static constexpr size_t RECORD_CHANGES = 0x18; ///< Where what is changed of it is, counted as a name's; 0: nothing.
static constexpr size_t RECORD_SCALE = 0x1c;
static constexpr size_t RECORD_TURN = 0x20;
static constexpr size_t RECORD_PLACE = 0x30;
static constexpr size_t RECORD_TINT = 0x50; ///< Blue, green, red, and one more.

/// What is changed of a thing: how many changes, then of each what it is of, which of those, and what it is now.
static constexpr uint32_t CHANGE_LOOK = 2;

/// Finds the look a thing is changed to.
///
/// @param part  The part it is in.
/// @param size  That part's size.
/// @param at    Where its changes are; 0: it has none.
/// @return The look's number, or 0 if it has the first.
static uint32_t find_look(const uint8_t* part, const size_t size, const uint32_t at) {
    uint32_t count = 0;
    if (at == 0 || at >= size || size - at < sizeof count) {
        return 0;
    }
    memcpy(&count, part + at, sizeof count);
    uint32_t change[3];
    const size_t room = (size - at - sizeof count) / sizeof change;
    for (size_t i = 0; i < count && i < room; i++) {
        memcpy(change, part + at + sizeof count + i * sizeof change, sizeof change);
        if (change[0] == CHANGE_LOOK) {
            return change[2];
        }
    }
    return 0;
}

/// Reads a record.
///
/// @param part     The part it is in.
/// @param size     That part's size.
/// @param record   It.
/// @param square   The file's square.
/// @param found    Called if it is a model of that square.
/// @param context  Handed to it.
static void read_record(const uint8_t* part, const size_t size, const uint8_t* record, const WSModSquare square,
                        WSModModelFound* found, void* context) {
    uint32_t name_at;
    uint16_t name[WSMOD_MODEL_NAME_MAX];
    memcpy(&name_at, record + RECORD_NAME, sizeof name_at);
    if (name_at >= size) {
        return;
    }
    const size_t left = size - name_at < sizeof name - sizeof name[0] ? size - name_at : sizeof name - sizeof name[0];
    const size_t characters = left / sizeof name[0];
    memcpy(name, part + name_at, characters * sizeof name[0]);
    name[characters] = 0;
    WSModModelPlace place;
    const WSModObjectType* type = wsmod_object_type_of(name);
    if (!type) {
        return;
    }
    place.type = type;
    uint32_t changes;
    memcpy(&changes, record + RECORD_CHANGES, sizeof changes);
    place.look = find_look(part, size, changes);
    uint8_t tint[4];
    memcpy(&place.scale, record + RECORD_SCALE, sizeof place.scale);
    memcpy(place.turn, record + RECORD_TURN, sizeof place.turn);
    memcpy(place.at, record + RECORD_PLACE, sizeof place.at);
    memcpy(tint, record + RECORD_TINT, sizeof tint);
    constexpr float most = (float)WSMOD_MIDDLE_SQUARE * WSMOD_SQUARE_M;
    // what is not a number is neither: no comparison with it is true
    const bool on_map = fabsf(place.at[0]) < most && fabsf(place.at[1]) < most && fabsf(place.at[2]) < most;
    const bool scale_right = place.scale > 0.0f && place.scale < 100.0f;
    if (!on_map || !scale_right) {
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
void wsmod_placed_models_read(const void* file, const size_t size, const WSModSquare square, WSModModelFound* found,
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
