// test_kind_list.c - host unit tests of `lod`'s `kind_list`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lod/kind_list.h"

#include <string.h>

static WSModKindList g_list;
static bool g_used[WSMOD_ALL_KINDS]; ///< Which kinds have objects.
static const WSModKindFacts FACTS = {.reach = {.high = 5.0f}, .coarsest = WSMOD_FORM_SMALL};

/// Tells it.
static bool used(const uint32_t kind) {
    return g_used[kind];
}

/// Makes a name of a number.
static const uint16_t* name_of(const uint32_t number) {
    static uint16_t name[8];
    memcpy(name, u"m0000", sizeof(uint16_t) * 6);
    uint32_t left = number;
    for (size_t i = 4; i > 0; i--) {
        name[i] = (uint16_t)('0' + left % 10);
        left /= 10;
    }
    return name;
}

/// Finds a kind for an object as kinds does, and puts it into the list if it is new.
///
/// @param name    The model.
/// @param look    Its look.
/// @param form    The form.
/// @param is_new  Receives whether it was.
/// @return Its number.
static uint32_t choose(const uint16_t* name, const uint32_t look, const WSModForm form, bool* is_new) {
    const WSModKindsFound found = wsmod_kind_list_find(&g_list, name, look);
    const uint32_t kind = wsmod_kind_list_choose(&g_list, &found, form, form, used, is_new);
    if (*is_new) {
        wsmod_kind_list_put(&g_list, kind, name, look, &FACTS);
    }
    return kind;
}

/// Begins anew.
static void begin() {
    memset(&g_list, 0, sizeof g_list);
    memset(g_used, 0, sizeof g_used);
}

/// A model is found again, whatever the size of its letters; another look or form is another kind.
static void test_find() {
    begin();
    bool is_new;
    const uint32_t tree = choose(u"Art\\Tree.m3", 0, WSMOD_FORM_PICTURE, &is_new);
    CHECK(is_new && wsmod_form_of_kind(tree) == WSMOD_FORM_PICTURE && g_list.facts[tree].reach.high == 5.0f);
    CHECK(choose(u"ART\\TREE.M3", 0, WSMOD_FORM_PICTURE, &is_new) == tree && !is_new);
    CHECK(choose(u"Art\\Tree.m33", 0, WSMOD_FORM_PICTURE, &is_new) != tree && is_new);
    const uint32_t blue = choose(u"Art\\Tree.m3", 7, WSMOD_FORM_PICTURE, &is_new);
    CHECK(is_new && blue != tree);
    const uint32_t large = choose(u"Art\\Tree.m3", 0, WSMOD_FORM_LARGE, &is_new);
    CHECK(is_new && wsmod_form_of_kind(large) == WSMOD_FORM_LARGE);
    const WSModKindsFound found = wsmod_kind_list_find(&g_list, u"Art\\Tree.m3", 0);
    CHECK(found.kinds[WSMOD_FORM_PICTURE] == tree && found.kinds[WSMOD_FORM_LARGE] == large);
    CHECK(found.kinds[WSMOD_FORM_SMALL] == WSMOD_NO_KIND && found.any != WSMOD_NO_KIND);
    CHECK(wsmod_kind_list_find(&g_list, u"Art\\Bush.m3", 0).any == WSMOD_NO_KIND);
}

/// Without room in a form a kind gets a coarser one; the one it has already goes before a new one of that.
static void test_full() {
    begin();
    bool is_new;
    for (uint32_t i = 0; i < WSMOD_LARGE_KINDS; i++) {
        const uint32_t kind = choose(name_of(i), 0, WSMOD_FORM_LARGE, &is_new);
        CHECK(is_new && wsmod_form_of_kind(kind) == WSMOD_FORM_LARGE);
        g_used[kind] = true;
    }
    CHECK(!g_list.full[WSMOD_FORM_LARGE]);
    const uint32_t kind = choose(name_of(1000), 0, WSMOD_FORM_LARGE, &is_new);
    CHECK(is_new && wsmod_form_of_kind(kind) == WSMOD_FORM_PICTURE && g_list.full[WSMOD_FORM_LARGE]);
    CHECK(choose(name_of(1000), 0, WSMOD_FORM_LARGE, &is_new) == kind && !is_new);
    CHECK(choose(name_of(3), 0, WSMOD_FORM_LARGE, &is_new) == WSMOD_FORM_ROOMS[WSMOD_FORM_LARGE].first_kind + 3);
}

/// The last places of a finer form are for models that can have no coarser one: the others get that.
static void test_kept() {
    begin();
    bool is_new;
    const WSModFormRoom* room = &WSMOD_FORM_ROOMS[WSMOD_FORM_FINE];
    CHECK(room->kept > 0 && room->kept < room->kinds);
    for (uint32_t i = 0; i < room->kinds; i++) {
        const WSModKindsFound found = wsmod_kind_list_find(&g_list, name_of(i), 0);
        const uint32_t kind = wsmod_kind_list_choose(&g_list, &found, WSMOD_FORM_FINE, WSMOD_FORM_SIMPLE, used,
                                                     &is_new);
        const bool fits = i < room->kinds - room->kept;
        CHECK(is_new && wsmod_form_of_kind(kind) == (fits ? WSMOD_FORM_FINE : WSMOD_FORM_SIMPLE));
        CHECK(g_list.full[WSMOD_FORM_FINE] == !fits);
        wsmod_kind_list_put(&g_list, kind, name_of(i), 0, &FACTS);
        g_used[kind] = true;
    }
    for (uint32_t i = 0; i < room->kept; i++) {
        const uint32_t kind = choose(name_of(2000 + i), 0, WSMOD_FORM_FINE, &is_new);
        CHECK(is_new && wsmod_form_of_kind(kind) == WSMOD_FORM_FINE);
        g_used[kind] = true;
    }
    // once enough of them are free again there is room for the others too
    const WSModKindsFound none = wsmod_kind_list_find(&g_list, name_of(3000), 0);
    for (uint32_t i = 0; i <= room->kept; i++) {
        CHECK(wsmod_form_of_kind(wsmod_kind_list_choose(&g_list, &none, WSMOD_FORM_FINE, WSMOD_FORM_SIMPLE, used,
                                                        &is_new)) == WSMOD_FORM_SIMPLE);
        g_used[room->first_kind + i] = false;
    }
    CHECK(wsmod_form_of_kind(wsmod_kind_list_choose(&g_list, &none, WSMOD_FORM_FINE, WSMOD_FORM_SIMPLE, used,
                                                    &is_new)) == WSMOD_FORM_FINE);
}

/// The number that goes to another kind is of the one that has no object and has not come up for longest.
static void test_oldest() {
    begin();
    bool is_new;
    for (uint32_t i = 0; i < WSMOD_SMALL_KINDS; i++) {
        g_used[choose(name_of(i), 0, WSMOD_FORM_SMALL, &is_new)] = true;
    }
    CHECK(choose(name_of(2000), 0, WSMOD_FORM_SMALL, &is_new) == WSMOD_NO_KIND && !is_new);
    CHECK(g_list.full[WSMOD_FORM_SMALL]);
    const uint32_t first = WSMOD_FORM_ROOMS[WSMOD_FORM_SMALL].first_kind;
    g_used[first + 4] = false;
    g_used[first + 9] = false;
    CHECK(choose(name_of(4), 0, WSMOD_FORM_SMALL, &is_new) == first + 4 && !is_new); // it came up again
    CHECK(choose(name_of(2000), 0, WSMOD_FORM_SMALL, &is_new) == first + 9 && is_new);
    CHECK(wsmod_kind_list_find(&g_list, name_of(9), 0).any == WSMOD_NO_KIND);
    CHECK(wsmod_kind_list_find(&g_list, name_of(2000), 0).any == first + 9);
    CHECK(g_list.counts[WSMOD_FORM_SMALL] == WSMOD_SMALL_KINDS);
}

/// A name as long as there is room for keeps its end.
static void test_long_name() {
    begin();
    static uint16_t name[WSMOD_MODEL_NAME_MAX];
    for (size_t i = 0; i + 1 < WSMOD_MODEL_NAME_MAX; i++) {
        name[i] = 'n';
    }
    bool is_new;
    const uint32_t kind = choose(name, 0, WSMOD_FORM_SIMPLE, &is_new);
    CHECK(g_list.names[kind][WSMOD_MODEL_NAME_MAX - 1] == 0 && choose(name, 0, WSMOD_FORM_SIMPLE, &is_new) == kind);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_find();
    test_full();
    test_kept();
    test_oldest();
    test_long_name();
    return check_report();
}
