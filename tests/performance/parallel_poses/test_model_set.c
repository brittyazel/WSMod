// test_model_set.c - host unit tests of `parallel_poses`' `model_set`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/parallel_poses/model_set.h"

#include <stdint.h>

static WSModModelSet g_set;

/// A model's address: 16-byte aligned like the game's, spread out. It is never read.
///
/// @param i  Which model.
/// @return The address.
static const void* model(const size_t i) {
    const uintptr_t address = 0x7ff600000000u + i * 0x5f0;
    return (const void*)address;
}

/// A zeroed set is empty, an added model is found with its value and not added twice, and 599 models are all found.
static void test_add_find() {
    uint32_t value = 0;
    CHECK(!wsmod_model_set_find(&g_set, model(1), &value)); // zeroed: empty
    CHECK(wsmod_model_set_add(&g_set, model(1), 7));
    CHECK(!wsmod_model_set_add(&g_set, model(1), 8)); // there already
    CHECK(wsmod_model_set_find(&g_set, model(1), &value) && value == 7);
    CHECK(!wsmod_model_set_find(&g_set, model(2), nullptr));
    for (uint32_t i = 2; i < 600; i++) {
        CHECK(wsmod_model_set_add(&g_set, model(i), i));
    }
    bool all = true;
    for (uint32_t i = 2; i < 600; i++) {
        all = all && wsmod_model_set_find(&g_set, model(i), &value) && value == i;
    }
    CHECK(all);
    CHECK(g_set.count == 599);
}

/// Emptying the set forgets every model, also when the mark wraps past its largest value.
static void test_clear() {
    wsmod_model_set_clear(&g_set);
    CHECK(g_set.count == 0);
    CHECK(!wsmod_model_set_find(&g_set, model(1), nullptr));
    CHECK(wsmod_model_set_add(&g_set, model(1), 3));
    // the marks going round: a slot from long ago must not look in use
    g_set.mark = UINT32_MAX;
    CHECK(wsmod_model_set_add(&g_set, model(5), 1));
    wsmod_model_set_clear(&g_set);
    CHECK(g_set.mark == 1);
    CHECK(!wsmod_model_set_find(&g_set, model(5), nullptr));
}

/// Adds are refused once half the slots are used, and a lookup of a missing model still ends.
static void test_full() {
    wsmod_model_set_clear(&g_set);
    size_t added = 0;
    for (size_t i = 0; i < WSMOD_MODEL_SET_SLOTS; i++) {
        added += wsmod_model_set_add(&g_set, model(i + 1), 0) ? 1 : 0;
    }
    CHECK(added == WSMOD_MODEL_SET_SLOTS / 2); // refused past half, so every probe ends
    CHECK(!wsmod_model_set_find(&g_set, model(WSMOD_MODEL_SET_SLOTS + 5), nullptr));
}

/// Runs test_add_find, test_clear and test_full, in that order (they share g_set).
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_add_find();
    test_clear();
    test_full();
    return check_report();
}
