// correct_icons.c - the list of looks and their icons (see correct_icons.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "correct_icons.h"

#include "icon_name.h"

#include <stddef.h>

/// The most looks (its colors, and those of models of the same shape) that a model has.
#define MOST_DISPLAYS 6

/// A model of armor or of a weapon.
typedef struct {
    uint32_t displays[MOST_DISPLAYS]; ///< Its rows in ItemDisplay; 0 for none.
    const char16_t* icon; ///< The icon that shows it.
    const char16_t* fits; ///< What the name of any icon that shows it has in it.
} Look;

static const Look LOOKS[] = {
        // heads
        // Arcane_002: a carnival mask, by its colors
        {
            {1210, 9093},
            u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_Masquerade_000_Head", u"Outfit_Masquerade_000_Head"
        },
        // Arcane_002
        {
            {9094},
            u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_Masquerade_001_Head", u"Outfit_Masquerade_001_Head"
        },
        // Exile_Settler: a cap
        {{7140, 8957}, u"IconSprites:Icon_ItemArmorHead_Costume_Biosuit_Head", u"Costume_Biosuit_Head"},
        // Heavy_003: a closed helmet with a long face plate
        {{4406, 4414, 4420}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_01", u"Heavy_Armor_Helm_01"},
        // Heavy_004: a bucket
        {{4422, 4428, 4434}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_03", u"Heavy_Armor_Helm_03"},
        // Heavy_005: a helmet with a broad neck and an antenna
        {
            {4440, 4447, 4452, 8496},
            u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_HeavyArmor_Head", u"Outfit_HeavyArmor_Head"
        },
        // Heavy_009: a closed helmet with a long face
        {
            {4515, 4521, 4527, 7989, 8501},
            u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_Mechari_Head", u"Outfit_Mechari_Head"
        },
        // Heavy_010: a helmet with a V on its visor
        {{4528, 4534, 4540}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_01", u"Heavy_Armor_Helm_01"},
        // Heavy_011: a snout with spikes
        {{4546, 4552, 4558}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_04", u"Heavy_Armor_Helm_04"},
        // Heavy_012: a helmet with two tall ears
        {{4564, 4570, 4576}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_02", u"Heavy_Armor_Helm_02"},
        // Heavy_014: a tall robot head
        {{7901}, u"IconSprites:Icon_ItemArmor_Heavy_Protogames_Helm", u"Heavy_Protogames_Helm"},
        // Heavy_016: a hood with a slit for the eyes
        {
            {8125, 8788},
            u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_LiquidMetalHeavy_Head",
            u"Outfit_LiquidMetalHeavy_Head"
        },
        // Helm_Goggles_000: goggles
        {{1163}, u"IconSprites:Icon_ItemArmorHead_goggles_0002", u"goggles_0002"},
        // Helm_Squird_001: a squirg
        {{2388, 4980, 7257}, u"IconSprites:Icon_ItemMisc_UI_Item_SquirgHat", u"UI_Item_SquirgHat"},
        // Light_008: a hood
        {{3903, 3905, 3911}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_02", u"Light_Armor_Helm_02"},
        // Light_009: a mask with a raised brow and discs at the ears
        {{3914, 3920, 3926}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_03", u"Light_Armor_Helm_03"},
        // Light_009
        {{8380}, u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_LightArmor_Head", u"Outfit_LightArmor_Head"},
        // Light_010: a helmet with a slit, wider at the top
        {{3927, 3933, 3939}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_05", u"Light_Armor_Helm_05"},
        // Light_013: a headband, tied behind
        {
            {4071, 4077, 4083},
            u"IconSprites:Icon_ItemArmorHead_Costume_MartialArtist_Head", u"Costume_MartialArtist_Head"
        },
        // Light_015: a cap with flaps and a visor
        {{3965, 3969}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_01", u"Light_Armor_Helm_01"},
        // Light_017: a hood with a plate and round eyes
        {{3987, 3993, 3999}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_04", u"Light_Armor_Helm_04"},
        // Light_019: a circlet with long sides
        {
            {4023, 4029, 4035, 8808, 9091},
            u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_CuteFun_Head", u"Outfit_CuteFun_Head"
        },
        // Light_025: a cap with goggles
        {{7876}, u"IconSprites:Icon_ItemArmor_Light_Protogames_Helm", u"Light_Protogames_Helm"},
        // Light_026: a round helmet with an antenna
        {
            {8197, 8776},
            u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_RetroSciFiLight_Head", u"Outfit_RetroSciFiLight_Head"
        },
        // Medium_009: a round helmet with a mouthpiece
        {{4174, 4180, 4186}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_01", u"Medium_Armor_Helm_01"},
        // Medium_010: a gas mask
        {{4187, 4193, 4200}, u"IconSprites:Icon_ItemMisc_Gas_Mask", u"Gas_Mask"},
        // Medium_011: a hood with goggles and a breathing mask
        {{4201, 4206, 4211}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_02", u"Medium_Armor_Helm_02"},
        // Medium_013: goggles with a microphone
        {{4242}, u"IconSprites:Icon_ItemArmorHead_goggles_0003", u"goggles_0003"},
        // Medium_013: goggles with a microphone
        {{4248}, u"IconSprites:Icon_ItemArmorHead_goggles_0001", u"goggles_0001"},
        // Medium_013: goggles with a microphone
        {{4236}, u"IconSprites:Icon_ItemArmorHead_goggles_0002", u"goggles_0002"},
        // Medium_017: a visor on a strap
        {{4268, 4274, 4280}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_04", u"Medium_Armor_Helm_04"},
        // Medium_018: a helmet with a visor
        {{4286, 4292, 4298}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_05", u"Medium_Armor_Helm_05"},
        // Medium_019: a mask with a crescent on top
        {{4304, 4310, 4316, 8453}, u"IconSprites:Icon_ItemArmorHead_Medium_Armor_019_Head", u"Medium_Armor_019_Head"},
        // Medium_020: a helmet with two antennas
        {{4322, 4328, 4334}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_03", u"Medium_Armor_Helm_03"},
        // Medium_022: a smooth, closed helmet
        {
            {3103, 4340, 4346, 8308},
            u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_Stalker_Head", u"Outfit_Stalker_Head"
        },
        // Medium_026: a diver's helmet with one eye
        {{7881}, u"IconSprites:Icon_ItemArmor_Medium_Protogames_Helm", u"Medium_Protogames_Helm"},
        // Outfit_Ascendancy_Disciple: a helmet with a crest
        {{2629}, u"IconSprites:Icon_ItemArmor_Ascendancy_Helm", u"Ascendancy_Helm"},
        // Outfit_Strainarmor_000: a horned skull
        {
            {4922, 9058},
            u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_DinoIsland_Head", u"Outfit_DinoIsland_Head"
        },
        // Raid_Esper_001: a mask with feelers
        {
            {616, 7248, 7254},
            u"IconSprites:Icon_ItemArmor_Outfit_EsperColdWarrior_Head", u"Outfit_EsperColdWarrior_Head"
        },
        // Raid_Esper_004: a band with a jewel
        {{8055, 8881}, u"IconSprites:Icon_ItemArmorHead_Costume_Princess_Head", u"Costume_Princess_Head"},
        // Raid_Medic_003: an insect's head
        {{4750}, u"IconSprites:Icon_ItemArmorHead_Outfit_DreadMantis_Head", u"Outfit_DreadMantis_Head"},

        // shoulders
        // Heavy_005: a dome with a grille
        {
            {4441, 4446, 4453, 8497},
            u"IconSprites:Icon_ItemArmorShoulders_Icon_ItemArmor_HeavyArmor_Shoulder", u"HeavyArmor_Shoulder"
        },
        // Heavy_008: a plate with two eyes
        {{4496, 4502, 4508}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Shoulders_02", u"Heavy_Armor_Shoulders_02"},
        // Heavy_009: a dome under a hood, with pipes
        {
            {4514, 4520, 4526, 8888},
            u"IconSprites:Icon_ItemArmorShoulders_Costume_Knight_Shoulders", u"Costume_Knight_Shoulders"
        },
        // Heavy_011: a robot's skull with spikes
        {
            {4545, 4551, 4557},
            u"IconSprites:Icon_ItemArmorShoulders_Outfit_RoboArmor_Shoulder", u"Outfit_RoboArmor_Shoulder"
        },
        // Heavy_012: a thick, open ring
        {{4563, 4569, 4575}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Shoulders_01", u"Heavy_Armor_Shoulders_01"},
        // Heavy_014: a round shield
        {{7900}, u"IconSprites:Icon_ItemArmor_Heavy_Protogames_Shoulders", u"Heavy_Protogames_Shoulders"},
        // Light_007: a dome with a raised collar
        {{3890, 3895, 3900}, u"IconSprites:Icon_ItemArmor_Light_Armor_Shoulders_03", u"Light_Armor_Shoulders_03"},
        // Light_008: a dome with a brim
        {{3902, 3904, 3910}, u"IconSprites:Icon_ItemArmor_Light_Armor_Shoulders_01", u"Light_Armor_Shoulders_01"},
        // Light_009: a cap under a raised, edged plate
        {{3913, 3919, 3925}, u"IconSprites:Icon_ItemArmor_Light_Armor_Shoulders_02", u"Light_Armor_Shoulders_02"},
        // Light_009
        {{8379}, u"IconSprites:Icon_ItemArmorShoulders_Icon_ItemArmor_LightArmor_Shoulder", u"LightArmor_Shoulder"},
        // Light_025: a plate with slits
        {{7875}, u"IconSprites:Icon_ItemArmor_Light_Protogames_Shoulder", u"Light_Protogames_Shoulder"},
        // Medium_010: a plate with knobs on top
        {
            {452, 507, 4192, 4199, 6974},
            u"IconSprites:Icon_ItemArmor_Medium_Armor_Shoulders_03", u"Medium_Armor_Shoulders_03"
        },
        // Medium_014: a plate with a canister in it
        {{1915, 4249, 4254}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Shoulders_01", u"Medium_Armor_Shoulders_01"},
        // Medium_017: three rolls under a collar
        {{4270, 4276, 4282}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Shoulders_04", u"Medium_Armor_Shoulders_04"},
        // Medium_019
        {
            {4306, 4312, 4318, 8455},
            u"IconSprites:Icon_ItemArmorShoulders_Medium_Armor_019_Shoulders", u"Medium_Armor_019_Shoulders"
        },
        // Medium_020: a fan
        {{4324, 4330, 4336}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Shoulders_02", u"Medium_Armor_Shoulders_02"},
        // Medium_021: a shell with a glowing ring
        {{4350, 4360, 4366}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Shoulders_05", u"Medium_Armor_Shoulders_05"},
        // Medium_026: a plate with a star
        {{7884}, u"IconSprites:Icon_ItemArmor_Medium_Protogames_Shoulder", u"Medium_Protogames_Shoulder"},
        // Outfit_Drakenvillager_002: a plate with claws
        {
            {2621, 9084},
            u"IconSprites:Icon_ItemArmorShoulders_Icon_ItemArmor_Outfit_DeathMetalCowboy_Shoulder",
            u"Outfit_DeathMetalCowboy_Shoulder"
        },
        // Raid_Esper_001: a dome with a tall spike
        {
            {618, 7250, 7256},
            u"IconSprites:Icon_ItemArmor_Outfit_EsperColdWarrior_Shoulder", u"Outfit_EsperColdWarrior_Shoulder"
        },
        // Raid_Medic_002: an insect's wing cases
        {
            {4743, 4744},
            u"IconSprites:Icon_ItemArmorShoulders_Outfit_DreadMantis_Shoulder", u"Outfit_DreadMantis_Shoulder"
        },

        // chests
        // Heavy_005: a breastplate with a broad collar
        {
            {4436, 4442, 4448, 8492},
            u"IconSprites:Icon_ItemArmorChest_Icon_ItemArmor_Outfit_HeavyArmor_Chest", u"Outfit_HeavyArmor_Chest"
        },
        // Heavy_007: plates on the breast and the shoulders
        {{4473, 4479, 4486}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_01", u"Heavy_Armor_Chest_01"},
        // Heavy_008: a breastplate with pipes
        {{4492, 4498, 4504}, u"IconSprites:Icon_ItemArmorChest_Outfit_RoboArmor_Chest", u"Outfit_RoboArmor_Chest"},
        // Heavy_009: a breastplate with a lamp in the middle
        {{4510, 4516, 4522}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_04", u"Heavy_Armor_Chest_04"},
        // Heavy_011: a breastplate with two round eyes
        {{4541, 4547, 4553}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_03", u"Heavy_Armor_Chest_03"},
        // Heavy_012: a breastplate with knobs
        {{4559, 4565, 4571}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_02", u"Heavy_Armor_Chest_02"},
        // Heavy_014: a breastplate with a lit window
        {{7896}, u"IconSprites:Icon_ItemArmor_Heavy_Protogames_Chest", u"Heavy_Protogames_Chest"},
        // Light_009: an open jacket with a collar
        {{1902, 3915, 3921}, u"IconSprites:Icon_ItemArmor_Light_Armor_Chest_05", u"Light_Armor_Chest_05"},
        // Light_009
        {{8375}, u"IconSprites:Icon_ItemArmorChest_Icon_ItemArmor_Outfit_LightArmor_Chest", u"Outfit_LightArmor_Chest"},
        // Light_025: a sweater with a strap
        {{7872}, u"IconSprites:Icon_ItemArmor_Light_Protogames_Chest", u"Light_Protogames_Chest"},
        // Medium_011: a shirt with straps in front
        {{666, 4203, 4209}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_01", u"Medium_Armor_Chest_01"},
        // Medium_014: a coat with a strap across it
        {{1905, 1910, 4250}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_02", u"Medium_Armor_Chest_02"},
        // Medium_019
        {
            {4302, 4308, 4314, 8451},
            u"IconSprites:Icon_ItemArmorChest_Medium_Armor_019_Chest", u"Medium_Armor_019_Chest"
        },
        // Medium_020: a round breastplate over a lamp in the belt
        {{4320, 4326, 4332}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_03", u"Medium_Armor_Chest_03"},
        // Medium_026: a breastplate with an emblem
        {{7879}, u"IconSprites:Icon_ItemArmor_Medium_Protogames_Chest", u"Medium_Protogames_Chest"},
        // Raid_Esper_001: a robe with a high collar
        {
            {614, 7245, 7252},
            u"IconSprites:Icon_ItemArmor_Outfit_EsperColdWarrior_Chest", u"Outfit_EsperColdWarrior_Chest"
        },
        // Raid_Medic_003: an insect's breast
        {{4746}, u"IconSprites:Icon_ItemArmorChest_Outfit_DreadMantis_Chest", u"Outfit_DreadMantis_Chest"},

        // legs
        // Heavy_012: pants with thick plates on the sides
        {{4560, 4566, 4572}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Pants_04", u"Heavy_Armor_Pants_04"},
        // Heavy_014: pants with lamps on the thighs
        {{7897}, u"IconSprites:Icon_ItemArmor_Heavy_Protogames_Pants", u"Heavy_Protogames_Pants"},
        // Light_007: pants with pockets on the sides
        {
            {3889, 3892, 3898, 9056},
            u"IconSprites:Icon_ItemArmorLegs_Icon_ItemArmor_Outfit_DinoIsland_Pants", u"Outfit_DinoIsland_Pants"
        },
        // Light_025: pants with a stripe
        {{7874}, u"IconSprites:Icon_ItemArmor_Light_Protogames_Pants", u"Light_Protogames_Pants"},
        // Medium_009, the one of its colors with stripes
        {{4184}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_03", u"Medium_Armor_Pants_03"},
        // Medium_014: a belt of cartridges around one leg
        {{1906, 1911, 4251}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_02", u"Medium_Armor_Pants_02"},
        // Medium_019
        {{4305, 4311, 4317, 8454}, u"IconSprites:Icon_ItemArmorLegs_Medium_Armor_019_Legs", u"Medium_Armor_019_Legs"},
        // Medium_026: the pants of a set with a long emblem
        {{7883}, u"IconSprites:Icon_ItemArmor_Medium_Protogames_Pants", u"Medium_Protogames_Pants"},
        // Raid_Medic_002: pants with glowing seams
        {{4740, 4747, 4752}, u"IconSprites:Icon_ItemArmorLegs_Outfit_DreadMantis_Pants", u"Outfit_DreadMantis_Pants"},

        // feet
        // Heavy_003: a boot with a disc below the knee
        {
            {4403, 4411, 4417, 8885, 9074},
            u"IconSprites:Icon_ItemArmorFeet_Icon_ItemArmor_Outfit_Scuba_Boots", u"Outfit_Scuba_Boots"
        },
        // Heavy_005: a boot with a large round top
        {
            {4438, 4444, 4450, 8494},
            u"IconSprites:Icon_ItemArmorFeet_Icon_ItemArmor_Outfit_HeavyArmor_Foot", u"Outfit_HeavyArmor_Foot"
        },
        // Heavy_009: a boot with two lamps
        {{4512, 4518, 4524, 8973}, u"IconSprites:Icon_ItemArmorFeet_Outfit_RoboArmor_Boots", u"Outfit_RoboArmor_Boots"},
        // Heavy_014: a boot with a plate
        {{7898, 8932}, u"IconSprites:Icon_ItemArmor_Heavy_Protogames_Boots", u"Heavy_Protogames_Boots"},
        // Light_009: a boot with two rings below the knee
        {
            {1904, 3917, 3923, 8377},
            u"IconSprites:Icon_ItemArmorFeet_Icon_ItemArmor_Outfit_LightArmor_Foot", u"Outfit_LightArmor_Foot"
        },
        // Light_010: a plain boot, open at the top
        {
            {323, 3930, 3936, 7026, 7029, 8866},
            u"IconSprites:Icon_ItemArmorFeet_Costume_Survivalist_Feet", u"Costume_Survivalist_Feet"
        },
        // Light_020: a boot with a buckle at the ankle
        {
            {4038, 4044, 4050, 8286},
            u"IconSprites:Icon_ItemArmorFeet_Icon_ItemArmor_Outfit_HoverboardAppreciation_Feet",
            u"Outfit_HoverboardAppreciation_Feet"
        },
        // Light_025: a leather boot with a cuff
        {{7871, 8815}, u"IconSprites:Icon_ItemArmor_Light_Protogames_Boots", u"Light_Protogames_Boots"},
        // Medium_018: a boot with three buckles and cleats
        {{4283, 4289, 4295}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Boots_02", u"Medium_Armor_Boots_02"},
        // Medium_019
        {{4301, 4307, 4313, 8450}, u"IconSprites:Icon_ItemArmorFeet_Medium_Armor_019_Feet", u"Medium_Armor_019_Feet"},
        // Medium_020: a boot with a cap at the knee
        {
            {4319, 4325, 4331, 8499},
            u"IconSprites:Icon_ItemArmorFeet_Icon_ItemArmor_Outfit_Mechari_Foot", u"Outfit_Mechari_Foot"
        },
        // Medium_022: a boot with a thick sole; not its third color, 4343, which the game gives to some gloves too
        {{1745, 4337}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Boots_04", u"Medium_Armor_Boots_04"},
        // Medium_025: a boot with cartridges at the top
        {{7861}, u"IconSprites:Icon_ItemArmorFeet_Icon_ItemArmor_Outfit_MercMedium_Boots", u"Outfit_MercMedium_Boots"},
        // Medium_026: a metal boot
        {{7878}, u"IconSprites:Icon_ItemArmor_Medium_Protogames_Boots", u"Medium_Protogames_Boots"},
        // Raid_Esper_001: a boot with a flap at the knee
        {
            {613, 7244, 7251},
            u"IconSprites:Icon_ItemArmor_Outfit_EsperColdWarrior_Feet", u"Outfit_EsperColdWarrior_Feet"
        },
        // Raid_Medic_003: a boot on a blade
        {{4748}, u"IconSprites:Icon_ItemArmorFeet_Outfit_DreadMantis_Feet", u"Outfit_DreadMantis_Feet"},

        // hands
        // Heavy_005: a glove with a thick round cuff
        {
            {4439, 4445, 4451, 8495, 9076},
            u"IconSprites:Icon_ItemArmorHands_Icon_ItemArmor_Outfit_HeavyArmor_Gloves", u"Outfit_HeavyArmor_Gloves"
        },
        // Heavy_014: a glove with lamps on the cuff
        {{7899, 8803}, u"IconSprites:Icon_ItemArmor_Heavy_Protogames_Gloves", u"Heavy_Protogames_Gloves"},
        // Light_008: a glove with a rolled cuff
        {
            {1925, 3901, 3909, 5377, 8960},
            u"IconSprites:Icon_ItemArmorHands_Costume_ZootSuit_Hands", u"Costume_ZootSuit_Hands"
        },
        // Light_009: a glove with an edged cuff
        {
            {3912, 3918, 3924, 8378},
            u"IconSprites:Icon_ItemArmorHands_Icon_ItemArmor_Outfit_ItemArmor_LightArmor_Gloves", u"LightArmor_Gloves"
        },
        // Light_015: a glove with two lamps at the wrist
        {{1930, 3968}, u"IconSprites:Icon_ItemArmor_Light_Armor_Gloves_01", u"Light_Armor_Gloves_01"},
        // Light_019: a glove with a pointed cuff
        {
            {4022, 4028, 4034, 8500},
            u"IconSprites:Icon_ItemArmorHands_Icon_ItemArmor_Outfit_Mechari_Gloves", u"Outfit_Mechari_Gloves"
        },
        // Light_025: a glove with holes in the cuff
        {{7873}, u"IconSprites:Icon_ItemArmor_Light_Protogames_Gloves", u"Light_Protogames_Gloves"},
        // Medium_012: a glove with a ringed cuff
        {
            {4215, 4221, 4227, 8311, 8944},
            u"IconSprites:Icon_ItemArmorHands_Costume_CyberGunner_Hands", u"Costume_CyberGunner_Hands"
        },
        // Medium_019
        {
            {4303, 4309, 4315, 8452},
            u"IconSprites:Icon_ItemArmorHands_Medium_Armor_019_Hands", u"Medium_Armor_019_Hands"
        },
        // Medium_026: a metal glove
        {{7880}, u"IconSprites:Icon_ItemArmor_Medium_Protogames_Hands", u"Medium_Protogames_Hands"},
        // Raid_Esper_001: a glove with a disc on the cuff
        {
            {615, 7246, 7253},
            u"IconSprites:Icon_ItemArmor_Outfit_EsperColdWarrior_Hands", u"Outfit_EsperColdWarrior_Hands"
        },
        // Raid_Medic_003
        {{4749}, u"IconSprites:Icon_ItemArmorHands_Outfit_DreadMantis_Hands", u"Outfit_DreadMantis_Hands"},

        // weapons
        // Claws_Generic_017: a broad, gold blade with a white edge
        {{3607, 3611, 3615}, u"IconSprites:Icon_ItemWeapon_Claws_03", u"Claws_03"},
        // Claws_Generic_019: three separate blades
        {{3609, 3613, 3617}, u"IconSprites:Icon_ItemWeapon_Claws_04", u"Claws_04"},
        // Claws_Generic_024: the claws of the Protogames
        {{7867}, u"IconSprites:Icon_ItemWeapon_Claws_Protogames", u"Claws_Protogames"},
        // Heavygun_Generic_024: the launcher of the Protogames
        {{7868}, u"IconSprites:Icon_ItemWeapon_Launcher_Protogames", u"Launcher_Protogames"},
        // Pistols1h_Generic_019: a gray pistol with two barrels
        {{3517, 3520, 3523}, u"IconSprites:Icon_ItemWeaponPistol_Icon_ItemWeapon_Pistol_09", u"Pistol_09"},
        // Pistols1h_Generic_028: the pistols of the Protogames
        {{7869}, u"IconSprites:Icon_ItemWeapon_Pistols_Protogames", u"Pistols_Protogames"},
        // Psyblade_Generic_003: three narrow blades
        {{1354, 3123, 3124}, u"IconSprites:Icon_ItemWeapon_Psyblade_01", u"Psyblade_01"},
        // Psyblade_Generic_007: two half moons
        {{3217, 3247, 3248}, u"IconSprites:Icon_ItemWeapon_Psyblade_02", u"Psyblade_02"},
        // Psyblade_Generic_012
        {{3227, 3228, 3229}, u"IconSprites:Icon_ItemWeapon_Psyblade_02", u"Psyblade_02"},
        // Psyblade_Generic_025: the psyblade of the Protogames
        {{7870}, u"IconSprites:Icon_ItemWeapon_Psyblade_Protogames", u"Psyblade_Protogames"},
        // Psyblade_Ikthian_000: the Ikthian psyblade
        {{1610}, u"IconSprites:Icon_ItemWeaponPsyblade_Icon_ItemWeapon_Ikthian_Psyblade", u"Ikthian_Psyblade"},
        // Resonator_Generic_024: the resonators of the Protogames
        {{7885}, u"IconSprites:Icon_ItemWeapon_Resonators_Protogames", u"Resonators_Protogames"},
        // Sword2h_Generic_029: a tube with green light
        {{7886}, u"IconSprites:Icon_ItemWeapon_Greatsword_Protogames", u"Greatsword_Protogames"},

        // Looks of which a few items have an icon of another part of the body, like boots that show pants. Any icon of
        // the right part will do; these get one that most items with the look have, or many.
        {{3815, 3819}, u"IconSprites:Icon_ItemArmorChest_shirt_0003", u"Chest"},
        {{4535}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_04", u"Chest"},
        {{3860, 4122}, u"IconSprites:Icon_ItemArmorLegs_pants_0004", u"ants_0"},
        {{4142}, u"IconSprites:Icon_ItemArmorLegs_pants_0002", u"ants_0"},
        {{4090}, u"IconSprites:Icon_ItemArmor_Light_Armor_Pants_04", u"ants_0"},
        {{680}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_03", u"ants_0"},
        {{4542}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_04", u"ants_0"},
        {{1138}, u"IconSprites:Icon_ItemArmorFeet_UI_Item_Focal_Boot_001", u"oot"},
        {{3814}, u"IconSprites:Icon_ItemArmorFeet_UI_Item_Arcane_Boot_001", u"oot"},
        {{4086, 4092}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03", u"oot"},
        {{4143}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Boots_04", u"oot"},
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
        u"_Launcher_0",
        u"_Pistol_0",
        u"_Resonator_0",
        u"_2H_Sword_0",
        u"_Greatsword_0",
        u"_Powerfist_0",
        u"_sword1H_0",
        u"_sword2H_0",
    };

/// What the names of the icons for what is worn on the head have in them, one or the other.
static const char16_t* const HEAD[] = {u"Head", u"_Helm", u"_Gas_Mask", u"Hat"};

/// Whether an icon is for something worn on the head.
///
/// @param icon  Its name.
/// @return True if it is.
static bool is_for_head(const char16_t* icon) {
    for (size_t i = 0; i < sizeof HEAD / sizeof HEAD[0]; i++) {
        if (wsmod_icon_name_has(icon, HEAD[i])) {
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
        if (wsmod_icon_name_has(icon, ORDINARY[i])) {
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
const char16_t* wsmod_item_icons_correct(const uint32_t display, const char16_t* icon) {
    if (display == 0 || icon == nullptr) {
        return nullptr;
    }
    const Look* const look = find(display);
    if (look == nullptr || wsmod_icon_name_has(icon, look->fits) || !is_ordinary(icon)) {
        return nullptr;
    }
    // other gear never has a helmet's icon by mistake: what does is a mask that the game gives the look of a glove
    if (is_for_head(icon) && !is_for_head(look->icon)) {
        return nullptr;
    }
    return look->icon;
}
