// test_forms.c - host unit tests of `lod`'s `forms`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lod/forms.h"

/// Every number is of one form, and no two kinds share a slot; all slots there are have one.
static void test_numbers() {
    static bool pictures[WSMOD_PICTURES + WSMOD_SMALL_KINDS];
    static bool shapes[WSMOD_SIMPLE_SHAPES];
    uint32_t counts[WSMOD_FORMS] = {};
    for (uint32_t kind = 0; kind < WSMOD_ALL_KINDS; kind++) {
        const WSModForm form = wsmod_form_of_kind(kind);
        const WSModFormRoom* room = &WSMOD_FORM_ROOMS[form];
        CHECK(kind >= room->first_kind && kind < room->first_kind + room->kinds);
        counts[form]++;
        for (uint32_t i = 0; i < room->slots; i++) {
            const uint32_t slot = wsmod_first_slot(kind) + i;
            CHECK(slot < (room->solid ? sizeof shapes : sizeof pictures));
            bool* taken = room->solid ? &shapes[slot] : &pictures[slot];
            CHECK(!*taken);
            *taken = true;
        }
    }
    for (WSModForm form = 0; form < WSMOD_FORMS; form++) {
        CHECK(counts[form] == WSMOD_FORM_ROOMS[form].kinds);
    }
    for (size_t i = 0; i < sizeof pictures; i++) {
        CHECK(pictures[i]);
    }
    for (size_t i = 0; i < sizeof shapes; i++) {
        CHECK(shapes[i]);
    }
}

/// Small pictures are counted after all others: they are in an array of their own.
static void test_arrays() {
    for (WSModForm form = 0; form < WSMOD_FORMS; form++) {
        const WSModFormRoom* room = &WSMOD_FORM_ROOMS[form];
        CHECK(room->solid || (room->first_slot >= WSMOD_PICTURES) == (form == WSMOD_FORM_SMALL));
        CHECK(room->solid || room->slots == room->across * room->across);
    }
}

/// From each form one comes to coarser ones of the same sort, with fewer slots or pixels, and to an end.
static void test_coarser() {
    for (WSModForm form = 0; form < WSMOD_FORMS; form++) {
        size_t steps = 0;
        for (WSModForm at = form; at != WSMOD_FORMS; at = WSMOD_FORM_ROOMS[at].coarser) {
            CHECK(WSMOD_FORM_ROOMS[at].solid == WSMOD_FORM_ROOMS[form].solid && at <= form);
            steps++;
        }
        CHECK(steps <= WSMOD_FORMS);
    }
}

/// By its height, by its type, and never coarser than its model can be.
static void test_choice() {
    CHECK(wsmod_form_for(10.0f, false, WSMOD_FORM_SMALL) == WSMOD_FORM_SMALL);
    CHECK(wsmod_form_for(95.0f, true, WSMOD_FORM_SMALL) == WSMOD_FORM_SMALL);
    CHECK(wsmod_form_for(96.0f, false, WSMOD_FORM_SMALL) == WSMOD_FORM_PICTURE);
    CHECK(wsmod_form_for(400.0f, false, WSMOD_FORM_SMALL) == WSMOD_FORM_LARGE);
    CHECK(wsmod_form_for(199.0f, false, WSMOD_FORM_SIMPLE) == WSMOD_FORM_SIMPLE);
    CHECK(wsmod_form_for(200.0f, false, WSMOD_FORM_SIMPLE) == WSMOD_FORM_FINE);
    CHECK(wsmod_form_for(199.0f, true, WSMOD_FORM_FINE) == WSMOD_FORM_FINE);
    CHECK(wsmod_form_for(200.0f, true, WSMOD_FORM_FINE) == WSMOD_FORM_FINEST);
    CHECK(wsmod_form_for(10.0f, true, WSMOD_FORM_FINEST) == WSMOD_FORM_FINEST);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_numbers();
    test_arrays();
    test_coarser();
    test_choice();
    return check_report();
}
