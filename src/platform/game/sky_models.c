// sky_models.c - see sky_models.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_models.h"

#include "../memory.h"
#include "../../utils/fields.h"

#include <string.h>

/// Where a sky keeps its models (a pointer to the array) and how many there are.
static constexpr size_t SKY_MODELS = 0x118;
static constexpr size_t SKY_MODEL_COUNT = 0x120;
/// More than this are not believed (the game's skies have up to about 40).
static constexpr uint64_t MOST_MODELS = 256;
/// Where a model keeps what it was loaded from, and that its file's name (pointers).
static constexpr uint64_t MODEL_RESOURCE = 0x38;
static constexpr uint64_t RESOURCE_NAME = 0x18;
/// How much of a name is read at once, in bytes.
static constexpr size_t PIECE = 64;

/// Two of its fields.
uint8_t* wsmod_sky_models(const uint8_t* sky, uint64_t* count) {
    uint8_t* models = wsmod_pointer_at(sky + SKY_MODELS);
    memcpy(count, sky + SKY_MODEL_COUNT, sizeof *count);
    if (!models || *count > MOST_MODELS) {
        *count = 0;
        return nullptr;
    }
    return models;
}

/// By what it was loaded from.
bool wsmod_model_name(const uint64_t model, char name[WSMOD_MODEL_NAME_SIZE]) {
    uint64_t resource;
    return wsmod_memory_read(model + MODEL_RESOURCE, &resource, sizeof resource) &&
        wsmod_model_file_name(resource, name);
}

/// Piece by piece, as the memory may end where the name does. Letters past ASCII become '?'.
bool wsmod_model_file_name(const uint64_t resource, char name[WSMOD_MODEL_NAME_SIZE]) {
    uint64_t text;
    uint16_t piece[PIECE / sizeof(uint16_t)];
    if (!wsmod_memory_read(resource + RESOURCE_NAME, &text, sizeof text) || text % sizeof piece[0] != 0) {
        return false;
    }
    size_t at = 0;
    while (at < WSMOD_MODEL_NAME_SIZE) {
        // up to where PIECE divides the address: such a piece is all on one page, so it is there if its start is
        const uint64_t from = text + at * sizeof piece[0];
        const size_t letters = (PIECE - (size_t)(from % PIECE)) / sizeof piece[0];
        if (!wsmod_memory_read(from, piece, letters * sizeof piece[0])) {
            return false;
        }
        for (size_t i = 0; i < letters && at < WSMOD_MODEL_NAME_SIZE; i++, at++) {
            const uint16_t letter = piece[i];
            const bool capital = letter >= 'A' && letter <= 'Z';
            name[at] = (char)(capital ? letter - 'A' + 'a' : letter < 128 ? letter : '?');
            if (letter == 0) {
                return true;
            }
        }
    }
    return false;
}

/// By the words in it.
bool wsmod_sky_name_is_sun(const char* name) {
    return strstr(name, "celestial_") && strstr(name, "sun") && !strstr(name, "moon") && !strstr(name, "glare");
}
