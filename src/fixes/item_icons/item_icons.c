// item_icons.c - the hook on the game's function that gives an item its icon (see item_icons.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "item_icons.h"

#include "close_match_icons.h"
#include "correct_icons.h"

#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

/// The function's start, up to where it looks for the item's sound; it reads the item's look there (+0x184).
static constexpr uint32_t FINISH_RVA = 0x444f60;
static constexpr uint8_t FINISH_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7c,
        0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xec, 0x20, 0x41, 0x8b, 0x68, 0x28, 0x49, 0x8b, 0xf8, 0x48, 0x8b, 0xda,
        0x4c, 0x8b, 0xf1, 0x48, 0x85, 0xd2, 0x0f, 0x84, 0xf6, 0x00, 0x00, 0x00, 0x41, 0x8b, 0x80, 0xb0, 0x00, 0x00,
        0x00, 0x8b, 0xaa, 0x84, 0x01, 0x00, 0x00,
    };

/// Where it writes the icon's name, from ItemDisplaySourceEntry, into the item (+0x1e8).
static constexpr uint32_t WRITE_RVA = 0x44507a;
static constexpr uint8_t WRITE_BYTES[] = {0x48, 0x03, 0xf1, 0x48, 0x89, 0xb3, 0xe8, 0x01, 0x00, 0x00};

/// What is used of what the game keeps of an item.
typedef struct {
    uint8_t unused_000[0x184];
    uint32_t display; ///< Its look: a row of ItemDisplay, from whichever table; 0 for none.
    uint8_t unused_188[0x60];
    const char16_t* icon; ///< The icon's name, in the game's memory for its tables, which it does not free by this.
} ItemInfo;

static_assert(offsetof(ItemInfo, display) == 0x184 && offsetof(ItemInfo, icon) == 0x1e8);

/// FUN_140444f60: gives an item its sounds and its icon.
///
/// @param items  The game's items.
/// @param info   What it keeps of the item; nullptr to only load the item's look.
/// @param row    The item's row in Item2.
/// @return 0.
typedef uint64_t FinishItem(void* items, ItemInfo* info, const void* row);

static FinishItem finish_item_detour;
static FinishItem* g_real_finish_item;
static atomic_bool g_said; ///< An icon was changed, and logged.

/// Replacement for FUN_140444f60 (see FinishItem): the game's own, then a better icon.
///
/// @param items  Passed through.
/// @param info   What the game keeps of the item.
/// @param row    Passed through.
/// @return What the game's returns.
static uint64_t finish_item_detour(void* items, ItemInfo* info, const void* row) {
    const uint64_t result = g_real_finish_item(items, info, row);
    if (info == nullptr) {
        return result;
    }
    const char16_t* better = wsmod_item_icons_correct(info->display, info->icon);
    if (better == nullptr) {
        better = wsmod_item_icons_close_match(info->display, info->icon);
    }
    if (better != nullptr) {
        info->icon = better;
        if (!atomic_exchange_explicit(&g_said, true, memory_order_relaxed)) {
            wsmod_log("item_icons: gave the first item a better icon (look %u)", info->display);
        }
    }
    return result;
}

/// Checks the game's code, then hooks it.
///
/// @param settings  Not read: the feature has no settings of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    if (!wsmod_game_image_matches(FINISH_RVA, FINISH_BYTES, sizeof FINISH_BYTES) ||
        !wsmod_game_image_matches(WRITE_RVA, WRITE_BYTES, sizeof WRITE_BYTES)) {
        wsmod_log("item_icons: the code that gives items their icons is not the build this knows, nothing changed");
        return;
    }
    if (!wsmod_hook_install(FINISH_RVA, (void*)finish_item_detour, (void**)&g_real_finish_item)) {
        wsmod_log("item_icons: hooking the code that gives items their icons failed, nothing changed");
        return;
    }
    wsmod_log("item_icons: gear has the icon that shows it, or one of the same kind, where the game has one");
}

const WSModFeature wsmod_item_icons_feature = {
        .name = "item_icons",
        .enabled_by_default = true,
        .description =
        "# On by default. Many helmets, and some other armor and weapons, have the icon of something else: a gas mask\n"
        "# that of a helmet with a visor. This gives them the game's icon that shows them, where there is one that\n"
        "# clearly does, or else one of the same kind of thing. What is worn looks as before.\n",
        .default_settings = nullptr,
        .diagnostics_settings = nullptr,
        .keys = nullptr,
        .apply = apply,
    };
