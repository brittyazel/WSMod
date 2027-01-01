// model_kind - a kind of model on its way from the game's files to what is drawn of it
//
// Its shape first, of a model or a building; then the textures, and for a solid form the simple shapes. Can be called
// on any thread, for another kind on each.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_MODEL_KIND_H
#define WSMOD_LOD_MODEL_KIND_H

#include "forms.h"
#include "model_shape.h"
#include "object_types.h"
#include "simple_shape.h"

#include <stdint.h>

/// How many pixels a texture has in each direction that a stand-in is made with.
#define WSMOD_MODEL_TEXTURE_SIDE 256

/// A kind of model, read and not yet on the graphics card.
typedef struct {
    WSModModelShape shape;
    /// The textures of its parts' layers, WSMOD_MODEL_TEXTURE_SIDE pixels each way and four bytes a pixel; nullptr
    /// where there is none.
    uint8_t* textures[WSMOD_MODEL_PARTS][WSMOD_MODEL_LAYERS];
    /// Those that say how much of a layer glows, if another than its own does; the same. Only for a solid form.
    uint8_t* glows[WSMOD_MODEL_PARTS][WSMOD_MODEL_LAYERS];
    WSModSimpleShape* simple; ///< Of a solid form, once it is made, in place of both: as many as that has slots.
} WSModModelKind;

/// Call to read the shape of a model or a building.
///
/// @param name  Its file.
/// @param look  Which look it has (WSModModelPlace).
/// @return It, or nullptr if it cannot be read, or nothing of it is seen from outside. Give it to
///         wsmod_model_kind_free.
[[nodiscard]] WSModModelKind* wsmod_model_kind_read(const uint16_t* name, uint32_t look);

/// Call to learn how coarse its stand-ins can be.
///
/// @param kind  The kind.
/// @param type  Its type.
/// @return The coarsest form its model can be made in: solid, or WSMOD_FORM_SMALL if it is to have pictures. A type
///         that is not solid has these; so has a model that cannot be made simple.
[[nodiscard]] WSModForm wsmod_model_kind_coarsest(const WSModModelKind* kind, const WSModObjectType* type);

/// Call to read its textures, and to make its simple shapes if it is to have a solid form.
///
/// @param kind  The kind.
/// @param form  Its form.
/// @return False if they cannot be made.
[[nodiscard]] bool wsmod_model_kind_make(WSModModelKind* kind, WSModForm form);

/// Call to give a kind's memory back.
///
/// @param kind  It, or nullptr.
void wsmod_model_kind_free(WSModModelKind* kind);

#endif
