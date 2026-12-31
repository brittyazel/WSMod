// right_icons.c - the list of looks and their icons (see right_icons.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "right_icons.h"

#include <stddef.h>

/// The most looks (colors, mostly) that one model has.
#define MOST_DISPLAYS 5

/// A model of armor or of a weapon.
typedef struct {
    uint32_t displays[MOST_DISPLAYS]; ///< Its rows in ItemDisplay; 0 for none.
    const char16_t* icon; ///< The icon that shows it.
    const char16_t* fits; ///< What the name of any icon that shows it has in it.
} Look;

static const Look LOOKS[] = {
        // helmets

        // Light_008: a hood
        {{3903, 3905, 3911}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_02", u"Light_Armor_Helm_02"},
        // Light_009: a mask with a raised brow and discs at the ears
        {{3914, 3920, 3926, 8380}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_03", u"Light_Armor_Helm_03"},
        // Light_010: a helmet with a slit, wider at the top
        {{3927, 3933, 3939}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_05", u"Light_Armor_Helm_05"},
        // Light_013: a headband, tied behind
        {{4071, 4077, 4083}, u"IconSprites:Icon_ItemArmorHead_Costume_MartialArtist_Head", u"MartialArtist_Head"},
        // Light_017: a hood with a plate and round eyes
        {{3987, 3993, 3999}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_04", u"Light_Armor_Helm_04"},
        // Medium_009: a round helmet with a mouthpiece
        {{4174, 4180, 4186}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_01", u"Medium_Armor_Helm_01"},
        // Medium_010: a gas mask
        {{4187, 4193, 4200}, u"IconSprites:Icon_ItemMisc_Gas_Mask", u"Gas_Mask"},
        // Medium_011: a hood with goggles and a breathing mask
        {{4201, 4206, 4211}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_02", u"Medium_Armor_Helm_02"},
        // Medium_013: goggles with a microphone; the icons differ in color only
        {{4236, 4242, 4248}, u"IconSprites:Icon_ItemArmorHead_goggles_0001", u"goggles_"},
        // Medium_017: a visor on a strap
        {{4268, 4274, 4280}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_04", u"Medium_Armor_Helm_04"},
        // Medium_018: a helmet with a visor
        {{4286, 4292, 4298}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_05", u"Medium_Armor_Helm_05"},
        // Medium_019: a mask with a crescent on top
        {{4304, 4310, 4316, 8453}, u"IconSprites:Icon_ItemArmorHead_Medium_Armor_019_Head", u"Medium_Armor_019_Head"},
        // Medium_020: a helmet with two antennas
        {{4322, 4328, 4334}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_03", u"Medium_Armor_Helm_03"},
        // Heavy_003 and Heavy_009: closed helmets with a long face plate
        {{4406, 4414, 4420}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_01", u"Heavy_Armor_Helm_01"},
        {{4515, 4521, 4527, 7989}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_01", u"Heavy_Armor_Helm_01"},
        // Heavy_004: a bucket
        {{4422, 4428, 4434}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_03", u"Heavy_Armor_Helm_03"},
        // Heavy_011: a snout with spikes
        {{4546, 4552, 4558}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_04", u"Heavy_Armor_Helm_04"},
        // Heavy_012: a helmet with two tall ears
        {{4564, 4570, 4576}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_02", u"Heavy_Armor_Helm_02"},
        // Goggles_000: goggles
        {{1163}, u"IconSprites:Icon_ItemArmorHead_goggles_0001", u"goggles_"},

        // shoulders
        // Light_008: a dome with a brim
        {{3902, 3904, 3910}, u"IconSprites:Icon_ItemArmor_Light_Armor_Shoulders_01", u"Light_Armor_Shoulders_01"},
        // Light_009: a cap under a raised, edged plate
        {{3913, 3919, 3925, 8379}, u"IconSprites:Icon_ItemArmor_Light_Armor_Shoulders_02", u"Light_Armor_Shoulders_02"},
        // Medium_010: a plate with knobs on top
        {{452, 507, 4192, 4199, 6974},
         u"IconSprites:Icon_ItemArmor_Medium_Armor_Shoulders_03", u"Medium_Armor_Shoulders_03"},
        // Medium_014: a plate with a canister in it
        {{1915, 4249, 4254}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Shoulders_01", u"Medium_Armor_Shoulders_01"},
        // Medium_017: three rolls under a collar
        {{4270, 4276, 4282}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Shoulders_04", u"Medium_Armor_Shoulders_04"},
        // Medium_019
        {{4306, 4312, 4318, 8455},
         u"IconSprites:Icon_ItemArmorShoulders_Medium_Armor_019_Shoulders", u"Armor_019_Shoulders"},
        // Medium_020: a fan
        {{4324, 4330, 4336}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Shoulders_02", u"Medium_Armor_Shoulders_02"},
        // Medium_021: a shell with a glowing ring
        {{4350, 4360, 4366}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Shoulders_05", u"Medium_Armor_Shoulders_05"},
        // Heavy_008: a plate with two eyes
        {{4496, 4502, 4508}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Shoulders_02", u"Heavy_Armor_Shoulders_02"},
        // Heavy_012: a thick, open ring
        {{4563, 4569, 4575}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Shoulders_01", u"Heavy_Armor_Shoulders_01"},

        // chests
        // Medium_011: a shirt with straps in front
        {{666, 4203, 4209}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_01", u"Medium_Armor_Chest_01"},
        // Medium_019
        {{4302, 4308, 4314, 8451}, u"IconSprites:Icon_ItemArmorChest_Medium_Armor_019_Chest", u"Armor_019_Chest"},
        // Heavy_007: plates on the breast and the shoulders
        {{4473, 4479, 4486}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_01", u"Heavy_Armor_Chest_01"},
        // Heavy_009: a breastplate with a lamp in the middle
        {{4510, 4516, 4522}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_04", u"Heavy_Armor_Chest_04"},
        // Heavy_011: a breastplate with two round eyes
        {{4541, 4547, 4553}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_03", u"Heavy_Armor_Chest_03"},
        // Heavy_012: a breastplate with knobs
        {{4559, 4565, 4571}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_02", u"Heavy_Armor_Chest_02"},

        // legs
        // Medium_009, the one of its colors with stripes
        {{4184}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_03", u"Medium_Armor_Pants_03"},
        // Medium_014: a belt of cartridges around one leg
        {{1906, 1911, 4251}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_02", u"Medium_Armor_Pants_02"},
        // Medium_019
        {{4305, 4311, 4317, 8454}, u"IconSprites:Icon_ItemArmorLegs_Medium_Armor_019_Legs", u"Armor_019_Legs"},

        // feet and hands
        // Medium_019
        {{4301, 4307, 4313, 8450}, u"IconSprites:Icon_ItemArmorFeet_Medium_Armor_019_Feet", u"Armor_019_Feet"},
        // Medium_019
        {{4303, 4309, 4315, 8452}, u"IconSprites:Icon_ItemArmorHands_Medium_Armor_019_Hands", u"Armor_019_Hands"},

        // weapons
        // Claws_019: three separate blades
        {{3609, 3613, 3617}, u"IconSprites:Icon_ItemWeapon_Claws_04", u"Weapon_Claws_04"},
        // Psyblade_003: three narrow blades
        {{1354, 3123, 3124}, u"IconSprites:Icon_ItemWeapon_Psyblade_01", u"Weapon_Psyblade_01"},
        // Psyblade_007 and Psyblade_012: two half moons
        {{3217, 3247, 3248}, u"IconSprites:Icon_ItemWeapon_Psyblade_02", u"Weapon_Psyblade_02"},
        {{3227, 3228, 3229}, u"IconSprites:Icon_ItemWeapon_Psyblade_02", u"Weapon_Psyblade_02"},

        // Looks of which a few items have an icon of another part of the body, like boots that show pants. Any icon of
        // the right part will do; these get one that most items with the look have, or many.
        {{3815, 3819}, u"IconSprites:Icon_ItemArmorChest_shirt_0003", u"Chest"},
        {{4326}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_03", u"Chest"},
        {{4535}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_04", u"Chest"},
        {{3860, 4122}, u"IconSprites:Icon_ItemArmorLegs_pants_0004", u"ants_0"},
        {{4142}, u"IconSprites:Icon_ItemArmorLegs_pants_0002", u"ants_0"},
        {{4090}, u"IconSprites:Icon_ItemArmor_Light_Armor_Pants_04", u"ants_0"},
        {{680}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_03", u"ants_0"},
        {{4542}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Pants_01", u"ants_0"},
        {{1138}, u"IconSprites:Icon_ItemArmorFeet_UI_Item_Focal_Boot_001", u"oot"},
        {{3814}, u"IconSprites:Icon_ItemArmorFeet_UI_Item_Arcane_Boot_001", u"oot"},
        {{4086, 4092}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03", u"oot"},
        {{4143}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Boots_04", u"oot"},
        {{4518}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Boots_01", u"oot"},
        {{4445}, u"IconSprites:Icon_ItemArmorHands_UI_Item_Focal_Glove_001", u"love"},
        {{4088, 4094}, u"IconSprites:Icon_ItemArmor_Light_Armor_Gloves_01", u"love"},
        {{4141}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Gloves_02", u"love"},
    };

/// What the names of the icons for ordinary armor and weapons have in them.
static const char16_t* const ORDINARY[] = {
        u"_Armor_Helm_0",
        u"_Armor_Shoulders_0",
        u"_Armor_Chest_0",
        u"_Armor_Pants_0",
        u"_Armor_Boots_0",
        u"_Armor_Gloves_0",
        u"_Medium_Armor_019_",
        u"goggles_0",
        u"_shoulder_0",
        u"_shirt_0",
        u"_pants_0",
        u"_boot_0",
        u"_glove_0",
        u"_Boot_001",
        u"_Glove_001",
        u"_Claws_0",
        u"_Psyblade_0",
    };

/// Whether a name has a piece in it.
///
/// @param name   The name.
/// @param piece  The piece.
/// @return True if it has.
static bool has(const char16_t* name, const char16_t* piece) {
    for (size_t start = 0; name[start] != 0; start++) {
        size_t length = 0;
        while (piece[length] != 0 && name[start + length] == piece[length]) {
            length++;
        }
        if (piece[length] == 0) {
            return true;
        }
    }
    return false;
}

/// Whether an icon is one of those for ordinary armor and weapons.
///
/// @param icon  Its name.
/// @return True if it is.
static bool is_ordinary(const char16_t* icon) {
    for (size_t i = 0; i < sizeof ORDINARY / sizeof ORDINARY[0]; i++) {
        if (has(icon, ORDINARY[i])) {
            return true;
        }
    }
    return false;
}

/// Finds what has a look.
///
/// @param display  The look, not 0.
/// @return It, or nullptr if it is not in the list.
static const Look* find(const uint32_t display) {
    for (size_t i = 0; i < sizeof LOOKS / sizeof LOOKS[0]; i++) {
        for (size_t color = 0; color < MOST_DISPLAYS; color++) {
            if (LOOKS[i].displays[color] == display) {
                return &LOOKS[i];
            }
        }
    }
    return nullptr;
}

/// Looks it up, then at the icon it has.
const char16_t* wsmod_item_icons_right(const uint32_t display, const char16_t* icon) {
    if (display == 0 || icon == nullptr) {
        return nullptr;
    }
    const Look* const look = find(display);
    if (look == nullptr || has(icon, look->fits) || !is_ordinary(icon)) {
        return nullptr;
    }
    return look->icon;
}
