// kind_list.c - see kind_list.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "kind_list.h"

#include <string.h>

/// Makes a letter small.
///
/// @param letter  It.
/// @return It, small.
static uint16_t small_of(const uint16_t letter) {
    return letter >= 'A' && letter <= 'Z' ? (uint16_t)(letter + ('a' - 'A')) : letter;
}

/// Works a number out of a name and a look that hardly another pair has.
///
/// @param name  The name, with an end.
/// @param look  The look.
/// @return It.
static uint32_t mark_of(const uint16_t* name, const uint32_t look) {
    uint32_t mark = 2166136261u ^ look;
    for (; *name != 0; name++) {
        mark = (mark ^ small_of(*name)) * 16777619u;
    }
    return mark;
}

/// Whether two names are the same but for the size of their letters.
///
/// @param a  One, with an end.
/// @param b  The other.
/// @return True if so.
static bool same_name(const uint16_t* a, const uint16_t* b) {
    while (*a != 0 && small_of(*a) == small_of(*b)) {
        a++;
        b++;
    }
    return small_of(*a) == small_of(*b);
}

/// Through all numbers that were given out. Those found count as asked for now.
WSModKindsFound wsmod_kind_list_find(WSModKindList* list, const uint16_t* name, const uint32_t look) {
    const uint32_t mark = mark_of(name, look);
    WSModKindsFound found = {.any = WSMOD_NO_KIND};
    list->asked++;
    for (WSModForm form = 0; form < WSMOD_FORMS; form++) {
        const uint32_t first = WSMOD_FORM_ROOMS[form].first_kind;
        found.kinds[form] = WSMOD_NO_KIND;
        for (uint32_t i = first; i < first + list->counts[form]; i++) {
            if (list->marks[i] == mark && list->looks[i] == look && same_name(list->names[i], name)) {
                list->asked_for[i] = list->asked;
                found.kinds[form] = i;
                found.any = i;
                break;
            }
        }
    }
    return found;
}

/// One that was never given out first.
uint32_t wsmod_kind_list_room(WSModKindList* list, const WSModForm form, WSModKindUsed* used) {
    const WSModFormRoom* room = &WSMOD_FORM_ROOMS[form];
    if (list->counts[form] < room->kinds) {
        return room->first_kind + list->counts[form];
    }
    uint32_t oldest = WSMOD_NO_KIND;
    for (uint32_t i = room->first_kind; i < room->first_kind + room->kinds; i++) {
        if (!used(i) && (oldest == WSMOD_NO_KIND || list->asked_for[i] < list->asked_for[oldest])) {
            oldest = i;
        }
    }
    list->full[form] = list->full[form] || oldest == WSMOD_NO_KIND;
    return oldest;
}

/// Form by form.
uint32_t wsmod_kind_list_choose(WSModKindList* list, const WSModKindsFound* found, const WSModForm form,
                                WSModKindUsed* used, bool* is_new) {
    *is_new = false;
    for (WSModForm at = form; at != WSMOD_FORMS; at = WSMOD_FORM_ROOMS[at].coarser) {
        if (found->kinds[at] != WSMOD_NO_KIND) {
            return found->kinds[at];
        }
        const uint32_t kind = wsmod_kind_list_room(list, at, used);
        if (kind != WSMOD_NO_KIND) {
            *is_new = true;
            return kind;
        }
    }
    return found->any;
}

/// In place of the one that had it.
void wsmod_kind_list_put(WSModKindList* list, const uint32_t kind, const uint16_t* name, const uint32_t look,
                         const WSModKindFacts* facts) {
    const WSModForm form = wsmod_form_of_kind(kind);
    if (kind == WSMOD_FORM_ROOMS[form].first_kind + list->counts[form]) {
        list->counts[form]++;
    }
    size_t length = 0;
    while (length + 1 < WSMOD_MODEL_NAME_MAX && name[length] != 0) {
        length++;
    }
    memset(list->names[kind], 0, sizeof list->names[kind]);
    memcpy(list->names[kind], name, length * sizeof *name);
    list->looks[kind] = look;
    list->marks[kind] = mark_of(name, look);
    list->facts[kind] = *facts;
    list->asked_for[kind] = list->asked;
}
