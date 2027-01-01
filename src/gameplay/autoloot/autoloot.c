// autoloot.c - the hook that asks for the loot (see autoloot.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "autoloot.h"

#include "loot_pace.h"
#include "options.h"

#include "../../platform/clock.h"
#include "../../platform/game/image.h"
#include "../../platform/game/world.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <stddef.h>
#include <stdint.h>

/// The start of the game's look at its loot.
static constexpr uint32_t LOOK_RVA = 0x5fdfd0;
static constexpr uint8_t LOOK_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x18, 0x55, 0x48, 0x83, 0xec, 0x20, 0x8b, 0x05, 0xa0, 0x55, 0x7c, 0x00,
        0x48, 0x8b, 0xe9, 0xa8, 0x01, 0x75, 0x13, 0x83, 0xc8, 0x01, 0xc7, 0x05, 0x98, 0x55, 0x7c, 0x00,
    };

/// The start of its look at one piece that lies there.
static constexpr uint32_t PIECE_RVA = 0x3a64f0;
static constexpr uint8_t PIECE_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0x3d, 0x97, 0xf3, 0x8b,
        0x00, 0x48, 0x8b, 0xda, 0x48, 0x85, 0xd2, 0x74, 0x74, 0x48, 0x8b, 0x47, 0x78, 0x48, 0x3b, 0xd0,
    };

/// The interface's CanVacuum.
static constexpr uint32_t ASKED_RVA = 0x6f8850;
static constexpr uint8_t ASKED_BYTES[] = {
        0x4c, 0x8b, 0x41, 0x10, 0x48, 0x8b, 0x05, 0x3d, 0xd0, 0x56, 0x00, 0x33, 0xd2, 0x39, 0x90, 0xe0,
        0x66, 0x00, 0x00, 0x41, 0xc7, 0x40, 0x08, 0x01, 0x00, 0x00, 0x00, 0xb8, 0x01, 0x00, 0x00, 0x00,
    };

/// The function of the key, up to where it has looked at the player and at whether there is loot.
static constexpr uint32_t TAKE_RVA = 0x398400;
static constexpr uint8_t TAKE_BYTES[] = {
        0x48, 0x89, 0x4c, 0x24, 0x08, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0x1d, 0x87, 0xd4, 0x8c, 0x00, 0x48,
        0x8b, 0x43, 0x78, 0x48, 0x85, 0xc0, 0x74, 0x50, 0x83, 0xb8, 0x50, 0x02, 0x00, 0x00, 0x00, 0x75, 0x47, 0x83,
        0xbb, 0xe0, 0x66, 0x00, 0x00, 0x00, 0x74, 0x3e,
    };

/// Where the interface's GetTotalEmptyBagSlots finds the bags and counts their empty places.
static constexpr uint32_t BAGS_RVA = 0x6d6a80;
static constexpr uint8_t BAGS_BYTES[] = {
        0x48, 0x8b, 0x0d, 0x11, 0xee, 0x58, 0x00, 0x48, 0x81, 0xc1, 0xa0, 0x00, 0x00, 0x00, 0x85, 0xd2, 0x74, 0x1d,
        0xff, 0xca, 0x74, 0x15, 0xff, 0xca, 0x74, 0x0b, 0x83, 0xfa, 0x08, 0x75, 0x0c, 0x48, 0x83, 0xc1, 0x48, 0xeb,
        0x0a, 0x48, 0x83, 0xc1, 0x30, 0xeb, 0x04, 0x48, 0x83, 0xc1, 0x18, 0x8b, 0x41, 0x0c, 0x85, 0xc0, 0x74, 0x1c,
        0x48, 0x8b, 0x49, 0x10, 0x8b, 0xd0, 0x0f, 0x1f, 0x40, 0x00, 0x48, 0x83, 0x39, 0x00,
    };

/// The interface's InGroup.
static constexpr uint32_t GROUP_RVA = 0x742450;
static constexpr uint8_t GROUP_BYTES[] = {
        0x4c, 0x8b, 0x41, 0x10, 0x48, 0x8b, 0x05, 0x3d, 0x34, 0x52, 0x00, 0x33, 0xd2, 0x48, 0x39, 0x90,
        0x50, 0x6c, 0x00, 0x00, 0x41, 0xc7, 0x40, 0x08, 0x01, 0x00, 0x00, 0x00, 0xb8, 0x01, 0x00, 0x00,
    };

/// The function that finds a piece in the list of loot.
static constexpr uint32_t FIND_RVA = 0x3967f0;
static constexpr uint8_t FIND_BYTES[] = {
        0x4c, 0x8b, 0x49, 0x28, 0x4d, 0x8b, 0xc1, 0x49, 0x8b, 0x41, 0x08, 0x48, 0x85, 0xc0, 0x74, 0x17,
        0x39, 0x50, 0x20, 0x72, 0x09, 0x4c, 0x8b, 0xc0, 0x48, 0x8b, 0x40, 0x10, 0xeb, 0x04, 0x48, 0x8b,
    };

static constexpr int32_t TYPE_ITEM = 0; ///< LootItemType StaticItem: what goes into the bags. Cash, say, does not.

/// What is used of the game's world.
typedef struct {
    uint8_t unused_0[0xb8 + 0x0c];
    uint32_t bag_places; ///< How many places the bags have.
    void* const* bag_items; ///< What is in each; nullptr for nothing.
    uint8_t unused_1[0x66e0 - 0xd0];
    int32_t can_take; ///< Whether there is loot that the key would take.
    uint8_t unused_2[0x6c50 - 0x66e4];
    const void* group; ///< The player's group or raid; nullptr if there is none.
} World;

static_assert(offsetof(World, bag_places) == 0xc4 && offsetof(World, bag_items) == 0xc8);
static_assert(offsetof(World, can_take) == 0x66e0 && offsetof(World, group) == 0x6c50);

/// What is used of a roll for a piece of loot.
typedef struct {
    uint8_t unused[0x08];
    uint8_t state; ///< ROLL_IS_OPEN: nobody has the piece yet.
} LootRoll;

static constexpr uint8_t ROLL_IS_OPEN = 1;

/// What is used of a piece of loot.
typedef struct {
    uint8_t unused_0[0x0c];
    int32_t type; ///< LootItemType
    uint8_t unused_1[0x30 - 0x10];
    const LootRoll* roll; ///< nullptr if there is none for it.
} LootPiece;

/// A piece's place in the list, which is a tree by their ids.
typedef struct LootNode {
    uint8_t unused_0[0x08];
    const struct LootNode* parent; ///< Of the node that stands for the list itself: the top one.
    const struct LootNode* left; ///< nullptr: there is none.
    const struct LootNode* right; ///< The same.
    uint8_t unused_1[0x28 - 0x20];
    LootPiece piece;
} LootNode;

/// What is used of the game's list of loot.
typedef struct {
    uint8_t unused[0x28];
    const LootNode* nodes; ///< The node that stands for the list; it has no piece.
    uint64_t count; ///< How many pieces it holds.
} LootList;

static_assert(offsetof(LootRoll, state) == 0x08 && offsetof(LootPiece, roll) == 0x30);
static_assert(offsetof(LootNode, parent) == 0x08 && offsetof(LootNode, left) == 0x10);
static_assert(offsetof(LootNode, right) == 0x18 && offsetof(LootNode, piece) == 0x28);
static_assert(offsetof(LootList, nodes) == 0x28 && offsetof(LootList, count) == 0x30);

/// What is used of a unit.
typedef struct {
    uint8_t unused[0x08];
    uint32_t id; ///< For loot that lies there, also that of its piece in the list.
} Unit;

static_assert(offsetof(LootPiece, type) == 0x0c && offsetof(Unit, id) == 0x08);

/// FUN_1403967f0: finds a piece in the list of loot.
///
/// @param loot  The list.
/// @param id    The piece's id.
/// @return It, or nullptr.
typedef const LootPiece* FindPiece(const LootList* loot, uint32_t id);

/// FUN_1405fdfd0: tells whether there is loot that can be taken from any distance: in the open world that of a raid's
/// creature, in an instance any. The game calls it once a frame on its main thread, right before it goes through what
/// lies there.
///
/// @param loot  The list of loot.
/// @return 1 if so, else 0.
typedef uint64_t LookAtLoot(const LootList* loot);

/// FUN_1403a64f0: tells whether the key would take one piece of loot. The game calls it for each unit after that, and
/// then tells the interface if the answer for all has changed.
///
/// @param unused  Not read.
/// @param unit    The unit, of any kind.
/// @return 1 if so, else 0.
typedef uint64_t LookAtPiece(void* unused, const Unit* unit);

/// FUN_1406f8850: GameLib.CanVacuum, with which the interface asks whether there is loot.
///
/// @param lua  The Lua state; receives a boolean.
/// @return How many values it gives Lua.
typedef uint64_t IsLootThere(void* lua);

/// FUN_140398400: what the key does. It looks for itself whether the player is alive and there is loot.
typedef void TakeLoot();

static LookAtLoot look_at_loot_detour;
static LookAtPiece look_at_piece_detour;
static IsLootThere is_loot_there_detour;
static LookAtLoot* g_real_look_at_loot;
static LookAtPiece* g_real_look_at_piece;
static IsLootThere* g_real_is_loot_there;
static TakeLoot* g_take_loot;
static FindPiece* g_find_piece;
static WSModAutolootOptions g_options;
static WSModLootPace g_pace;
static bool g_is_there; ///< Whether there was loot to take in the last frame.
static bool g_is_there_now; ///< The same for this frame, as far as the game has looked.
static uint32_t g_items; ///< How many pieces for the bags there were in the last frame.
static uint32_t g_items_now; ///< The same for this frame, as far as the game has looked.
static bool g_all_counted; ///< That has all pieces of the list in it already.
static const LootList* g_loot; ///< The list of loot, in this frame.
static bool g_is_hidden; ///< Whether the game is told that there is none.

/// Tells whether the bags have room for all items that lie around: the key takes them all at once. An item that would
/// go onto a stack is taken to need a place of its own.
///
/// @param world  The game's world.
/// @return True if so.
static bool has_room(const World* world) {
    uint32_t empty = 0;
    for (uint32_t i = 0; i < world->bag_places && empty < g_items; i++) {
        if (world->bag_items[i] == nullptr) {
            empty++;
        }
    }
    return empty >= g_items;
}

/// Tells whether loot may be taken now, if there is any.
///
/// @param world  The game's world.
/// @return True if so.
static bool may_take(const World* world) {
    if (world->group != nullptr && !g_options.in_groups) {
        return false;
    }
    if (has_room(world)) {
        return true;
    }
    static bool said;
    if (!said) {
        said = true;
        wsmod_log("autoloot: the bags have no room for all items around, which are left until there is "
            "(logged once)");
    }
    return false;
}

/// Does what the key does, for which the game has to know of the loot again.
///
/// @param world  The game's world.
static void take_loot(World* world) {
    static bool said;
    if (!said) {
        said = true;
        wsmod_log("autoloot: took the first loot");
    }
    const int32_t shown = world->can_take;
    world->can_take = 1;
    g_take_loot();
    world->can_take = shown;
}

/// Notes one of the game's answers to whether there is loot, and hides it if it is to be.
///
/// @param answer  The answer.
/// @return What the game gets for it.
static uint64_t note(const uint64_t answer) {
    if (answer == 0) {
        return 0;
    }
    g_is_there_now = true;
    return g_is_hidden ? 0 : answer;
}

/// Counts the pieces for the bags at a node of the list and below it, without those that are still rolled for.
///
/// @param node  The node, or nullptr.
/// @return How many.
static uint32_t items_from(const LootNode* node) {
    if (node == nullptr) {
        return 0;
    }
    const LootRoll* const roll = node->piece.roll;
    const bool is_open = roll != nullptr && (roll->state & ROLL_IS_OPEN) != 0;
    const uint32_t here = node->piece.type == TYPE_ITEM && !is_open ? 1 : 0;
    return here + items_from(node->left) + items_from(node->right);
}

/// Replacement for FUN_1405fdfd0 (see LookAtLoot): the first of the looks in a frame. It does not say which pieces it
/// means, so if there are any all items of the list are counted, however far away they are.
///
/// @param loot  The list of loot.
/// @return 1 if there is loot that can be taken from any distance and it is not hidden, else 0.
static uint64_t look_at_loot_detour(const LootList* loot) {
    g_is_there = g_is_there_now;
    g_is_there_now = false;
    g_items = g_items_now;
    g_items_now = 0;
    g_loot = loot;
    g_is_hidden = false;
    World* const world = (World*)wsmod_world();
    if (world != nullptr) {
        const bool may = may_take(world);
        const double now_ms = wsmod_clock_ms(wsmod_clock_ticks());
        if (wsmod_loot_pace(&g_pace, g_is_there && may, loot->count, now_ms)) {
            take_loot(world);
        }
        g_is_hidden = may && wsmod_loot_pace_is_quick(&g_pace);
    }
    const uint64_t answer = g_real_look_at_loot(loot);
    g_all_counted = answer != 0;
    if (g_all_counted) {
        g_items_now = items_from(loot->nodes->parent);
    }
    return note(answer);
}

/// Replacement for FUN_1403a64f0 (see LookAtPiece).
///
/// @param unused  Handed on.
/// @param unit    The unit.
/// @return 1 if the key would take it and it is not hidden, else 0.
static uint64_t look_at_piece_detour(void* unused, const Unit* unit) {
    const uint64_t answer = g_real_look_at_piece(unused, unit);
    if (answer != 0 && g_loot != nullptr && !g_all_counted) {
        const LootPiece* const piece = g_find_piece(g_loot, unit->id);
        if (piece != nullptr && piece->type == TYPE_ITEM) {
            g_items_now++;
        }
    }
    return note(answer);
}

/// Replacement for FUN_1406f8850 (see IsLootThere): the interface that asks is told of hidden loot too.
///
/// @param lua  The Lua state.
/// @return How many values it gives Lua.
static uint64_t is_loot_there_detour(void* lua) {
    World* const world = (World*)wsmod_world();
    if (world == nullptr || !g_is_hidden || !(g_is_there || g_is_there_now)) {
        return g_real_is_loot_there(lua);
    }
    const int32_t shown = world->can_take;
    world->can_take = 1;
    const uint64_t count = g_real_is_loot_there(lua);
    world->can_take = shown;
    return count;
}

/// Reads the settings, checks the game's code, then hooks it.
///
/// @param settings  The [autoloot] section.
static void apply(const WSModIniSection* settings) {
    char error[160];
    if (!wsmod_autoloot_options_read(settings, &g_options, error, sizeof error)) {
        wsmod_log("autoloot: [autoloot] rejected, nothing changed (%s)", error);
        return;
    }
    if (!wsmod_game_image_matches(LOOK_RVA, LOOK_BYTES, sizeof LOOK_BYTES) ||
        !wsmod_game_image_matches(PIECE_RVA, PIECE_BYTES, sizeof PIECE_BYTES) ||
        !wsmod_game_image_matches(ASKED_RVA, ASKED_BYTES, sizeof ASKED_BYTES) ||
        !wsmod_game_image_matches(FIND_RVA, FIND_BYTES, sizeof FIND_BYTES) ||
        !wsmod_game_image_matches(TAKE_RVA, TAKE_BYTES, sizeof TAKE_BYTES) ||
        !wsmod_game_image_matches(BAGS_RVA, BAGS_BYTES, sizeof BAGS_BYTES) ||
        !wsmod_game_image_matches(GROUP_RVA, GROUP_BYTES, sizeof GROUP_BYTES)) {
        wsmod_log("autoloot: the code that takes loot is not the build this knows, nothing changed");
        return;
    }
    g_find_piece = (FindPiece*)wsmod_game_image_rva_to_ptr(FIND_RVA, 1);
    g_take_loot = (TakeLoot*)wsmod_game_image_rva_to_ptr(TAKE_RVA, 1);
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, LOOK_RVA, (void*)look_at_loot_detour, (void**)&g_real_look_at_loot);
    wsmod_hook_list_add(&hooks, PIECE_RVA, (void*)look_at_piece_detour, (void**)&g_real_look_at_piece);
    wsmod_hook_list_add(&hooks, ASKED_RVA, (void*)is_loot_there_detour, (void**)&g_real_is_loot_there);
    if (g_find_piece == nullptr || g_take_loot == nullptr || !wsmod_hook_list_install(&hooks, "autoloot")) {
        wsmod_log("autoloot: hooking the looks at the loot failed, nothing changed");
        return;
    }
    const char* const where = g_options.in_groups ? "in groups too" : "but not in a group";
    wsmod_log("autoloot: takes the loot around the player, %s", where);
}

const WSModFeature wsmod_autoloot_feature = {
        .name = "autoloot",
        .enabled_by_default = false,
        .description = WSMOD_AUTOLOOT_DESCRIPTION,
        .default_settings = WSMOD_AUTOLOOT_DEFAULT_SETTINGS,
        .diagnostics_settings = nullptr,
        .keys = WSMOD_AUTOLOOT_KEYS,
        .apply = apply,
    };
