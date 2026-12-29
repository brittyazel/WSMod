// test_pass_items.c - host unit tests of `shadows`' `pass_items`, on a chain of items in plain memory
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/shadows/pass_items.h"
#include "platform/game/render_sort.h"

#include <string.h>

static constexpr size_t ITEMS = 8;
static uint8_t g_item[ITEMS][0x60];
static uint8_t g_before[ITEMS][0x60];
static uint8_t g_model[5][0x4d0]; ///< 0 and 1 bodies, 2 attached to 0, 3 attached to 2, 4 scenery.
static uint8_t g_renderer[2][8];
static uint8_t g_handler[3][0x18]; ///< 0 the models', 1 another draw's, 2 the models' of another renderer.
static uint8_t g_methods[2][0x20];
static uint8_t* g_head; ///< Where the chain starts.
static int g_draw;
static int g_other_draw;

/// Stores a pointer.
///
/// @param at       Where.
/// @param pointer  It.
static void put(uint8_t* at, const void* pointer) {
    memcpy(at, &pointer, sizeof pointer);
}

/// Links items into the chain in this order, both ways, as the game's sort does.
///
/// @param items  The items.
/// @param count  How many.
static void link_chain(uint8_t* const* items, const size_t count) {
    uint8_t* at = (uint8_t*)&g_head;
    for (size_t i = 0; i < count; i++) {
        put(at, items[i]);
        put(items[i] + WSMOD_RENDER_ITEM_LINK, at);
        at = items[i] + WSMOD_RENDER_ITEM_NEXT;
    }
    put(at, nullptr);
}

/// Sorts the chain another way around, as a run of it may.
static void turn_around() {
    uint8_t* items[ITEMS];
    size_t count = 0;
    for (uint8_t* item = g_head; item && count < ITEMS; count++) {
        items[ITEMS - 1 - count] = item;
        memcpy(&item, item + WSMOD_RENDER_ITEM_NEXT, sizeof item);
    }
    link_chain(items + ITEMS - count, count);
}

/// Empties the chain as the game does once the pass is drawn: the first item taken off through its link, until there is
/// none.
///
/// @return How many were taken off; more than ITEMS if it would never end.
static size_t empty_chain() {
    size_t taken = 0;
    while (g_head && taken <= ITEMS) {
        uint8_t* item = g_head;
        uint8_t* link;
        uint8_t* next;
        memcpy(&link, item + WSMOD_RENDER_ITEM_LINK, sizeof link);
        memcpy(&next, item + WSMOD_RENDER_ITEM_NEXT, sizeof next);
        if (link) {
            put(link, next);
        }
        if (next) {
            put(next + WSMOD_RENDER_ITEM_LINK, link);
        }
        put(item + WSMOD_RENDER_ITEM_LINK, nullptr);
        put(item + WSMOD_RENDER_ITEM_NEXT, nullptr);
        taken++;
    }
    return taken;
}

/// Makes the chain, from g_head: which model, handler, and mask each item has.
static void make_chain() {
    static const int MODELS[ITEMS] = {4, 0, 2, 1, 3, 0, 0, 1};
    static const int HANDLERS[ITEMS] = {0, 0, 0, 0, 0, 1, 2, 0};
    static const uint32_t MASKS[ITEMS] = {1, 1, 3, 1, 1, 1, 1, 4};
    memset(g_item, 0, sizeof g_item);
    memset(g_model, 0, sizeof g_model);
    put(g_model[2] + 0x4c0, g_model[0]);
    put(g_model[3] + 0x4c0, g_model[2]);
    put(g_methods[0] + 0x18, &g_draw);
    put(g_methods[1] + 0x18, &g_other_draw);
    for (int i = 0; i < 3; i++) {
        put(g_handler[i], g_methods[i == 1 ? 1 : 0]);
        put(g_handler[i] + 0x10, g_renderer[i == 2 ? 1 : 0]);
    }
    uint8_t* order[ITEMS];
    for (size_t i = 0; i < ITEMS; i++) {
        memcpy(g_item[i] + WSMOD_RENDER_ITEM_MASK, &MASKS[i], 4);
        put(g_item[i] + WSMOD_RENDER_ITEM_HANDLER, g_handler[HANDLERS[i]]);
        put(g_item[i] + WSMOD_RENDER_ITEM_MODEL, g_model[MODELS[i]]);
        order[i] = g_item[i];
    }
    link_chain(order, ITEMS);
    memcpy(g_before, g_item, sizeof g_before);
}

/// What a run of the chain draws, as the game's runner walks it.
///
/// @param first  The first item.
/// @param mask   Which items.
/// @return A bit for each item drawn.
static unsigned drawn(const uint8_t* first, const uint32_t mask) {
    unsigned bits = 0;
    for (const uint8_t* item = first; item;) {
        uint32_t item_mask;
        memcpy(&item_mask, item + WSMOD_RENDER_ITEM_MASK, 4);
        if (item_mask & mask) {
            bits |= 1u << ((size_t)(item - g_item[0]) / sizeof g_item[0]);
        }
        memcpy(&item, item + WSMOD_RENDER_ITEM_NEXT, sizeof item);
    }
    return bits;
}

/// The wanted bodies' items, and those of what is attached to them, leave the first run and are the second; one wanted
/// in both is in both; then everything is as it was, even if the second run sorted its items, and the game can empty
/// the chain. Items of other draws, renderers, or passes are never touched.
static void test_split() {
    static WSModPassItems items;
    make_chain();
    const WSModPassItemsModel body = {.model = g_model[0], .only_later = true};
    const WSModPassItemsModel both = {.model = g_model[1], .only_later = false};
    items.models[0] = body;
    items.models[1] = both;
    items.model_count = 2;
    CHECK(drawn(g_head, 3) == 0b01111111);
    wsmod_pass_items_take(&items, &g_head, 3, &g_draw);
    CHECK(items.item_count == 4 && items.renderer == g_renderer[0]);
    CHECK(drawn(g_head, 3) == 0b01101001);
    wsmod_pass_items_only(&items, &g_head);
    CHECK(drawn(g_head, 3) == 0b00011110);
    turn_around();
    CHECK(drawn(g_head, 3) == 0b00011110);
    wsmod_pass_items_put_back(&items, &g_head);
    CHECK(g_head == g_item[0] && memcmp(g_item, g_before, sizeof g_item) == 0 && items.item_count == 0);
    CHECK(empty_chain() == ITEMS);
}

/// Every item wanted, and drawn only later, as when the characters alone are rendered: the first is one of them too.
static void test_all() {
    static WSModPassItems items;
    make_chain();
    const int bodies[3] = {0, 1, 4};
    for (int i = 0; i < 3; i++) {
        const WSModPassItemsModel body = {.model = g_model[bodies[i]], .only_later = true};
        items.models[i] = body;
    }
    items.model_count = 3;
    wsmod_pass_items_take(&items, &g_head, 0xffffffffu, &g_draw);
    CHECK(items.item_count == 6);
    wsmod_pass_items_only(&items, &g_head);
    turn_around();
    wsmod_pass_items_put_back(&items, &g_head);
    CHECK(g_head == g_item[0] && memcmp(g_item, g_before, sizeof g_item) == 0);
    CHECK(empty_chain() == ITEMS);
}

/// Items left out of a run and given back at once, with others taken out before: those stay out, and the rest is as it
/// was.
static void test_give_back() {
    static WSModPassItems items;
    static WSModPassItems farther;
    make_chain();
    const WSModPassItemsModel body = {.model = g_model[0], .only_later = true};
    const WSModPassItemsModel other = {.model = g_model[1], .only_later = true};
    items.models[0] = body;
    items.model_count = 1;
    farther.models[0] = body;
    farther.models[1] = other;
    farther.model_count = 2;
    wsmod_pass_items_take(&items, &g_head, 3, &g_draw);
    CHECK(drawn(g_head, 3) == 0b01101001);
    wsmod_pass_items_take(&farther, &g_head, 3, &g_draw);
    CHECK(farther.item_count == 1 && drawn(g_head, 3) == 0b01100001);
    wsmod_pass_items_give_back(&farther);
    CHECK(farther.item_count == 0 && drawn(g_head, 3) == 0b01101001);
    wsmod_pass_items_give_back(&farther); // none noted: nothing done
    wsmod_pass_items_only(&items, &g_head);
    CHECK(drawn(g_head, 3) == 0b00010110);
    wsmod_pass_items_put_back(&items, &g_head);
    CHECK(g_head == g_item[0] && memcmp(g_item, g_before, sizeof g_item) == 0);
}

/// Nothing wanted, nothing changed, but the renderer of the pass's models is known; and an empty chain has none.
static void test_nothing() {
    static WSModPassItems items;
    make_chain();
    wsmod_pass_items_take(&items, &g_head, 0xffffffffu, &g_draw);
    CHECK(items.item_count == 0 && items.renderer == g_renderer[0] && memcmp(g_item, g_before, sizeof g_item) == 0);
    const WSModPassItemsModel scenery = {.model = g_model[4], .only_later = true};
    items.models[0] = scenery;
    items.model_count = 1;
    uint8_t* empty = nullptr;
    wsmod_pass_items_take(&items, &empty, 1, &g_draw);
    CHECK(items.item_count == 0 && !items.renderer);
    // the first item of all taken out: the chain starts elsewhere, and is put back
    wsmod_pass_items_take(&items, &g_head, 1, &g_draw);
    wsmod_pass_items_only(&items, &g_head);
    CHECK(drawn(g_head, 1) == 0b1);
    wsmod_pass_items_put_back(&items, &g_head);
    CHECK(g_head == g_item[0] && memcmp(g_item, g_before, sizeof g_item) == 0);
}

/// Items past the room there is stay in the first run, and it is said that there were some.
static void test_full() {
    static WSModPassItems items;
    static uint8_t many[WSMOD_PASS_ITEMS_MAX + 1][0x60];
    static uint8_t* order[WSMOD_PASS_ITEMS_MAX + 1];
    make_chain();
    for (size_t i = 0; i < WSMOD_PASS_ITEMS_MAX + 1; i++) {
        memcpy(many[i], g_item[1], sizeof many[i]); // one of the first body's
        order[i] = many[i];
    }
    const WSModPassItemsModel body = {.model = g_model[0], .only_later = true};
    items.models[0] = body;
    items.model_count = 1;
    link_chain(order, WSMOD_PASS_ITEMS_MAX);
    wsmod_pass_items_take(&items, &g_head, 1, &g_draw);
    CHECK(items.item_count == WSMOD_PASS_ITEMS_MAX && !items.full);
    wsmod_pass_items_give_back(&items);
    link_chain(order, WSMOD_PASS_ITEMS_MAX + 1);
    wsmod_pass_items_take(&items, &g_head, 1, &g_draw);
    uint32_t last_mask;
    memcpy(&last_mask, many[WSMOD_PASS_ITEMS_MAX] + WSMOD_RENDER_ITEM_MASK, sizeof last_mask);
    CHECK(items.item_count == WSMOD_PASS_ITEMS_MAX && items.full && last_mask == 1);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_split();
    test_give_back();
    test_all();
    test_nothing();
    test_full();
    return check_report();
}
