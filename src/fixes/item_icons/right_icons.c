// right_icons.c - the list of helmets and their icons (see right_icons.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "right_icons.h"

#include <stddef.h>

/// The most looks (colors, mostly) that one model has.
#define MOST_DISPLAYS 4

/// A helmet's model.
typedef struct {
    uint32_t displays[MOST_DISPLAYS]; ///< Its rows in ItemDisplay; 0 for none.
    const char16_t* icon; ///< The icon that shows it.
    const char16_t* fits; ///< What the name of any icon that shows it has in it.
} Helmet;

static const Helmet HELMETS[] = {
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
    };

/// What the names of the icons for ordinary helmets have in them. The tables give one for shoulders to helmets too.
static const char16_t* const ORDINARY[] = {
        u"_Armor_Helm_0",
        u"_Armor_Shoulders_0",
        u"_Armor_019_Head",
        u"goggles_0",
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

/// Whether an icon is one of those for ordinary helmets.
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

/// Finds the helmet with a look.
///
/// @param display  The look, not 0.
/// @return It, or nullptr if it is not in the list.
static const Helmet* find(const uint32_t display) {
    for (size_t i = 0; i < sizeof HELMETS / sizeof HELMETS[0]; i++) {
        for (size_t color = 0; color < MOST_DISPLAYS; color++) {
            if (HELMETS[i].displays[color] == display) {
                return &HELMETS[i];
            }
        }
    }
    return nullptr;
}

/// Looks the helmet up, then at the icon it has.
const char16_t* wsmod_item_icons_right(const uint32_t display, const char16_t* icon) {
    if (display == 0 || icon == nullptr) {
        return nullptr;
    }
    const Helmet* const helmet = find(display);
    if (helmet == nullptr || has(icon, helmet->fits) || !is_ordinary(icon)) {
        return nullptr;
    }
    return helmet->icon;
}
