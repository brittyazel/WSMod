// kind_list - which kinds of models there are around, and their numbers
//
// A kind is a model's file in one look and one form. A number that no object has any more goes to another kind when
// there is no other left. Only on the thread that reads the map's squares. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LOD_KIND_LIST_H
#define WSMOD_LOD_KIND_LIST_H

#include "forms.h"
#include "model_shape.h"
#include "stand_in.h"

#include <stddef.h>
#include <stdint.h>

/// No kind has this number.
#define WSMOD_NO_KIND WSMOD_ALL_KINDS

/// What is known of a kind once its file was read.
typedef struct {
    WSModModelReach reach; ///< Not higher than low: there is nothing to draw of it.
    WSModForm coarsest; ///< The coarsest form its model can have.
} WSModKindFacts;

/// The kinds.
typedef struct {
    uint16_t names[WSMOD_ALL_KINDS][WSMOD_MODEL_NAME_MAX];
    uint32_t looks[WSMOD_ALL_KINDS]; ///< Which look (WSModModelPlace) of the model it is.
    uint32_t marks[WSMOD_ALL_KINDS]; ///< Worked out of both, to find them faster.
    WSModKindFacts facts[WSMOD_ALL_KINDS];
    uint32_t asked_for[WSMOD_ALL_KINDS]; ///< When each last came up, counted in kinds asked for.
    uint32_t asked;
    uint32_t counts[WSMOD_FORMS]; ///< How many numbers of each form were given out.
    bool full[WSMOD_FORMS]; ///< There was no room for a kind of the form.
} WSModKindList;

/// Tells whether any object is of a kind.
///
/// @param kind  Its number.
/// @return True if so.
typedef bool WSModKindUsed(uint32_t kind);

/// What a search found.
typedef struct {
    uint32_t kinds[WSMOD_FORMS]; ///< The model's kind in each form, or WSMOD_NO_KIND.
    uint32_t any; ///< One of them, or WSMOD_NO_KIND: the model has to be read.
} WSModKindsFound;

/// Call for each object to find its model.
///
/// @param list  The list.
/// @param name  The model's file, with an end; it does not matter how large its letters are.
/// @param look  Which look it has.
/// @return The kinds there are of it.
[[nodiscard]] WSModKindsFound wsmod_kind_list_find(WSModKindList* list, const uint16_t* name, uint32_t look);

/// Call to learn whether there is room for a kind of a form.
///
/// @param list  The list.
/// @param form  The form.
/// @param used  Tells which kinds cannot give their number away.
/// @return A number for it, of the kind that has not come up for longest if none is free; or WSMOD_NO_KIND.
[[nodiscard]] uint32_t wsmod_kind_list_room(WSModKindList* list, WSModForm form, WSModKindUsed* used);

/// Call to choose a kind for an object whose model is known: in the form it is to have, or the next coarser one that
/// there is or that has room.
///
/// @param list      The list.
/// @param found     The model's kinds; none if it was only just read.
/// @param form      The form.
/// @param coarsest  The coarsest its model can have: in a finer one it does not get the places kept for others.
/// @param used      As above.
/// @param is_new    Receives whether the number is to be given to a new kind (wsmod_kind_list_put).
/// @return The number, or WSMOD_NO_KIND if there is no room in any of them.
[[nodiscard]] uint32_t wsmod_kind_list_choose(WSModKindList* list, const WSModKindsFound* found, WSModForm form,
                                              WSModForm coarsest, WSModKindUsed* used, bool* is_new);

/// Call to give a number to a kind.
///
/// @param list   The list.
/// @param kind   The number, from wsmod_kind_list_choose.
/// @param name   The model's file.
/// @param look   Its look.
/// @param facts  What is known of it.
void wsmod_kind_list_put(WSModKindList* list, uint32_t kind, const uint16_t* name, uint32_t look,
                         const WSModKindFacts* facts);

#endif
