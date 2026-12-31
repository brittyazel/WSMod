// test_item_icons.c - which icon an item gets with item_icons (src/fixes/item_icons/), and that nothing else of it is
// changed, on a stand-in for the game's function that gives items their icons
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../support/check.h"
#include "../../support/stand_in_log.h"

#include "fixes/item_icons/item_icons.h"
#include "fixes/item_icons/right_icons.h"
#include "platform/game/image.h"
#include "platform/hook.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <uchar.h>

static constexpr uint32_t FINISH_RVA = 0x444f60;

/// Looks: the gas mask, the hood with goggles, the goggles, and a helmet there is no icon for.
enum { GAS_MASK = 4200, HOOD = 4206, GOGGLES = 4236, NOT_LISTED = 4218 };

static constexpr size_t ITEM_BYTES = 0x1f0; ///< As much as the game sets aside for an item.
static constexpr size_t DISPLAY_AT = 0x184;
static constexpr size_t ICON_AT = 0x1e8;

static constexpr uint64_t RESULT = 0x1234;

typedef uint64_t FinishItem(void* items, void* info, const void* row);

static bool g_known_code; ///< Whether the game is the build the feature knows.
static bool g_hooks_work;
static FinishItem* g_detour; ///< What the feature hooked the game's function with.
static int g_calls; ///< Of the game's function.
static int g_items; ///< Its address stands for the game's items.

/// The game's function: the row is the icon's name here.
static uint64_t game_finish_item(void* items, void* info, const void* row) {
    CHECK(items == &g_items);
    g_calls++;
    if (info != nullptr) {
        memcpy((uint8_t*)info + ICON_AT, &row, sizeof row);
    }
    return RESULT;
}

/// As the test says.
bool wsmod_game_image_matches([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const void* bytes,
                              [[maybe_unused]] const size_t size) {
    return g_known_code;
}

/// Keeps the detour, if the test lets it.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    CHECK(rva == FINISH_RVA);
    if (!g_hooks_work) {
        return false;
    }
    g_detour = (FinishItem*)detour;
    *original = (void*)game_finish_item;
    return true;
}

/// Compares two names.
///
/// @param name      One; nullptr is like none.
/// @param expected  The other.
/// @return True if they are the same.
static bool same(const char16_t* name, const char16_t* expected) {
    if (name == nullptr) {
        return false;
    }
    size_t i = 0;
    while (name[i] != 0 && name[i] == expected[i]) {
        i++;
    }
    return name[i] == expected[i];
}

/// A helmet with another's icon gets its own, whether its name says where the icon is or not.
static void test_wrong_icon() {
    static const char16_t* const GAS_MASK_ICON = u"IconSprites:Icon_ItemMisc_Gas_Mask";
    CHECK(same(wsmod_item_icons_right(GAS_MASK, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_05"), GAS_MASK_ICON));
    CHECK(same(wsmod_item_icons_right(GAS_MASK, u"Icon_ItemArmorHead_goggles_0002"), GAS_MASK_ICON));
    CHECK(same(wsmod_item_icons_right(GAS_MASK, u"Icon_ItemArmor_Light_Armor_Shoulders_04"), GAS_MASK_ICON));
    CHECK(same(wsmod_item_icons_right(GAS_MASK, u"Icon_ItemArmorHead_Medium_Armor_019_Head"), GAS_MASK_ICON));
    CHECK(same(wsmod_item_icons_right(HOOD, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_04"),
               u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_02"));
    CHECK(same(wsmod_item_icons_right(8453, u"Icon_ItemArmor_Medium_Armor_Helm_01"),
               u"IconSprites:Icon_ItemArmorHead_Medium_Armor_019_Head")); // the last of four
}

/// Other armor and weapons get theirs too: the last of five looks, a weapon, and boots that show pants. Those keep any
/// icon of boots, and only the pants with stripes get stripes.
static void test_other_gear() {
    CHECK(same(wsmod_item_icons_right(6974, u"Icon_ItemArmorShoulders_shoulder_0002"),
               u"IconSprites:Icon_ItemArmor_Medium_Armor_Shoulders_03"));
    CHECK(same(wsmod_item_icons_right(4559, u"Icon_ItemArmorChest_shirt_0002"),
               u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_02"));
    CHECK(same(wsmod_item_icons_right(3227, u"Icon_ItemWeaponPsyblade_UI_Item_Psyblade_001"),
               u"IconSprites:Icon_ItemWeapon_Psyblade_02"));
    CHECK(same(wsmod_item_icons_right(3609, u"Icon_ItemWeaponClaw_UI_Item_Claws_001"),
               u"IconSprites:Icon_ItemWeapon_Claws_04"));
    CHECK(same(wsmod_item_icons_right(1138, u"Icon_ItemArmor_Medium_Armor_Pants_02"),
               u"IconSprites:Icon_ItemArmorFeet_UI_Item_Focal_Boot_001"));
    CHECK(same(wsmod_item_icons_right(3860, u"Icon_ItemArmorHands_UI_Item_Reflex_Glove_001"),
               u"IconSprites:Icon_ItemArmorLegs_pants_0004"));
    CHECK(wsmod_item_icons_right(1138, u"Icon_ItemArmor_Medium_Armor_Boots_01") == nullptr);
    CHECK(wsmod_item_icons_right(1138, u"Icon_ItemArmorFeet_boot_0002") == nullptr);
    CHECK(same(wsmod_item_icons_right(4184, u"Icon_ItemArmorLegs_pants_0002"),
               u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_03"));
    CHECK(wsmod_item_icons_right(4178, u"Icon_ItemArmorLegs_pants_0002") == nullptr);
}

/// An icon that shows the helmet stays, goggles of any color; so does one made for the item, and that of a helmet that
/// is not in the list, or of nothing.
static void test_left_alone() {
    CHECK(wsmod_item_icons_right(HOOD, u"Icon_ItemArmor_Medium_Armor_Helm_02") == nullptr);
    CHECK(wsmod_item_icons_right(GOGGLES, u"IconSprites:Icon_ItemArmorHead_goggles_0003") == nullptr);
    CHECK(wsmod_item_icons_right(GAS_MASK, u"Icon_ItemArmorHead_Costume_Knight_Head") == nullptr);
    CHECK(wsmod_item_icons_right(NOT_LISTED, u"Icon_ItemArmor_Medium_Armor_Helm_05") == nullptr);
    CHECK(wsmod_item_icons_right(0, u"Icon_ItemArmor_Medium_Armor_Helm_05") == nullptr);
    CHECK(wsmod_item_icons_right(GAS_MASK, u"") == nullptr);
    CHECK(wsmod_item_icons_right(GAS_MASK, nullptr) == nullptr);
}

/// Another build, or a hook that fails, is left alone.
static void test_nothing_changed() {
    g_known_code = false;
    g_hooks_work = true;
    wsmod_item_icons_feature.apply(nullptr);
    CHECK(strstr(stand_in_log_last(), "not the build this knows, nothing changed") != nullptr);
    g_known_code = true;
    g_hooks_work = false;
    wsmod_item_icons_feature.apply(nullptr);
    CHECK(strstr(stand_in_log_last(), "failed, nothing changed") != nullptr);
    CHECK(g_detour == nullptr);
}

/// The item gets its icon after the game's function gave it one, and only that is changed. The game also calls without
/// an item.
static void test_hook() {
    static const char16_t VISOR[] = u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_05";
    alignas(8) uint8_t info[ITEM_BYTES];
    memset(info, 0xa5, sizeof info);
    const uint32_t display = GAS_MASK;
    memcpy(info + DISPLAY_AT, &display, sizeof display);
    uint8_t before[ITEM_BYTES];
    memcpy(before, info, sizeof before);

    g_calls = 0;
    CHECK(g_detour(&g_items, info, VISOR) == RESULT);
    CHECK(g_calls == 1);
    const char16_t* icon;
    memcpy(&icon, info + ICON_AT, sizeof icon);
    CHECK(same(icon, u"IconSprites:Icon_ItemMisc_Gas_Mask"));
    memcpy(before + ICON_AT, &icon, sizeof icon);
    CHECK(memcmp(before, info, sizeof before) == 0);
    CHECK(strstr(stand_in_log_last(), "look 4200") != nullptr);

    CHECK(g_detour(&g_items, nullptr, VISOR) == RESULT);
    CHECK(g_calls == 2);
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_wrong_icon();
    test_other_gear();
    test_left_alone();
    test_nothing_changed();
    g_hooks_work = true;
    wsmod_item_icons_feature.apply(nullptr);
    CHECK(g_detour != nullptr);
    if (g_detour != nullptr) {
        test_hook();
    }
    return check_report();
}
