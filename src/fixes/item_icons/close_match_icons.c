// close_match_icons.c - the list of looks and the icons that come closest (see close_match_icons.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "close_match_icons.h"

#include "icon_name.h"

#include <stddef.h>

/// Where something is worn. Icons are only compared with what is worn in the same place: the game gives some gloves the
/// look of boots, and those are left as they are.
typedef enum {
    HEAD,
    SHOULDERS,
    CHEST,
    LEGS,
    FEET,
    HANDS,
    WEAPON,
} Place;

/// What a thing is, as far as an icon should tell.
typedef enum {
    // heads
    EYEWEAR, ///< Goggles, glasses, a visor on a strap.
    HOOD, ///< Something soft over the head, with or without a mask.
    HELMET, ///< Something hard, also a mask over the whole face.
    FRAME, ///< Goes around the face and leaves it free. No icon for ordinary helmets shows one.
    HAT, ///< The same.

    // shoulders
    DOME, ///< Round, like half a helmet.
    PLATE, ///< A bent plate.
    DEVICE, ///< Something that only its own model has: eyes, a canister, a fan, a glowing ring.

    // chests, legs, feet, and hands
    CLOTH, ///< Cloth or leather.
    ARMOR, ///< Plates of metal.
    SHOE, ///< Ends below the ankle. No boot does, but there are icons that show one.

    // weapons
    TWO_BLADES, ///< Psyblades, by their blades.
    THREE_BLADES,
    FOUR_BLADES, ///< Four or more, bent.
    STAR, ///< Straight points all around.
    DISC,
    ONE_CLAW, ///< Claws, by theirs.
    TWO_CLAWS,
    THREE_CLAWS, ///< Three or more.
} Kind;

/// An icon for ordinary gear.
typedef struct {
    const char16_t* piece; ///< What its name has in it.
    Place place; ///< Where that is worn.
    Kind kind; ///< What it shows.
} OrdinaryIcon;

/// The first that fits counts. The plain icons for shoulders are not in it: they are vague, but wrong for none.
static const OrdinaryIcon ORDINARY[] = {
        {u"goggles_0", HEAD, EYEWEAR},
        {u"_Medium_Armor_Helm_04", HEAD, EYEWEAR},
        {u"_Medium_Armor_Helm_02", HEAD, HOOD},
        {u"_Light_Armor_Helm_02", HEAD, HOOD},
        {u"_Light_Armor_Helm_04", HEAD, HOOD},
        {u"_Armor_Helm_0", HEAD, HELMET}, // all others
        {u"_Medium_Armor_019_Head", HEAD, HELMET},
        {u"_Light_Armor_Shoulders_01", SHOULDERS, DOME},
        {u"_Light_Armor_Shoulders_03", SHOULDERS, DOME},
        {u"_Light_Armor_Shoulders_04", SHOULDERS, DOME},
        {u"_Light_Armor_Shoulders_05", SHOULDERS, PLATE},
        {u"_Medium_Armor_Shoulders_03", SHOULDERS, PLATE},
        {u"_Armor_Shoulders_0", SHOULDERS, DEVICE},
        {u"_shirt_0", CHEST, CLOTH},
        {u"_Medium_Armor_Chest_03", CHEST, ARMOR},
        {u"_Heavy_Armor_Chest_0", CHEST, ARMOR},
        {u"_Armor_Chest_0", CHEST, CLOTH},
        {u"_pants_0", LEGS, CLOTH},
        {u"_Heavy_Armor_Pants_0", LEGS, ARMOR},
        {u"_Medium_Armor_Pants_0", LEGS, CLOTH},
        {u"_Light_Armor_Pants_01", LEGS, CLOTH},
        {u"_boot_0", FEET, SHOE},
        {u"_Heavy_Armor_Boots_0", FEET, ARMOR},
        {u"_Armor_Boots_0", FEET, CLOTH},
        {u"_Boot_001", FEET, CLOTH},
        {u"_Heavy_Armor_Gloves_0", HANDS, ARMOR},
        {u"_Armor_Gloves_0", HANDS, CLOTH},
        {u"_glove_0", HANDS, CLOTH},
        {u"_Glove_001", HANDS, CLOTH},
        {u"_Psyblade_001", WEAPON, FOUR_BLADES},
        {u"_Psyblade_01", WEAPON, THREE_BLADES},
        {u"_Psyblade_02", WEAPON, TWO_BLADES},
        {u"_Psyblade_03", WEAPON, STAR},
        {u"_Psyblade_04", WEAPON, DISC},
        {u"_Psyblade_05", WEAPON, FOUR_BLADES},
        {u"_Claws_001", WEAPON, THREE_CLAWS},
        {u"_Claws_04", WEAPON, THREE_CLAWS},
        {u"_Claws_01", WEAPON, TWO_CLAWS},
        {u"_Claws_02", WEAPON, TWO_CLAWS},
        {u"_Claws_03", WEAPON, ONE_CLAW},
    };

/// The most looks (its colors, and those of models of the same shape) that a model has.
#define MOST_DISPLAYS 6

/// A model.
typedef struct {
    Place place; ///< Where it is worn.
    Kind kind; ///< What it is.
    uint32_t displays[MOST_DISPLAYS]; ///< Its rows in ItemDisplay; 0 for none.
    const char16_t* icon; ///< The icon that comes closest.
} Look;

static const Look LOOKS[] = {
        // heads: frames around the face
        {
            HEAD, FRAME, {301, 3975, 3981},
            u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_CuteFun_Head"
        }, // Light_016
        {
            HEAD, FRAME, {682, 1291, 4261, 6979},
            u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_CuteFun_Head"
        }, // Medium_015
        {
            HEAD, FRAME, {1182, 4367, 4368},
            u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_CuteFun_Head"
        }, // Focal_002
        // glasses
        {HEAD, EYEWEAR, {4089, 4095, 4101}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_04"}, // Light_014
        // hoods with a breathing mask
        {HEAD, HOOD, {4041, 4047, 4053}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_02"}, // Light_020
        {HEAD, HOOD, {1763}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_02"}, // Defiance_Scientist_000
        {HEAD, HOOD, {3072, 3078}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_02"}, // Exile_Exile_Blackhood
        // cloth around the head
        {HEAD, HOOD, {601, 4061, 4067}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_02"}, // Light_023
        {HEAD, HOOD, {1232}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_02"}, // Reflex_004
        {HEAD, HOOD, {322, 7983}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_02"}, // Reflex_Spellslinger_001
        // masks and helmets with a smooth face
        {HEAD, HELMET, {3940, 3946, 3952, 8952}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_03"}, // Light_011
        {HEAD, HELMET, {3958, 3964}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_03"}, // Light_012
        {HEAD, HELMET, {4618, 4624, 4630}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_03"}, // Raid_Spellslinger_001
        {HEAD, HELMET, {1754}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_03"}, // Imperium_Soldier_000
        {
            HEAD, HELMET, {3039, 3040, 3041},
            u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_03"
        }, // Dominion_SoldierHelm_000
        {HEAD, HELMET, {2594}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_03"}, // Dominion_Dominion_Commander
        // round helmets
        {HEAD, HELMET, {4005, 4011, 4017}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_01"}, // Light_018
        {HEAD, HELMET, {4218, 4224, 4230}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_01"}, // Medium_012
        {HEAD, HELMET, {4256, 4257, 4258}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_01"}, // Medium_014
        {HEAD, HELMET, {4497, 4503, 4509}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_01"}, // Heavy_008
        {HEAD, HELMET, {3097, 3098}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_01"}, // Dominion_SoldierHelm_001
        // a helmet with ears and an antenna
        {HEAD, HELMET, {4352, 4358, 4364}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_03"}, // Medium_021
        // helmets that leave the face open, or show it
        {HEAD, HELMET, {1130, 1137}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_05"}, // Medium_024
        {HEAD, HELMET, {3038}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Helm_05"}, // Helm_ShipHand_Bubble
        // closed helmets of metal
        {HEAD, HELMET, {4459, 4466, 4472}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_01"}, // Heavy_006
        {HEAD, HELMET, {4478, 4485, 4491}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_01"}, // Heavy_007
        {HEAD, HELMET, {4762, 4768, 4774}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_01"}, // Raid_Engineer_001
        {HEAD, HELMET, {4780, 4786, 4792}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_01"}, // Raid_Engineer_002
        {HEAD, HELMET, {4588, 4594, 4606, 4612}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_01"}, // Raid_Warrior_003
        {
            HEAD, HELMET, {3099, 3100, 3101},
            u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_01"
        }, // Dominion_SoldierHelm_002
        // helmets with wings
        {HEAD, HELMET, {4690, 4695, 4702}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_02"}, // Raid_Stalker_001
        {HEAD, HELMET, {4745}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_02"}, // Raid_Medic_002
        {HEAD, HELMET, {4756}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Helm_02"}, // Raid_Medic_004
        // a helmet with a slit
        {HEAD, HELMET, {2242}, u"IconSprites:Icon_ItemArmor_Light_Armor_Helm_05"}, // Outfit_Osun_001
        // a helmet with a crest
        {HEAD, HELMET, {4372, 4378, 4383}, u"IconSprites:Icon_ItemArmor_Ascendancy_Helm"}, // Heavy_001
        // a cap with flaps
        {
            HEAD, HAT, {1203, 1350},
            u"IconSprites:Icon_ItemArmorHead_Icon_ItemArmor_Outfit_MercMedium_Head"
        }, // Arcane_003
        // a cap with a peak
        {HEAD, HAT, {7146, 8782}, u"IconSprites:Icon_ItemArmorHead_Costume_Biosuit_Head"}, // Dominion_Dominion_Settler

        // shoulders
        {SHOULDERS, DOME, {3882, 3883}, u"IconSprites:Icon_ItemArmor_Light_Armor_Shoulders_01"}, // Light_002
        {SHOULDERS, DOME, {4073, 4079, 4085}, u"IconSprites:Icon_ItemArmor_Light_Armor_Shoulders_01"}, // Light_013
        {SHOULDERS, DOME, {4091, 4097, 4103}, u"IconSprites:Icon_ItemArmor_Light_Armor_Shoulders_01"}, // Light_014
        {SHOULDERS, DOME, {4025, 4031, 4037}, u"IconSprites:Icon_ItemArmor_Light_Armor_Shoulders_01"}, // Light_019
        {SHOULDERS, DOME, {4043, 4049, 4055}, u"IconSprites:Icon_ItemArmor_Light_Armor_Shoulders_01"}, // Light_020
        {SHOULDERS, DOME, {4235, 4241, 4247}, u"IconSprites:Icon_ItemArmor_Light_Armor_Shoulders_01"}, // Medium_013
        {SHOULDERS, DOME, {4288, 4294, 4300}, u"IconSprites:Icon_ItemArmor_Light_Armor_Shoulders_01"}, // Medium_018
        {SHOULDERS, DOME, {1748, 4342, 4348}, u"IconSprites:Icon_ItemArmor_Light_Armor_Shoulders_01"}, // Medium_022
        {SHOULDERS, PLATE, {3884, 3885, 9090}, u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"}, // Light_005
        {
            SHOULDERS, PLATE, {328, 3932, 3938, 7027, 7032, 8789},
            u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"
        }, // Light_010
        {
            SHOULDERS, PLATE, {444, 522, 1154, 3945, 3951},
            u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"
        }, // Light_011
        {SHOULDERS, PLATE, {3957, 3963}, u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"}, // Light_012
        {SHOULDERS, PLATE, {1932, 3971}, u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"}, // Light_015
        {SHOULDERS, PLATE, {303, 3977, 3983, 8893}, u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"}, // Light_016
        {SHOULDERS, PLATE, {3989, 3995, 4001}, u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"}, // Light_017
        {SHOULDERS, PLATE, {4007, 4013, 4019}, u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"}, // Light_018
        {SHOULDERS, PLATE, {4148, 4153, 4158}, u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"}, // Medium_007
        {SHOULDERS, PLATE, {530, 1393, 4179, 4185}, u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"}, // Medium_009
        {SHOULDERS, PLATE, {669, 1321, 4207, 4212}, u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"}, // Medium_011
        {SHOULDERS, PLATE, {4217, 4223, 4229}, u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"}, // Medium_012
        {SHOULDERS, PLATE, {681, 1290, 4264, 6982}, u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"}, // Medium_015
        {SHOULDERS, PLATE, {1237, 1399}, u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"}, // Medium_016
        {SHOULDERS, PLATE, {472, 502, 1136}, u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"}, // Medium_024
        {SHOULDERS, PLATE, {4371, 4377, 4384}, u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"}, // Heavy_001
        {SHOULDERS, PLATE, {4389, 4395, 4401}, u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"}, // Heavy_002
        {SHOULDERS, PLATE, {4458, 4465, 4471}, u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"}, // Heavy_006
        {SHOULDERS, PLATE, {4477, 4483, 4490}, u"IconSprites:Icon_ItemArmorShoulders_shoulder_0002"}, // Heavy_007

        // chests
        {CHEST, CLOTH, {3708, 3852, 3856}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_01"}, // Medium_003
        {CHEST, CLOTH, {4136, 4140}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_01"}, // Medium_006
        {CHEST, CLOTH, {4160, 4165, 4173}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_01"}, // Medium_008
        {CHEST, CLOTH, {449, 504, 1139, 4189, 4195}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_01"}, // Medium_010
        {CHEST, CLOTH, {678, 1287, 4262, 6980}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_01"}, // Medium_015
        {CHEST, CLOTH, {4266, 4272, 4278}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_01"}, // Medium_017
        {CHEST, CLOTH, {42, 69, 3838, 3842}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_01"}, // Medium_001
        {CHEST, CLOTH, {4196, 4219, 4225}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_02"}, // Medium_012
        {CHEST, CLOTH, {4124, 4128, 4132}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_02"}, // Medium_005
        {CHEST, CLOTH, {3954, 3960}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_05"}, // Light_012
        {CHEST, CLOTH, {3871, 3876, 3880}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_05"}, // Light_022
        {CHEST, CLOTH, {4231, 4237, 4243}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_05"}, // Medium_013
        {CHEST, CLOTH, {3985, 3991, 3997}, u"IconSprites:Icon_ItemArmor_Light_Armor_Chest_05"}, // Light_017
        {CHEST, CLOTH, {4003, 4009, 4015}, u"IconSprites:Icon_ItemArmor_Light_Armor_Chest_05"}, // Light_018
        {CHEST, ARMOR, {77, 1885, 4373, 4379}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_02"}, // Heavy_001
        {CHEST, ARMOR, {106, 4404, 4409, 4415}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_02"}, // Heavy_003
        {CHEST, ARMOR, {4454, 4461, 4467}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_01"}, // Heavy_006
        {CHEST, ARMOR, {1893, 4529, 4535}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_01"}, // Heavy_010
        {CHEST, ARMOR, {4775, 4781, 4787}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_01"}, // Raid_Engineer_002
        {CHEST, ARMOR, {4595}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_01"}, // Raid_Warrior_002
        {
            CHEST, ARMOR, {4583, 4589, 4601, 4607},
            u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_01"
        }, // Raid_Warrior_003
        {CHEST, ARMOR, {112, 1888, 4424, 4430}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_03"}, // Heavy_004
        {CHEST, ARMOR, {4108, 4112, 4116}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_04"}, // Medium_023
        {CHEST, ARMOR, {4757, 4763, 4769}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_04"}, // Raid_Engineer_001
        {CHEST, ARMOR, {607, 7174, 7180}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Chest_04"}, // Raid_Warrior_001
        {CHEST, ARMOR, {4721, 4727, 4733}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_03"}, // Raid_Medic_001
        {CHEST, ARMOR, {4739}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_03"}, // Raid_Medic_002
        {CHEST, ARMOR, {4751}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_03"}, // Raid_Medic_004
        {CHEST, ARMOR, {4685, 4691, 4696}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_03"}, // Raid_Stalker_001
        {CHEST, ARMOR, {4703, 4709, 4715}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Chest_03"}, // Raid_Stalker_002

        // legs
        {LEGS, CLOTH, {133, 4386, 4392, 4398}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_04"}, // Heavy_002
        {LEGS, CLOTH, {4437, 4443, 4449, 8493}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_04"}, // Heavy_005
        {LEGS, CLOTH, {4511, 4517, 4523, 7890, 8469}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_04"}, // Heavy_009
        {LEGS, CLOTH, {4542, 4548, 4554}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_04"}, // Heavy_011
        {LEGS, CLOTH, {44, 71, 3840, 3844, 8847}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_04"}, // Medium_001
        {LEGS, CLOTH, {3709, 3853, 3857, 8502}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_04"}, // Medium_003
        {LEGS, CLOTH, {4161, 4166, 4170}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_04"}, // Medium_008
        {LEGS, CLOTH, {4234, 4240, 4246}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_04"}, // Medium_013
        {LEGS, CLOTH, {4287, 4293, 4299}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_04"}, // Medium_018
        {LEGS, CLOTH, {4323, 4329, 4335}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_04"}, // Medium_020
        {LEGS, CLOTH, {609, 7176, 7182}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Pants_04"}, // Raid_Warrior_001
        {LEGS, ARMOR, {75, 1886, 4374, 4380}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Pants_01"}, // Heavy_001
        {LEGS, ARMOR, {114, 1889, 4425, 4431}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Pants_01"}, // Heavy_004
        {LEGS, ARMOR, {1894, 4530, 4536}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Pants_01"}, // Heavy_010
        {LEGS, ARMOR, {108, 4407, 4410, 4416}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Pants_02"}, // Heavy_003
        {LEGS, ARMOR, {4474, 4480, 4487}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Pants_03"}, // Heavy_007
        {LEGS, ARMOR, {4776, 4782, 4788}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Pants_03"}, // Raid_Engineer_002
        {LEGS, ARMOR, {4455, 4462, 4468}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Pants_04"}, // Heavy_006
        {LEGS, ARMOR, {4269, 4275, 4281}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Pants_04"}, // Medium_017
        {LEGS, ARMOR, {4758, 4764, 4770}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Pants_04"}, // Raid_Engineer_001
        {LEGS, ARMOR, {4686, 4697, 4698}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Pants_04"}, // Raid_Stalker_001
        {
            LEGS, ARMOR, {4584, 4590, 4596, 4602, 4608},
            u"IconSprites:Icon_ItemArmor_Heavy_Armor_Pants_04"
        }, // Raid_Warrior_002

        // feet
        {FEET, CLOTH, {82, 3814, 3818, 8775}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_01"}, // Light_001
        {FEET, CLOTH, {93}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_01"}, // Light_003
        {FEET, CLOTH, {7, 3826}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_01"}, // Light_005
        {FEET, CLOTH, {3886, 3893, 3896}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_01"}, // Light_007
        {FEET, CLOTH, {440, 518, 1150, 3941, 3947}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_01"}, // Light_011
        {FEET, CLOTH, {1929, 3966}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_01"}, // Light_015
        {FEET, CLOTH, {298, 1335, 3972, 3978, 8880}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_01"}, // Light_016
        {FEET, CLOTH, {4002, 4008, 4014}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_01"}, // Light_018
        {FEET, CLOTH, {4020, 4026, 4032}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_01"}, // Light_019
        {FEET, CLOTH, {3858, 3864, 3868}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_01"}, // Light_021
        {FEET, CLOTH, {3870, 3877, 3881}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_01"}, // Light_022
        {FEET, CLOTH, {596, 4056, 4062}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_01"}, // Light_023
        {FEET, CLOTH, {544, 1177, 1226, 1265}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_01"}, // Focal_002
        {FEET, CLOTH, {45, 68, 3841, 3845, 8793}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03"}, // Medium_001
        {FEET, CLOTH, {47, 3847, 4105}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03"}, // Medium_002
        {FEET, CLOTH, {3707, 3851, 3855}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03"}, // Medium_003
        {FEET, CLOTH, {4127, 4131, 4135, 8961}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03"}, // Medium_005
        {FEET, CLOTH, {4139, 4143}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03"}, // Medium_006
        {FEET, CLOTH, {4147, 4152, 4157, 8956}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03"}, // Medium_007
        {FEET, CLOTH, {4162, 4167, 4171}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03"}, // Medium_008
        {FEET, CLOTH, {526, 4175, 4181}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03"}, // Medium_009
        {
            FEET, CLOTH, {448, 503, 1138, 1280, 4188, 4194},
            u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03"
        }, // Medium_010
        {FEET, CLOTH, {665, 1317, 4202, 4208}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03"}, // Medium_011
        {FEET, CLOTH, {4214, 4220, 4226}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03"}, // Medium_012
        {FEET, CLOTH, {4232, 4238, 4244}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03"}, // Medium_013
        {FEET, CLOTH, {1907, 1912, 4252}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03"}, // Medium_014
        {FEET, CLOTH, {1233, 1395}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03"}, // Medium_016
        {FEET, CLOTH, {4110, 4114, 4118, 8836}, u"IconSprites:Icon_ItemArmor_Light_Armor_Boots_03"}, // Medium_023
        {FEET, ARMOR, {4561, 4567, 4573}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Boots_01"}, // Heavy_012
        {FEET, ARMOR, {4759, 4765, 4771}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Boots_01"}, // Raid_Engineer_001
        {FEET, ARMOR, {4777, 4783, 4789}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Boots_01"}, // Raid_Engineer_002
        {FEET, ARMOR, {606, 7173, 7179}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Boots_01"}, // Raid_Warrior_001
        {
            FEET, ARMOR, {4585, 4591, 4597, 4603, 4609},
            u"IconSprites:Icon_ItemArmor_Heavy_Armor_Boots_01"
        }, // Raid_Warrior_002
        {FEET, ARMOR, {4460, 4463, 4469}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Boots_02"}, // Heavy_006
        {FEET, ARMOR, {4475, 4481, 4488}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Boots_02"}, // Heavy_007
        {FEET, ARMOR, {4494, 4500, 4506}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Boots_02"}, // Heavy_008
        {FEET, ARMOR, {4543, 4549, 4555}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Boots_03"}, // Heavy_011
        {FEET, ARMOR, {4687, 4692, 4699}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Boots_03"}, // Raid_Stalker_001

        // hands
        {HANDS, CLOTH, {43, 3839, 3843}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Gloves_03"}, // Medium_001
        {HANDS, CLOTH, {4125, 4129, 4133}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Gloves_03"}, // Medium_005
        {HANDS, CLOTH, {4159, 4164, 4169}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Gloves_03"}, // Medium_008
        {HANDS, CLOTH, {528, 1391, 4177, 4183}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Gloves_03"}, // Medium_009
        {HANDS, CLOTH, {4233, 4239, 4245}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Gloves_03"}, // Medium_013
        {HANDS, CLOTH, {4285, 4291, 4297}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Gloves_03"}, // Medium_018
        {HANDS, CLOTH, {4111, 4115, 4119}, u"IconSprites:Icon_ItemArmor_Medium_Armor_Gloves_03"}, // Medium_023
        {HANDS, ARMOR, {107, 4405, 4412, 4418}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Gloves_01"}, // Heavy_003
        {HANDS, ARMOR, {4476, 4482, 4489}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Gloves_01"}, // Heavy_007
        {HANDS, ARMOR, {1896, 4532, 4538}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Gloves_01"}, // Heavy_010
        {HANDS, ARMOR, {4778, 4784, 4790}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Gloves_01"}, // Raid_Engineer_002
        {
            HANDS, ARMOR, {4586, 4592, 4598, 4604, 4610},
            u"IconSprites:Icon_ItemArmor_Heavy_Armor_Gloves_01"
        }, // Raid_Warrior_002
        {HANDS, ARMOR, {113, 1891, 4427, 4433}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Gloves_02"}, // Heavy_004
        {HANDS, ARMOR, {4457, 4464, 4470}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Gloves_02"}, // Heavy_006
        {HANDS, ARMOR, {4495, 4501, 4507}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Gloves_02"}, // Heavy_008
        {HANDS, ARMOR, {4544, 4550, 4556}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Gloves_02"}, // Heavy_011
        {HANDS, ARMOR, {4388, 4394, 4400}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Gloves_03"}, // Heavy_002
        {HANDS, ARMOR, {4513, 4519, 4525}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Gloves_03"}, // Heavy_009
        {HANDS, ARMOR, {4562, 4568, 4574}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Gloves_03"}, // Heavy_012
        {HANDS, ARMOR, {4760, 4766, 4772}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Gloves_03"}, // Raid_Engineer_001
        {HANDS, ARMOR, {608, 7175, 7181}, u"IconSprites:Icon_ItemArmor_Heavy_Armor_Gloves_03"}, // Raid_Warrior_001

        // weapons
        {WEAPON, THREE_BLADES, {578, 3245, 3246}, u"IconSprites:Icon_ItemWeapon_Psyblade_01"}, // Psyblade_Generic_000
        {WEAPON, THREE_BLADES, {3156, 3158, 3159}, u"IconSprites:Icon_ItemWeapon_Psyblade_01"}, // Psyblade_Generic_008
        {WEAPON, THREE_BLADES, {3148, 3149, 3150}, u"IconSprites:Icon_ItemWeapon_Psyblade_01"}, // Psyblade_Generic_009
        {WEAPON, THREE_BLADES, {3567, 3571, 3575}, u"IconSprites:Icon_ItemWeapon_Psyblade_01"}, // Psyblade_Generic_019
        {WEAPON, TWO_BLADES, {3580, 3584, 3588}, u"IconSprites:Icon_ItemWeapon_Psyblade_02"}, // Psyblade_Generic_024
        {WEAPON, FOUR_BLADES, {1353, 3121, 3122}, u"IconSprites:Icon_ItemWeapon_Psyblade_05"}, // Psyblade_Generic_002
        {WEAPON, FOUR_BLADES, {1357, 3225, 3226}, u"IconSprites:Icon_ItemWeapon_Psyblade_05"}, // Psyblade_Generic_006
        {WEAPON, FOUR_BLADES, {3579, 3583, 3587}, u"IconSprites:Icon_ItemWeapon_Psyblade_05"}, // Psyblade_Generic_023
        {
            WEAPON, FOUR_BLADES, {1352, 3589, 3593, 7152},
            u"IconSprites:Icon_ItemWeapon_Psyblade_05"
        }, // Psyblade_Raid_001
        {WEAPON, STAR, {1355, 3151, 3152}, u"IconSprites:Icon_ItemWeapon_Psyblade_03"}, // Psyblade_Generic_004
        {WEAPON, STAR, {1356, 3202, 3203}, u"IconSprites:Icon_ItemWeapon_Psyblade_03"}, // Psyblade_Generic_005
        {WEAPON, STAR, {3114, 3116, 3117}, u"IconSprites:Icon_ItemWeapon_Psyblade_03"}, // Psyblade_Generic_010
        {WEAPON, STAR, {3565, 3569, 3573}, u"IconSprites:Icon_ItemWeapon_Psyblade_03"}, // Psyblade_Generic_017
        {WEAPON, STAR, {3568, 3572, 3576}, u"IconSprites:Icon_ItemWeapon_Psyblade_03"}, // Psyblade_Generic_020
        {WEAPON, STAR, {3577, 3581, 3585}, u"IconSprites:Icon_ItemWeapon_Psyblade_03"}, // Psyblade_Generic_021
        {WEAPON, DISC, {3556, 3560, 3564, 8900}, u"IconSprites:Icon_ItemWeapon_Psyblade_04"}, // Psyblade_Generic_016
        {WEAPON, DISC, {3578, 3582, 3586}, u"IconSprites:Icon_ItemWeapon_Psyblade_04"}, // Psyblade_Generic_022
        {WEAPON, DISC, {3590, 3591, 3592}, u"IconSprites:Icon_ItemWeapon_Psyblade_04"}, // Psyblade_Raid_002
        {WEAPON, TWO_CLAWS, {1067, 3350, 3351}, u"IconSprites:Icon_ItemWeapon_Claws_02"}, // Claws_Generic_005
        {WEAPON, TWO_CLAWS, {2195, 3599, 3603}, u"IconSprites:Icon_ItemWeapon_Claws_02"}, // Claws_Generic_006
        {WEAPON, TWO_CLAWS, {3621, 3625, 3635}, u"IconSprites:Icon_ItemWeapon_Claws_02"}, // Claws_Generic_023
        {WEAPON, THREE_CLAWS, {1066, 3356, 3357}, u"IconSprites:Icon_ItemWeapon_Claws_04"}, // Claws_Generic_004
        {WEAPON, THREE_CLAWS, {3619, 3623, 3633}, u"IconSprites:Icon_ItemWeapon_Claws_04"}, // Claws_Generic_021
    };

/// Finds what an icon shows.
///
/// @param icon  Its name.
/// @return It, or nullptr if it is not one for ordinary gear, or a plain one.
static const OrdinaryIcon* find_icon(const char16_t* icon) {
    for (size_t i = 0; i < sizeof ORDINARY / sizeof ORDINARY[0]; i++) {
        if (wsmod_icon_name_has(icon, ORDINARY[i].piece)) {
            return &ORDINARY[i];
        }
    }
    return nullptr;
}

/// Finds what has a look.
///
/// @param display  The look, not 0.
/// @return It, or nullptr if it is not in the list.
static const Look* find_look(const uint32_t display) {
    for (size_t i = 0; i < sizeof LOOKS / sizeof LOOKS[0]; i++) {
        for (size_t color = 0; color < MOST_DISPLAYS; color++) {
            if (LOOKS[i].displays[color] == display) {
                return &LOOKS[i];
            }
        }
    }
    return nullptr;
}

/// Looks it up, then at what its icon shows.
const char16_t* wsmod_item_icons_close_match(const uint32_t display, const char16_t* icon) {
    if (display == 0 || icon == nullptr) {
        return nullptr;
    }
    const Look* const look = find_look(display);
    const OrdinaryIcon* const shown = look != nullptr ? find_icon(icon) : nullptr;
    if (shown == nullptr || shown->place != look->place || shown->kind == look->kind) {
        return nullptr;
    }
    return look->icon;
}
