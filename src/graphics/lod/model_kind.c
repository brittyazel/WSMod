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

/// Reads the texture of a layer. If it cannot be read it is gray, and what it would say of the glow is not known: then
/// nothing glows.
///
/// @param layer  The layer; its glow is set to 0 then.
/// @return Its pixels; nullptr if it has no texture, or there is no memory for them.
static uint8_t* read_texture(WSModModelLayer* layer) {
    if (layer->file[0] == 0) {
        return nullptr;
    }
    bool read = false;
    uint8_t* pixels = wsmod_kept_texture(layer->file, &read);
    if (!read && (layer->glow_from == WSMOD_GLOW_ALPHA || layer->glow_from == WSMOD_GLOW_NOT_ALPHA)) {
        layer->glow = 0.0f;
    }
    return pixels;
}

/// Reads the second texture of a layer, if that says how much of it glows.
///
/// @param layer  The layer.
/// @return Its pixels; nullptr, with which nothing glows, if it has none or it cannot be read.
static uint8_t* read_glow_texture(const WSModModelLayer* layer) {
    if (!(layer->glow > 0.0f) || layer->glow_from < WSMOD_GLOW_BLUE) {
        return nullptr;
    }
    bool read = false;
    uint8_t* pixels = wsmod_kept_texture(layer->glow_file, &read);
    if (!read) {
        free(pixels);
        return nullptr;
    }
    return pixels;
}

/// What simple shapes were made of is not needed any more.
bool wsmod_model_kind_make(WSModModelKind* kind, const WSModForm form) {
    for (size_t part = 0; part < kind->shape.part_count; part++) {
        for (size_t i = 0; i < WSMOD_MODEL_LAYERS; i++) {
            kind->textures[part][i] = read_texture(&kind->shape.parts[part].layers[i]);
        }
    }
    const WSModFormRoom* room = &WSMOD_FORM_ROOMS[form];
    if (!room->solid) {
        return true;
    }
    for (size_t part = 0; part < kind->shape.part_count; part++) {
        for (size_t i = 0; i < WSMOD_MODEL_LAYERS; i++) {
            kind->glows[part][i] = read_glow_texture(&kind->shape.parts[part].layers[i]);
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
