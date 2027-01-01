// test_autoloot.c - when autoloot calls the function of the game's key (src/gameplay/autoloot/autoloot.c), on a
// stand-in for the game's world
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/stand_in_log.h"

#include "gameplay/autoloot/autoloot.h"
#include "platform/clock.h"
#include "platform/game/image.h"
#include "platform/game/world.h"
#include "platform/hook.h"
#include "utils/ini.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/// Where the game's functions are, and its pointer to the world.
enum { PIECE_RVA = 0x3a64f0, ASKED_RVA = 0x6f8850, FIND_RVA = 0x3967f0 };

enum { LOOK_RVA = 0x5fdfd0, TAKE_RVA = 0x398400, BAGS_RVA = 0x6d6a80, GROUP_RVA = 0x742450 };

/// The types of loot used here: LootItemType.
enum { STATIC_ITEM = 0, CASH = 2 };

/// The id of the first piece that lies there; the others follow.
enum { FIRST_ID = 700, MOST_PIECES = 8 };

/// What the world has where.
enum { BAG_PLACES = 0xb8 + 0x0c, BAG_ITEMS = 0xb8 + 0x10, CAN_TAKE = 0x66e0, GROUP = 0x6c50, WORLD_BYTES = 0x7000 };

typedef uint64_t LookAtLoot(const void* loot);
typedef uint64_t LookAtPiece(void* unused, const void* unit);
typedef uint64_t IsLootThere(void* lua);

static alignas(16) uint8_t g_world_bytes[WORLD_BYTES];
static uint8_t* g_world;
static uint64_t g_loot_list[8]; ///< Its nodes are at 0x28, the count at 0x30.
/// The nodes: the first stands for the list. Of each, the one above is at 0x08, those below at 0x10 and 0x18, the
/// piece's type at 0x34, and its roll at 0x58.
static uint64_t g_nodes[4][12];
static void* g_bag[4];
static uint32_t g_unknown_rva; ///< Where the game's code is that of another build; 0 for nowhere.
static bool g_hooks_work;
static LookAtLoot* g_detour;
static LookAtPiece* g_look_at_piece;
static IsLootThere* g_is_loot_there;
static bool g_is_raid_loot; ///< The game's look at a raid's loot says yes.
static bool g_is_loot; ///< And so does its look at a piece.
static int g_pieces = 1; ///< How many pieces lie there.
static int g_cash; ///< How many of them, the first, are cash.
static bool g_is_told; ///< Whether the interface was last told of loot, and shows the icon.
static int64_t g_now_ms;
static int g_taken; ///< How often the key's function was called.
static bool g_looked_since; ///< Whether the game's own look came since the last call of the detour.

/// The game's look at its loot, which overwrites the last frame's answer after it.
static uint64_t game_look([[maybe_unused]] const void* loot) {
    g_looked_since = true;
    return g_is_raid_loot ? 1 : 0;
}

/// The game's look at one piece.
static uint64_t game_look_at_piece(void* unused, const void* unit) {
    CHECK(unused == &g_world && unit != nullptr);
    return g_is_loot ? 1 : 0;
}

/// The game's function that finds a piece: only its type is filled in.
static const void* game_find_piece(const void* loot, const uint32_t id) {
    static int32_t piece[4];
    CHECK(loot == g_loot_list);
    CHECK(id >= FIRST_ID && id < FIRST_ID + MOST_PIECES);
    piece[3] = (int)(id - FIRST_ID) < g_cash ? CASH : STATIC_ITEM;
    return piece;
}

/// The game's answer to the interface, which here goes where the Lua state is.
static uint64_t game_is_loot_there(void* lua) {
    uint32_t flag;
    memcpy(&flag, g_world_bytes + CAN_TAKE, sizeof flag);
    *(bool*)lua = flag != 0;
    return 1;
}

/// The game's function of the key.
static void game_take() {
    CHECK(!g_looked_since); // before the game looks again
    uint32_t flag;
    memcpy(&flag, g_world_bytes + CAN_TAKE, sizeof flag);
    CHECK(flag != 0); // or it does nothing
    g_taken++;
}

/// Stands in for platform/game/image's.
bool wsmod_game_image_matches(const uint32_t rva, const void* bytes, const size_t size) {
    CHECK(rva == LOOK_RVA || rva == TAKE_RVA || rva == BAGS_RVA || rva == GROUP_RVA ||
        rva == PIECE_RVA || rva == ASKED_RVA || rva == FIND_RVA);
    CHECK(bytes != nullptr && size >= 16);
    return rva != g_unknown_rva;
}

/// Stands in for platform/game/image's.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, [[maybe_unused]] const size_t length) {
    if (rva == FIND_RVA) {
        return (void*)game_find_piece;
    }
    CHECK(rva == TAKE_RVA);
    return (void*)game_take;
}

/// Stands in for platform/game/world's.
uint8_t* wsmod_world() {
    return g_world;
}

/// Stands in for platform/hook's.
bool wsmod_hook_list_install(const WSModHookList* list, [[maybe_unused]] const char* owner) {
    if (!g_hooks_work) {
        return false;
    }
    CHECK(list->count == 3);
    for (size_t i = 0; i < list->count; i++) {
        const WSModHookTarget* const target = &list->targets[i];
        if (target->rva == LOOK_RVA) {
            g_detour = (LookAtLoot*)target->detour;
            *target->original = (void*)game_look;
        }
        else if (target->rva == PIECE_RVA) {
            g_look_at_piece = (LookAtPiece*)target->detour;
            *target->original = (void*)game_look_at_piece;
        }
        else {
            CHECK(target->rva == ASKED_RVA);
            g_is_loot_there = (IsLootThere*)target->detour;
            *target->original = (void*)game_is_loot_there;
        }
    }
    return true;
}

/// Stands in for platform/clock's.
int64_t wsmod_clock_ticks() {
    return g_now_ms;
}

/// Stands in for platform/clock's.
double wsmod_clock_ms(const int64_t ticks) {
    return (double)ticks;
}

/// Writes a number into the world.
///
/// @param offset  Where.
/// @param value   It.
static void set_number(const size_t offset, const uint32_t value) {
    memcpy(g_world_bytes + offset, &value, sizeof value);
}

/// Writes a pointer into the world.
///
/// @param offset  Where.
/// @param value   It.
static void set_pointer(const size_t offset, const void* value) {
    memcpy(g_world_bytes + offset, &value, sizeof value);
}

/// Runs the feature with a section of settings.
///
/// @param text  The section's lines.
static void run(const char* text) {
    char file[128];
    char error[160];
    snprintf(file, sizeof file, "[autoloot]\n%s", text);
    WSModIni ini;
    const bool is_parsed = wsmod_ini_parse(file, &ini, error, sizeof error);
    CHECK(is_parsed);
    if (is_parsed) {
        const WSModIniSection section = {.ini = &ini, .name = "autoloot"};
        wsmod_autoloot_feature.apply(&section);
        wsmod_ini_free(&ini);
    }
}

/// Does what the game does in a frame: it looks at all loot, then tells the interface if the answer has changed.
static void frame() {
    g_looked_since = false;
    uint64_t flag = g_detour(g_loot_list);
    CHECK(g_looked_since);
    for (int i = 0; i < g_pieces; i++) {
        const uint32_t unit[4] = {0, 0, (uint32_t)(FIRST_ID + i), 0};
        if (g_look_at_piece(&g_world, unit) != 0) {
            flag = 1;
        }
    }
    set_number(CAN_TAKE, (uint32_t)flag);
    g_is_told = flag != 0;
    g_now_ms += 10;
}

/// Asks as the interface does whether there is loot.
///
/// @return The answer.
static bool interface_asks() {
    bool answer = false;
    uint32_t before;
    memcpy(&before, g_world_bytes + CAN_TAKE, sizeof before);
    CHECK(g_is_loot_there(&answer) == 1);
    CHECK(memcmp(&before, g_world_bytes + CAN_TAKE, sizeof before) == 0); // the game goes by it in the next frame
    return answer;
}

/// Lets two seconds go by without loot, then two with it.
///
/// @return How often the key's function was called.
static int taken_in_two_seconds() {
    g_taken = 0;
    for (int i = 0; i < 400; i++) {
        g_is_loot = i >= 200 && g_taken == 0; // it is gone once it is taken
        frame();
    }
    return g_taken;
}

/// A world with a player alone, and one empty place in the bags.
static void set_world_up() {
    static int item;
    memset(g_world_bytes, 0, sizeof g_world_bytes);
    g_world = g_world_bytes;
    for (size_t i = 0; i < sizeof g_bag / sizeof g_bag[0]; i++) {
        g_bag[i] = &item;
    }
    g_bag[3] = nullptr;
    set_number(BAG_PLACES, sizeof g_bag / sizeof g_bag[0]);
    set_pointer(BAG_ITEMS, g_bag);
    memset(g_nodes, 0, sizeof g_nodes);
    g_loot_list[5] = (uintptr_t)g_nodes[0];
    g_loot_list[6] = 1;
}

/// Puts three pieces into the list, one above the two others.
///
/// @param types  Their types.
static void set_list(const int32_t types[3]) {
    g_nodes[0][1] = (uintptr_t)g_nodes[1];
    g_nodes[1][2] = (uintptr_t)g_nodes[2];
    g_nodes[1][3] = (uintptr_t)g_nodes[3];
    for (size_t i = 0; i < 3; i++) {
        memcpy((uint8_t*)g_nodes[i + 1] + 0x34, &types[i], sizeof types[i]);
    }
    g_loot_list[6] = 3;
}

/// Another build in any place, a wrong setting, or a hook that fails, is left alone, and the log says so.
static void test_nothing_changed() {
    static const uint32_t PLACES[] = {LOOK_RVA, PIECE_RVA, ASKED_RVA, FIND_RVA, TAKE_RVA, BAGS_RVA, GROUP_RVA};
    g_hooks_work = true;
    for (size_t i = 0; i < sizeof PLACES / sizeof PLACES[0]; i++) {
        g_unknown_rva = PLACES[i];
        run("");
        CHECK(strstr(stand_in_log_last(), "not the build this knows, nothing changed") != nullptr);
    }
    g_unknown_rva = 0;
    run("in_groups = maybe\n");
    CHECK(strstr(stand_in_log_last(), "rejected, nothing changed") != nullptr);
    g_hooks_work = false;
    run("");
    CHECK(strstr(stand_in_log_last(), "failed, nothing changed") != nullptr);
    CHECK(g_detour == nullptr);
}

/// Alone with room in the bags, loot is taken once.
static void test_alone() {
    set_world_up();
    CHECK(taken_in_two_seconds() == 1);
    g_world = nullptr; // between worlds
    CHECK(taken_in_two_seconds() == 0);
}

/// With full bags nothing is taken, until there is room.
static void test_full_bags() {
    set_world_up();
    void* const item = g_bag[0];
    g_bag[3] = item;
    stand_in_log_clear();
    CHECK(taken_in_two_seconds() == 0);
    CHECK(strstr(stand_in_log_all(), "the bags have no room for all items") != nullptr);
    g_bag[0] = nullptr;
    CHECK(taken_in_two_seconds() == 1);
    set_number(BAG_PLACES, 0); // none yet, as while the character loads
    set_pointer(BAG_ITEMS, nullptr);
    CHECK(taken_in_two_seconds() == 0);
}

/// The key takes all at once, so there has to be a place for each item, but none for cash.
static void test_room_for_all() {
    set_world_up();
    void* const item = g_bag[0];
    g_pieces = 3; // and one empty place
    CHECK(taken_in_two_seconds() == 0);
    g_bag[0] = nullptr;
    CHECK(taken_in_two_seconds() == 0);
    g_bag[2] = nullptr;
    CHECK(taken_in_two_seconds() == 1);
    g_bag[0] = item;
    g_cash = 1;
    CHECK(taken_in_two_seconds() == 1);
    g_bag[2] = item;
    CHECK(taken_in_two_seconds() == 0);
    g_cash = 3;
    g_bag[3] = item; // no place, but only cash
    CHECK(taken_in_two_seconds() == 1);
    g_pieces = 1;
    g_cash = 0;
}

/// Lets a second go by with new loot that is there at any distance.
///
/// @return Whether the key's function was called.
static bool takes_far_loot() {
    g_loot_list[6]++;
    frame(); // what was counted in the frame before still stands in this one
    g_taken = 0;
    for (int i = 0; i < 100; i++) {
        frame();
    }
    return g_taken > 0;
}

/// In an instance the game says yes to loot at any distance: that needs room too, but once for each piece.
static void test_far_loot() {
    static const int32_t ITEMS[3] = {STATIC_ITEM, STATIC_ITEM, STATIC_ITEM};
    static const int32_t ONE_ITEM[3] = {CASH, CASH, STATIC_ITEM};
    static const int32_t NO_ITEM[3] = {CASH, CASH, CASH};
    static const uint64_t OPEN_ROLL[2] = {0, 1};
    static const uint64_t DONE_ROLL[2] = {0, 2};
    set_world_up();
    void* const item = g_bag[0];
    g_is_loot = false; // nothing lies near
    g_is_raid_loot = true;
    set_list(ITEMS);
    CHECK(!takes_far_loot()); // three, and one empty place
    g_nodes[1][11] = (uintptr_t)OPEN_ROLL;
    g_nodes[2][11] = (uintptr_t)OPEN_ROLL;
    CHECK(takes_far_loot()); // one
    g_nodes[1][11] = (uintptr_t)DONE_ROLL;
    CHECK(!takes_far_loot()); // two
    g_bag[0] = nullptr;
    CHECK(takes_far_loot());
    g_nodes[1][11] = 0;
    g_nodes[2][11] = 0;
    g_bag[1] = nullptr;
    g_is_loot = true; // all three lie near, and are not counted again
    g_pieces = 3;
    CHECK(takes_far_loot());
    g_is_loot = false;
    g_pieces = 1;
    g_bag[0] = item;
    g_bag[1] = item;
    set_list(ONE_ITEM);
    CHECK(takes_far_loot());
    g_bag[3] = item;
    CHECK(!takes_far_loot());
    set_list(NO_ITEM);
    CHECK(takes_far_loot()); // which needs no place
    g_is_raid_loot = false;
}

/// Lets frames go by with loot there.
///
/// @param count  How many.
/// @return In how many of them the icon was shown.
static int shown_in_frames(const int count) {
    int shown = 0;
    for (int i = 0; i < count; i++) {
        frame();
        shown += g_is_told ? 1 : 0;
        CHECK(interface_asks()); // the interface that asks is always told
    }
    return shown;
}

/// The icon does not come up for loot that is taken, of either kind, but for what stays, and with full bags.
static void test_icon() {
    static const int32_t ONE_ITEM[3] = {STATIC_ITEM, CASH, CASH};
    set_world_up();
    set_list(ONE_ITEM);
    void* const item = g_bag[0];
    bool* const kinds[] = {&g_is_loot, &g_is_raid_loot};
    for (size_t i = 0; i < sizeof kinds / sizeof kinds[0]; i++) {
        g_is_loot = false;
        g_is_raid_loot = false;
        frame();
        frame();
        CHECK(!g_is_told && !interface_asks());
        *kinds[i] = true;
        CHECK(shown_in_frames(300) == 0);
        const int shown = shown_in_frames(200); // from the third try on, at 3.5 s
        CHECK(shown > 140 && shown < 155);
        CHECK(shown_in_frames(4000) == 4000);
        g_loot_list[6]++; // new loot beside it
        CHECK(shown_in_frames(300) == 0);
        g_is_loot = true;
        g_bag[3] = item; // the bags fill up
        CHECK(shown_in_frames(100) >= 99); // from the frame on after the items were seen
        g_bag[3] = nullptr;
        CHECK(shown_in_frames(100) == 0);
    }
    g_is_raid_loot = false;
    g_is_loot = true;
    set_pointer(GROUP, g_bag); // a group is left alone
    CHECK(shown_in_frames(100) == 100);
    g_is_loot = false;
}

/// In a group only if the setting says so.
static void test_group() {
    set_world_up();
    set_pointer(GROUP, g_bag);
    CHECK(taken_in_two_seconds() == 0);
    run("in_groups = yes\n");
    CHECK(strstr(stand_in_log_last(), "in groups too") != nullptr);
    CHECK(taken_in_two_seconds() == 1);
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    CHECK(!wsmod_autoloot_feature.enabled_by_default);
    test_nothing_changed();
    g_hooks_work = true;
    run("");
    CHECK(strstr(stand_in_log_last(), "but not in a group") != nullptr);
    CHECK(g_detour != nullptr);
    if (g_detour != nullptr) {
        test_alone();
        test_full_bags();
        test_room_for_all();
        test_far_loot();
        test_icon();
        test_group();
    }
    return check_report();
}
