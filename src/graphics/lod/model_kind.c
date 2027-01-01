// model_kind.c - see model_kind.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "model_kind.h"

#include "building_shape.h"
#include "kept_textures.h"
#include "outside_only.h"

#include "../../platform/game/game_file.h"

#include <stdlib.h>

/// Reads the shape of a building.
///
/// @param file  Its file.
/// @param name  That file's name.
/// @param look  Which look it has.
/// @param out   Receives it.
/// @return False if it cannot be read.
static bool read_building(const WSModGameFile* file, const uint16_t* name, const uint32_t look, WSModModelShape* out) {
    uint16_t outside_name[WSMOD_MODEL_NAME_MAX];
    if (!wsmod_building_outside(file->bytes, file->size, name, outside_name)) {
        return false;
    }
    const WSModGameFile outside = wsmod_game_file_open(outside_name);
    const bool read = outside.bytes &&
        wsmod_building_shape_read(file->bytes, file->size, outside.bytes, outside.size, look, out);
    wsmod_game_file_close(&outside);
    if (read) {
        wsmod_outside_only(out);
    }
    return read;
}

/// Reads the shape of a building that is placed with its furniture.
///
/// @param file  That file.
/// @param look  Which look the building has.
/// @param out   Receives it.
/// @return False if it cannot be read.
static bool read_furnished(const WSModGameFile* file, const uint32_t look, WSModModelShape* out) {
    uint16_t name[WSMOD_MODEL_NAME_MAX];
    if (!wsmod_building_furnished(file->bytes, file->size, name)) {
        return false;
    }
    const WSModGameFile building = wsmod_game_file_open(name);
    const bool read = building.bytes && read_building(&building, name, look, out);
    wsmod_game_file_close(&building);
    return read;
}

/// As a model; what is none can be a building.
WSModModelKind* wsmod_model_kind_read(const uint16_t* name, const uint32_t look) {
    WSModModelKind* kind = calloc(1, sizeof *kind);
    const WSModGameFile file = wsmod_game_file_open(name);
    const bool read = kind && file.bytes &&
    (wsmod_model_shape_read(file.bytes, file.size, &kind->shape) ||
        read_building(&file, name, look, &kind->shape) || read_furnished(&file, look, &kind->shape));
    wsmod_game_file_close(&file);
    if (!read) {
        free(kind);
        return nullptr;
    }
    return kind;
}

/// By trying the two coarsest that its type has.
WSModForm wsmod_model_kind_coarsest(const WSModModelKind* kind, const WSModObjectType* type) {
    if (!type->solid) {
        return WSMOD_FORM_SMALL;
    }
    const WSModForm first = type->detailed ? WSMOD_FORM_FINE : WSMOD_FORM_SIMPLE;
    const size_t few = WSMOD_FORM_ROOMS[first].slots;
    const size_t fewest = wsmod_simple_shape_fewest(&kind->shape, few, WSMOD_FORM_ROOMS[first + 1].slots);
    if (fewest == 0) {
        return WSMOD_FORM_SMALL;
    }
    return fewest == few ? first : first + 1;
}

/// Gives its textures back.
///
/// @param kind  The kind.
static void free_textures(WSModModelKind* kind) {
    for (size_t i = 0; i < WSMOD_MODEL_PARTS * WSMOD_MODEL_LAYERS; i++) {
        const size_t part = i / WSMOD_MODEL_LAYERS;
        const size_t layer = i % WSMOD_MODEL_LAYERS;
        free(kind->textures[part][layer]);
        free(kind->glows[part][layer]);
        kind->textures[part][layer] = nullptr;
        kind->glows[part][layer] = nullptr;
    }
}

/// What a texture that cannot be read is taken for: plain gray.
static constexpr uint8_t GRAY = 128;

/// What simple shapes were made of is not needed any more.
bool wsmod_model_kind_make(WSModModelKind* kind, const WSModForm form) {
    for (size_t part = 0; part < kind->shape.part_count; part++) {
        for (size_t i = 0; i < WSMOD_MODEL_LAYERS; i++) {
            const uint16_t* texture = kind->shape.parts[part].layers[i].file;
            kind->textures[part][i] = texture[0] != 0 ? wsmod_kept_texture(texture, GRAY) : nullptr;
        }
    }
    const WSModFormRoom* room = &WSMOD_FORM_ROOMS[form];
    if (!room->solid) {
        return true;
    }
    for (size_t part = 0; part < kind->shape.part_count; part++) {
        for (size_t i = 0; i < WSMOD_MODEL_LAYERS; i++) {
            const WSModModelLayer* layer = &kind->shape.parts[part].layers[i];
            const bool another = layer->glow > 0.0f && layer->glow_from >= WSMOD_GLOW_BLUE;
            // one that cannot be read says that nothing glows
            const bool is_rest = layer->glow_from == WSMOD_GLOW_NOT_BLUE || layer->glow_from == WSMOD_GLOW_NOT_RED;
            kind->glows[part][i] = another ? wsmod_kept_texture(layer->glow_file, is_rest ? 255 : 0) : nullptr;
        }
    }
    kind->simple = malloc(room->slots * sizeof *kind->simple);
    const bool made = kind->simple && wsmod_simple_shape_make(&kind->shape, kind->textures, kind->glows,
                                                              WSMOD_MODEL_TEXTURE_SIDE, room->slots, kind->simple);
    if (!made) {
        free(kind->simple);
        kind->simple = nullptr;
    }
    free_textures(kind);
    wsmod_model_shape_free(&kind->shape);
    return made;
}

/// All it still has.
void wsmod_model_kind_free(WSModModelKind* kind) {
    if (!kind) {
        return;
    }
    wsmod_model_shape_free(&kind->shape);
    free(kind->simple);
    free_textures(kind);
    free(kind);
}
