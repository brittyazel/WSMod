// forms.c - see forms.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "forms.h"

/// A solid object that is as many pixels high is a fine shape: with the few triangles of a simple one it has another
/// outline.
static constexpr float FINE_PIXELS = 200.0f;
/// And another that is this high a large picture: an ordinary one has 192 pixels.
static constexpr float LARGE_PIXELS = 400.0f;
/// One that is less than this high is a small picture.
static constexpr float SMALL_PIXELS = WSMOD_SMALL_HEIGHT;

// where each form's kinds begin, and its slots: one after the other
#define LARGE_SLOTS (WSMOD_FINE_ACROSS * WSMOD_FINE_ACROSS)
#define FIRST_LARGE WSMOD_PICTURE_KINDS
#define FIRST_SMALL (FIRST_LARGE + WSMOD_LARGE_KINDS)
#define FIRST_SIMPLE (FIRST_SMALL + WSMOD_SMALL_KINDS)
#define FIRST_FINE (FIRST_SIMPLE + WSMOD_SIMPLE_KINDS)
#define FIRST_FINEST (FIRST_FINE + WSMOD_FINE_KINDS)
static_assert(FIRST_FINEST + WSMOD_FINEST_KINDS == WSMOD_ALL_KINDS);
static_assert(WSMOD_PICTURE_KINDS + WSMOD_LARGE_KINDS * LARGE_SLOTS == WSMOD_PICTURES);
#define FINE_SHAPES WSMOD_SIMPLE_KINDS
#define FINEST_SHAPES (FINE_SHAPES + WSMOD_FINE_KINDS * WSMOD_FINE_PARTS)
static_assert(FINEST_SHAPES + WSMOD_FINEST_KINDS * WSMOD_FINEST_PARTS == WSMOD_SIMPLE_SHAPES);

const WSModFormRoom WSMOD_FORM_ROOMS[WSMOD_FORMS] = {
        [WSMOD_FORM_SIMPLE] = {
                .name = "simple shapes", .solid = true, .kinds = WSMOD_SIMPLE_KINDS, .slots = 1,
                .first_kind = FIRST_SIMPLE, .first_slot = 0, .coarser = WSMOD_FORMS,
            },
        [WSMOD_FORM_FINE] = {
                .name = "fine shapes", .solid = true, .kinds = WSMOD_FINE_KINDS, .slots = WSMOD_FINE_PARTS,
                .kept = 200, .first_kind = FIRST_FINE, .first_slot = FINE_SHAPES, .coarser = WSMOD_FORM_SIMPLE,
            },
        [WSMOD_FORM_FINEST] = {
                .name = "finest shapes", .solid = true, .kinds = WSMOD_FINEST_KINDS, .slots = WSMOD_FINEST_PARTS,
                .kept = 8, .first_kind = FIRST_FINEST, .first_slot = FINEST_SHAPES, .coarser = WSMOD_FORM_FINE,
            },
        [WSMOD_FORM_SMALL] = {
                .name = "small pictures", .kinds = WSMOD_SMALL_KINDS, .across = 1, .slots = 1,
                .first_kind = FIRST_SMALL, .first_slot = WSMOD_PICTURES, .coarser = WSMOD_FORMS,
            },
        [WSMOD_FORM_PICTURE] = {
                .name = "pictures", .kinds = WSMOD_PICTURE_KINDS, .across = 1, .slots = 1, .first_kind = 0,
                .first_slot = 0, .coarser = WSMOD_FORM_SMALL,
            },
        [WSMOD_FORM_LARGE] = {
                .name = "large pictures", .kinds = WSMOD_LARGE_KINDS, .across = WSMOD_FINE_ACROSS,
                .slots = LARGE_SLOTS, .first_kind = FIRST_LARGE, .first_slot = WSMOD_PICTURE_KINDS,
                .coarser = WSMOD_FORM_PICTURE,
            },
    };

/// By the ranges.
WSModForm wsmod_form_of_kind(const uint32_t kind) {
    WSModForm form = 0;
    while (form + 1 < WSMOD_FORMS && !(kind >= WSMOD_FORM_ROOMS[form].first_kind &&
                                       kind < WSMOD_FORM_ROOMS[form].first_kind + WSMOD_FORM_ROOMS[form].kinds)) {
        form++;
    }
    return form;
}

/// By its place in its form's range.
uint32_t wsmod_first_slot(const uint32_t kind) {
    const WSModFormRoom* room = &WSMOD_FORM_ROOMS[wsmod_form_of_kind(kind)];
    return room->first_slot + (kind - room->first_kind) * room->slots;
}

/// By its size.
WSModForm wsmod_form_for(const float pixels, const bool detailed, const WSModForm coarsest) {
    if (WSMOD_FORM_ROOMS[coarsest].solid) {
        const WSModForm large = detailed ? WSMOD_FORM_FINEST : WSMOD_FORM_FINE;
        return pixels >= FINE_PIXELS ? large : coarsest;
    }
    if (pixels >= LARGE_PIXELS) {
        return WSMOD_FORM_LARGE;
    }
    return pixels >= SMALL_PIXELS ? WSMOD_FORM_PICTURE : WSMOD_FORM_SMALL;
}
