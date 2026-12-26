// forms - the forms a stand-in can have, and where what is drawn of each kind of model is kept
//
// A kind of model has a number, and that says its form too: each form has a range of them. What is drawn of a kind is
// one slot or several that follow each other: pictures among all pictures (model_pictures), or simple shapes among all
// of those (simple_shapes). Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_FORMS_H
#define WSMOD_LOD_FORMS_H

#include "lod_sizes.h"

#include <stdint.h>

/// The forms. First the solid ones, from coarse to fine; then the pictures, the same way.
typedef enum {
    WSMOD_FORM_SIMPLE, ///< One simple shape.
    WSMOD_FORM_FINE, ///< Several, which together are the model.
    WSMOD_FORM_FINEST, ///< More.
    WSMOD_FORM_SMALL, ///< A picture of few pixels.
    WSMOD_FORM_PICTURE,
    WSMOD_FORM_LARGE, ///< Several pictures, each a part of a larger one.
    WSMOD_FORMS ///< Also: none.
} WSModForm;

/// What there is of a form.
typedef struct {
    const char* name; ///< For the log, of many.
    bool solid; ///< It is simple shapes; else pictures.
    uint32_t kinds; ///< How many kinds there is room for.
    uint32_t kept; ///< So many of these are only for kinds that can have no coarser form.
    uint32_t across; ///< Of a picture: how many parts it has each way.
    uint32_t slots; ///< How many each kind has.
    uint32_t first_kind; ///< The number of the first kind.
    uint32_t first_slot; ///< And where its slots begin.
    WSModForm coarser; ///< What a kind gets if there is no room for it; WSMOD_FORMS: nothing.
} WSModFormRoom;

/// All of them.
extern const WSModFormRoom WSMOD_FORM_ROOMS[WSMOD_FORMS];

/// Call to learn which form a kind has.
///
/// @param kind  Its number, below WSMOD_ALL_KINDS.
/// @return It.
[[nodiscard]] WSModForm wsmod_form_of_kind(uint32_t kind);

/// Call to learn where what is drawn of a kind is.
///
/// @param kind  Its number, below WSMOD_ALL_KINDS.
/// @return The first of its slots.
[[nodiscard]] uint32_t wsmod_first_slot(uint32_t kind);

/// Call to choose a form for an object.
///
/// @param pixels    How many pixels high it is where its stand-in takes over.
/// @param detailed  It is of a type that gets finer ones (WSModObjectType).
/// @param coarsest  The coarsest its model can have: solid, or WSMOD_FORM_SMALL.
/// @return It.
[[nodiscard]] WSModForm wsmod_form_for(float pixels, bool detailed, WSModForm coarsest);

#endif
