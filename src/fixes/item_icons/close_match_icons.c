// close_match_icons.c - the list of helmets and the icons that come closest (see close_match_icons.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "close_match_icons.h"

#include "icon_name.h"

#include <stddef.h>

/// What is worn on the head, as far as an icon should tell.
typedef enum {
    UNKNOWN, ///< Not an icon for ordinary helmets.
    EYEWEAR, ///< Goggles, glasses, a visor on a strap.
    HOOD, ///< Something soft over the head, with or without a mask.
    HELMET, ///< Something hard, also a mask over the whole face.
    FRAME, ///< Goes around the face and leaves it free. No icon for ordinary helmets shows one.
    HAT, ///< The same.
    OTHER, ///< Nothing for the head at all.
} Kind;

/// An icon for ordinary helmets.
typedef struct {
    const char16_t* piece; ///< What its name has in it.
    Kind kind; ///< What it shows.
} OrdinaryIcon;

static const OrdinaryIcon ORDINARY[] = {
        {u"goggles_0", EYEWEAR},
        {u"_Medium_Armor_Helm_04", EYEWEAR},
        {u"_Medium_Armor_Helm_02", HOOD},
        {u"_Light_Armor_Helm_02", HOOD},
        {u"_Light_Armor_Helm_04", HOOD},
        {u"_Armor_Helm_0", HELMET}, // all others
        {u"_Medium_Armor_019_Head", HELMET},
        {u"_Armor_Shoulders_0", OTHER},
    };

/// The most looks (its colors, and those of models of the same shape) that a model has.
#define MOST_DISPLAYS 4

/// A helmet's model.
typedef struct {
    Kind kind; ///< What it is.
    uint32_t displays[MOST_DISPLAYS]; ///< Its rows in ItemDisplay; 0 for none.
    const char16_t* icon; ///< The icon that comes closest.
} Helmet;

static const Helmet HELMETS[] = {
        // frames around the face
        {FRAME, {301, 3975, 3981}, u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_CuteFun_Head"}, // Light_016
        {FRAME, {682, 1291, 4261, 6979},
         u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_CuteFun_Head"}, // Medium_015
        {FRAME, {1182, 4367, 4368}, u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_CuteFun_Head"}, // Focal_002
        // glasses
        {EYEWEAR, {4089, 4095, 4101}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_04"}, // Light_014
        // hoods with a breathing mask
        {HOOD, {4041, 4047, 4053}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_02"}, // Light_020
        {HOOD, {1763}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_02"}, // Defiance_Scientist_000
        {HOOD, {3072, 3078}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_02"}, // Exile_Exile_Blackhood
        // cloth around the head
        {HOOD, {601, 4061, 4067}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_02"}, // Light_023
        {HOOD, {1232}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_02"}, // Reflex_004
        {HOOD, {322, 7983}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_02"}, // Reflex_Spellslinger_001
        // masks and helmets with a smooth face
        {HELMET, {3940, 3946, 3952, 8952}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_03"}, // Light_011
        {HELMET, {3958, 3964}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_03"}, // Light_012
        {HELMET, {4618, 4624, 4630}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_03"}, // Raid_Spellslinger_001
        {HELMET, {1754}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_03"}, // Imperium_Soldier_000
        {HELMET, {3039, 3040, 3041}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_03"}, // Dominion_SoldierHelm_000
        {HELMET, {2594}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_03"}, // Dominion_Dominion_Commander
        // round helmets
        {HELMET, {4005, 4011, 4017}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_01"}, // Light_018
        {HELMET, {4218, 4224, 4230}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_01"}, // Medium_012
        {HELMET, {4256, 4257, 4258}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_01"}, // Medium_014
        {HELMET, {4497, 4503, 4509}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_01"}, // Heavy_008
        {HELMET, {3097, 3098}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_01"}, // Dominion_SoldierHelm_001
        // a helmet with ears and an antenna
        {HELMET, {4352, 4358, 4364}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_03"}, // Medium_021
        // helmets that leave the face open, or show it
        {HELMET, {1130, 1137}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_05"}, // Medium_024
        {HELMET, {3038}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_05"}, // Helm_ShipHand_Bubble
        // closed helmets of metal
        {HELMET, {4459, 4466, 4472}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_01"}, // Heavy_006
        {HELMET, {4478, 4485, 4491}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_01"}, // Heavy_007
        {HELMET, {4762, 4768, 4774}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_01"}, // Raid_Engineer_001
        {HELMET, {4780, 4786, 4792}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_01"}, // Raid_Engineer_002
        {HELMET, {4588, 4594, 4606, 4612}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_01"}, // Raid_Warrior_003
        {HELMET, {3099, 3100, 3101}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_01"}, // Dominion_SoldierHelm_002
        // helmets with wings
        {HELMET, {4690, 4695, 4702}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_02"}, // Raid_Stalker_001
        {HELMET, {4745}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_02"}, // Raid_Medic_002
        {HELMET, {4756}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_02"}, // Raid_Medic_004
        // a helmet with a slit
        {HELMET, {2242}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_05"}, // Outfit_Osun_001
        // a helmet with a crest
        {HELMET, {4372, 4378, 4383}, u"IconSprites:Icon_ItemArmor_Ascendancy_Helm"}, // Heavy_001
        // a cap with flaps
        {HAT, {1203, 1350}, u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_MercMedium_Head"}, // Arcane_003
        // a cap with a peak
        {HAT, {7146, 8782}, u"IconSprites:Icon_ItemArmorHead_Costume_Biosuit_Head"}, // Dominion_Dominion_Settler
    };

/// What an icon shows.
///
/// @param icon  Its name.
/// @return The kind; UNKNOWN if it is not one for ordinary helmets.
static Kind kind_shown(const char16_t* icon) {
    for (size_t i = 0; i < sizeof ORDINARY / sizeof ORDINARY[0]; i++) {
        if (wsmod_icon_name_has(icon, ORDINARY[i].piece)) {
            return ORDINARY[i].kind;
        }
    }
    return UNKNOWN;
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

/// Looks the helmet up, then at what its icon shows.
const char16_t* wsmod_item_icons_close_match(const uint32_t display, const char16_t* icon) {
    if (display == 0 || icon == nullptr) {
        return nullptr;
    }
    const Helmet* const helmet = find(display);
    if (helmet == nullptr) {
        return nullptr;
    }
    const Kind shown = kind_shown(icon);
    if (shown == UNKNOWN || shown == helmet->kind) {
        return nullptr;
    }
    return helmet->icon;
}
