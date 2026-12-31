// test_item_icons.c - which icon an item gets with item_icons (src/fixes/item_icons/), and that nothing else of it is
// changed, on a stand-in for the game's function that gives items their icons
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../support/check.h"
#include "../../support/stand_in_log.h"

#include "fixes/item_icons/close_match_icons.h"
#include "fixes/item_icons/correct_icons.h"
#include "fixes/item_icons/item_icons.h"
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
    CHECK(same(wsmod_item_icons_correct(GAS_MASK, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_05"), GAS_MASK_ICON));
    CHECK(same(wsmod_item_icons_correct(GAS_MASK, u"Icon_ItemArmorHead_goggles_0002"), GAS_MASK_ICON));
    CHECK(same(wsmod_item_icons_correct(GAS_MASK, u"Icon_ItemArmor_Light_Armor_Shoulders_04"), GAS_MASK_ICON));
    CHECK(same(wsmod_item_icons_correct(GAS_MASK, u"Icon_ItemArmorHead_Medium_Armor_019_Head"), GAS_MASK_ICON));
    CHECK(same(wsmod_item_icons_correct(HOOD, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_04"),
               u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_02"));
    CHECK(same(wsmod_item_icons_correct(8453, u"Icon_ItemArmor_Medium_Armor_Helm_01"),
               u"IconSprites:Icon_ItemArmorHead_Medium_Armor_019_Head")); // the last of four
}

/// Other armor and weapons get theirs too: the last of five looks, a weapon, and boots that show pants. Those keep any
/// icon of boots, and only the pants with stripes get stripes.
static void test_other_gear() {
    CHECK(same(wsmod_item_icons_correct(6974, u"Icon_ItemArmorShoulders_shoulder_0002"),
               u"IconSprites:Icon_ItemArmor_Medium_Armor_Shoulders_03"));
    CHECK(same(wsmod_item_icons_correct(4559, u"Icon_ItemArmorChest_shirt_0002"),
               u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_02"));
    CHECK(same(wsmod_item_icons_correct(3227, u"Icon_ItemWeaponPsyblade_UI_Item_Psyblade_001"),
               u"IconSprites:Icon_ItemWeapon_Psyblade_02"));
    CHECK(same(wsmod_item_icons_correct(3609, u"Icon_ItemWeaponClaw_UI_Item_Claws_001"),
               u"IconSprites:Icon_ItemWeapon_Claws_04"));
    CHECK(same(wsmod_item_icons_correct(1138, u"Icon_ItemArmor_Medium_Armor_Pants_02"),
               u"IconSprites:Icon_ItemArmorFeet_UI_Item_Focal_Boot_001"));
    CHECK(same(wsmod_item_icons_correct(3860, u"Icon_ItemArmorHands_UI_Item_Reflex_Glove_001"),
               u"IconSprites:Icon_ItemArmorLegs_pants_0004"));
    CHECK(wsmod_item_icons_correct(1138, u"Icon_ItemArmor_Medium_Armor_Boots_01") == nullptr);
    CHECK(wsmod_item_icons_correct(1138, u"Icon_ItemArmorFeet_boot_0002") == nullptr);
    CHECK(same(wsmod_item_icons_correct(4184, u"Icon_ItemArmorLegs_pants_0002"),
               u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_03"));
    CHECK(wsmod_item_icons_correct(4178, u"Icon_ItemArmorLegs_pants_0002") == nullptr);
}

/// A mask that the game gives the look of a glove keeps its helmet's icon; gloves of that look get theirs. Helmets get
/// a helmet's for a helmet's, also those whose name says neither head nor helmet, and one that shows shoulders does.
static void test_helmet_icon_stays_on_head() {
    static constexpr uint32_t GLOVE = 4315;
    static constexpr uint32_t ROBOT_HEAD = 4552;
    CHECK(wsmod_item_icons_correct(GLOVE, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_04") == nullptr);
    CHECK(wsmod_item_icons_correct(GLOVE, u"Icon_ItemArmorHead_goggles_0001") == nullptr);
    CHECK(same(wsmod_item_icons_correct(GLOVE, u"IconSprites:Icon_ItemArmor_Medium_Armor_Gloves_01"),
               u"IconSprites:Icon_ItemArmorHands_Medium_Armor_019_Hands"));
    CHECK(same(wsmod_item_icons_correct(GAS_MASK, u"Icon_ItemArmor_Medium_Armor_Helm_05"),
               u"IconSprites:Icon_ItemMisc_Gas_Mask"));
    CHECK(same(wsmod_item_icons_correct(ROBOT_HEAD, u"ClientSprites:Icon_ItemArmor_Light_Armor_Shoulders_04"),
               u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_04"));
}

/// The colors of a model have one icon, also if it is that of a costume of the same shape, and goggles the one of their
/// color. The one look of a set that has icons of its own has those. A look that is on two parts of the body has none.
static void test_colors() {
    static const uint32_t HEAVY_CHESTS[] = {4436, 4442, 4448, 8492};
    for (size_t i = 0; i < sizeof HEAVY_CHESTS / sizeof HEAVY_CHESTS[0]; i++) {
        CHECK(same(wsmod_item_icons_correct(HEAVY_CHESTS[i], u"Icon_ItemArmorChest_shirt_0002"),
                   u"IconSprites:Icon_ItemArmorChest_Icon_ItemArmor_Outfit_HeavyArmor_Chest"));
    }
    CHECK(same(wsmod_item_icons_correct(4023, u"Icon_ItemArmorHead_goggles_0004"),
               u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_CuteFun_Head"));
    CHECK(wsmod_item_icons_correct(4023, u"Icon_ItemArmorHead_Icon_ItemArmor_Outfit_CuteFun_Head") == nullptr);
    CHECK(same(wsmod_item_icons_correct(GOGGLES, u"Icon_ItemArmorHead_goggles_0004"),
               u"IconSprites:Icon_ItemArmorHead_goggles_0002"));
    CHECK(same(wsmod_item_icons_correct(4242, u"Icon_ItemArmorHead_goggles_0004"),
               u"IconSprites:Icon_ItemArmorHead_goggles_0003"));
    CHECK(same(wsmod_item_icons_correct(3914, u"Icon_ItemArmorHead_goggles_0001"),
               u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_03"));
    CHECK(same(wsmod_item_icons_correct(8380, u"Icon_ItemArmorHead_goggles_0001"),
               u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_LightArmor_Head"));
    CHECK(wsmod_item_icons_correct(4343, u"Icon_ItemArmor_Medium_Armor_Gloves_01") == nullptr);
}

/// An icon that shows the helmet stays, as do goggles of their color, one made for the item, and that of a helmet that
/// is not in the list, or of nothing.
static void test_left_alone() {
    CHECK(wsmod_item_icons_correct(HOOD, u"Icon_ItemArmor_Medium_Armor_Helm_02") == nullptr);
    CHECK(wsmod_item_icons_correct(GOGGLES, u"IconSprites:Icon_ItemArmorHead_goggles_0002") == nullptr);
    CHECK(wsmod_item_icons_correct(GAS_MASK, u"Icon_ItemArmorHead_Costume_Knight_Head") == nullptr);
    CHECK(wsmod_item_icons_correct(NOT_LISTED, u"Icon_ItemArmor_Medium_Armor_Helm_05") == nullptr);
    CHECK(wsmod_item_icons_correct(0, u"Icon_ItemArmor_Medium_Armor_Helm_05") == nullptr);
    CHECK(wsmod_item_icons_correct(GAS_MASK, u"") == nullptr);
    CHECK(wsmod_item_icons_correct(GAS_MASK, nullptr) == nullptr);
}

/// Helmets that no icon shows: a hood with a breathing mask, a frame around the face, and a closed helmet.
enum { MASKED_HOOD = 4041, FACE_FRAME = 682, CLOSED_HELMET = 3958 };

/// A helmet gets an icon of its kind for one of another, and keeps any of its own kind. There is none of the frame's.
/// Icons made for an item stay, and what is not in the list.
static void test_close_match() {
    static const char16_t* const HOOD_ICON = u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_02";
    CHECK(same(wsmod_item_icons_close_match(MASKED_HOOD, u"Icon_ItemArmorHead_goggles_0004"), HOOD_ICON));
    CHECK(same(wsmod_item_icons_close_match(MASKED_HOOD, u"Icon_ItemArmor_Medium_Armor_Helm_04"), HOOD_ICON));
    CHECK(same(wsmod_item_icons_close_match(MASKED_HOOD, u"Icon_ItemArmor_Light_Armor_Helm_01"), HOOD_ICON));
    CHECK(wsmod_item_icons_close_match(MASKED_HOOD, u"Icon_ItemArmor_Light_Armor_Helm_04") == nullptr);
    CHECK(same(wsmod_item_icons_close_match(CLOSED_HELMET, u"Icon_ItemArmor_Medium_Armor_Helm_02"),
               u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_03"));
    CHECK(wsmod_item_icons_close_match(CLOSED_HELMET, u"Icon_ItemArmor_Heavy_Armor_Helm_04") == nullptr);
    CHECK(same(wsmod_item_icons_close_match(FACE_FRAME, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_05"),
               u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_CuteFun_Head"));
    CHECK(wsmod_item_icons_close_match(FACE_FRAME, u"Icon_ItemArmorHead_Costume_Knight_Head") == nullptr);
    CHECK(wsmod_item_icons_close_match(GAS_MASK, u"Icon_ItemArmorHead_goggles_0004") == nullptr);
    CHECK(wsmod_item_icons_close_match(0, u"Icon_ItemArmorHead_goggles_0004") == nullptr);
    CHECK(wsmod_item_icons_close_match(MASKED_HOOD, nullptr) == nullptr);
}

/// Other gear without an icon of its own gets one of its kind too: plates for a shirt and cloth for plates, a boot for
/// a shoe, a psyblade with as many blades. Only icons for the same part of the body count, and plain ones of shoulders
/// stay.
static void test_close_match_other_gear() {
    enum { BREASTPLATE = 4108, VEST = 678, PLAIN_PANTS = 4437, BOOT = 4127, THREE_BLADES = 3148, BENT_PLATE = 4458 };
    CHECK(same(wsmod_item_icons_close_match(BREASTPLATE, u"Icon_ItemArmorChest_shirt_0002"),
               u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_04"));
    CHECK(wsmod_item_icons_close_match(BREASTPLATE, u"Icon_ItemArmor_Medium_Armor_Chest_03") == nullptr);
    CHECK(same(wsmod_item_icons_close_match(VEST, u"Icon_ItemArmor_Medium_Armor_Chest_03"),
               u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_01"));
    CHECK(wsmod_item_icons_close_match(VEST, u"Icon_ItemArmorChest_shirt_0002") == nullptr);
    CHECK(same(wsmod_item_icons_close_match(PLAIN_PANTS, u"Icon_ItemArmor_Heavy_Armor_Pants_04"),
               u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_04"));
    CHECK(same(wsmod_item_icons_close_match(BOOT, u"Icon_ItemArmorFeet_boot_0003"),
               u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03"));
    CHECK(wsmod_item_icons_close_match(BOOT, u"Icon_ItemArmor_Heavy_Armor_Gloves_01") == nullptr);
    CHECK(same(wsmod_item_icons_close_match(THREE_BLADES, u"Icon_ItemWeaponPsyblade_UI_Item_Psyblade_001"),
               u"IconSprites:Icon_ItemWeapon_Psyblade_01"));
    CHECK(same(wsmod_item_icons_close_match(BENT_PLATE, u"Icon_ItemArmor_Heavy_Armor_Shoulders_02"),
               u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"));
    CHECK(wsmod_item_icons_close_match(BENT_PLATE, u"Icon_ItemArmorShoulders_shoulder_0001") == nullptr);
}

/// The lists do not get in each other's way: they never both have an answer for a look and its icon, and what the first
/// one gives the second one leaves alone.
static void test_lists_agree() {
    // two or more kinds of each part, so that one is not that of the look
    static const char16_t* const ICONS[] = {
            u"goggles_0009", u"_Light_Armor_Helm_04", u"_Light_Armor_Shoulders_01", u"_Heavy_Armor_Shoulders_09",
            u"_ItemArmorChest_shirt_0009", u"_Heavy_Armor_Chest_09", u"_pants_0009", u"_Heavy_Armor_Pants_09",
            u"_boot_0009", u"_Heavy_Armor_Boots_09", u"_glove_0009", u"_Heavy_Armor_Gloves_09",
            u"_Psyblade_03", u"_Psyblade_04", u"_Claws_02", u"_Claws_03",
        };
    static constexpr uint32_t PAST_LAST_DISPLAY = 10000;
    uint32_t correct_count = 0;
    uint32_t close_count = 0;
    for (uint32_t display = 1; display < PAST_LAST_DISPLAY; display++) {
        for (size_t i = 0; i < sizeof ICONS / sizeof ICONS[0]; i++) {
            const char16_t* const correct = wsmod_item_icons_correct(display, ICONS[i]);
            const char16_t* const close = wsmod_item_icons_close_match(display, ICONS[i]);
            CHECK(correct == nullptr || wsmod_item_icons_close_match(display, correct) == nullptr);
            CHECK(close == nullptr || wsmod_item_icons_close_match(display, close) == nullptr);
            if (correct != nullptr) {
                correct_count++;
                CHECK(close == nullptr);
            }
            close_count += close != nullptr;
        }
    }
    CHECK(correct_count > 0 && close_count > 0);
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

    const uint32_t frame = FACE_FRAME; // only a close match
    memcpy(info + DISPLAY_AT, &frame, sizeof frame);
    CHECK(g_detour(&g_items, info, VISOR) == RESULT);
    memcpy(&icon, info + ICON_AT, sizeof icon);
    CHECK(same(icon, u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_CuteFun_Head"));

    CHECK(g_detour(&g_items, nullptr, VISOR) == RESULT);
    CHECK(g_calls == 3);
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_wrong_icon();
    test_other_gear();
    test_helmet_icon_stays_on_head();
    test_colors();
    test_left_alone();
    test_close_match();
    test_close_match_other_gear();
    test_lists_agree();
    test_nothing_changed();
    g_hooks_work = true;
    wsmod_item_icons_feature.apply(nullptr);
    CHECK(g_detour != nullptr);
    if (g_detour != nullptr) {
        test_hook();
    }
    return check_report();
}
