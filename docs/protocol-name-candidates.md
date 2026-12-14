# Candidate names for the unnamed messages

Generated 2026-12-13 by `/mnt/storage/WildStar/protocol_mining/tools/build_report.py` from the analyst results, the Gemma passes (two servers, see
`protocol-findings.md`, "How this was produced") and the Lua event links. **These are proposals for review, not facts.** Live-verified names are in
`protocol-findings.md`; the field-level proposals are in `protocol-field-candidates.md`.

How to read the tiers: tier 1 was seen on the wire; tier 2 has a Lua event fired from the message whose name shares a word with the proposal (the event
link comes from the client's call graph); tier 3 is a consensus of several analyses from the code only; tier 4 gives the same name to more than one
message, so at most one of them is right; tier 5 is a single proposal.

## Tier 1: seen live (details in `protocol-findings.md`)
| Id | Proposal | Evidence | Confidence |
|---|---|---|---|
| 0x01a7 | ServerItemDurabilityUpdate | live: ItemDurabilityUpdate event fires; durability ratio falls 0.66 to 0.60 over successive hits; two different item guids seen (0x207d3, 0x207d7) | high |
| 0x082e | (client store request, no payload) | live: sent when the store opens, answered by 0x098e | medium |
| 0x0879 | (unit engaged by a unit; upstream `ServerUnitAware`) | live: creature id then the player, 17 of 17 samples; sent just before 0x093e on the first hit, and ~80 ms after the creature's `UnitEnteredCombat` true; no event. Name from upstream, purpose not confirmed | low to medium |
| 0x08f5 | ServerUnitStealth {UnitId, Stealthed bool} | live, 20 samples: fires CombatLogStealth; 1 when stealth begins, 0 when it ends, and every 0 arrives in the same millisecond as ServerSpellBuffRemove (0x0811) on the player; on the Bezgelor server, stealthing in combat is followed 0.1-0.2 s later by `UnitEnteredCombat` false (server behaviour, not necessarily retail). Matches upstream. Only the player's own unit id seen | high |
| 0x093e | ServerUnitTagOwner | live: follows the first hit on a creature; second field is the attacking player (Bezgelor already names it) | high |
| 0x098e | (store loyalty rewards reply) | live: answers client 0x082e when the store opens; entry text "Title: Smart Shopper" | low |

## Tier 0: already named upstream (30), see `protocol-upstream-comparison.md`

0x0073 ClientPetBarCommand, 0x007e ServerItemModified, 0x00b6 ClientItemBankOperation, 0x00fb ClientUnknown0x00FB, 0x00ff ClientPurchaseFlightPath, 0x014c ClientRepairItems, 0x014d ServerRepairCompleted, 0x0167 ClientSellJunkToVendor, 0x016d ServerBindPoint, 0x0186 ServerFlightPathAdd, 0x0187 ServerFlightPathClear, 0x019c ServerUnlockedAmps, 0x01a7 ServerItemDurabilityUpdate, 0x01b0 ClientVehicleBoard, 0x0459 ClientZoneMapPing, 0x045a ServerZoneMapPing, 0x0461 ServerQuestShareResult, 0x0512 ClientHousingNeighbourInvite, 0x0513 ClientHousingNeighbourInviteResponse, 0x0567 ServerItemFlags, 0x068a ClientPetCommand, 0x082e ClientStorefrontRequestHistory, 0x083a ServerTaxiLanding, 0x0879 ServerUnitAware, 0x0889 ServerUnitFlags, 0x08f5 ServerUnitStealth, 0x093e ServerUnitTagOwner, 0x098a ServerStoreError, 0x098c ServerStorePurchaseOfferResult, 0x098e ServerStorePurchaseHistory

## Tier 2: an event fired from the message supports the name (32)

| Id | Proposed name | Other proposals | Events fired | Gemma verify | Votes |
|---|---|---|---|---|---|
| 0x00b0 | S2C_GenericFloater | S2C_GenericFloater, ServerGenericFloater, ServerItemCreatedFloater | GenericFloater | supported | 2 |
| 0x00df | DatacubeUpdated | DatacubeUpdated, ServerDatacubeClear, ServerDatacubeUpdated | DatacubeUpdated | - | 3 |
| 0x00ee | ServerElderPointsLimitReached | ElderPointsLimitReached, ServerElderPointsLimitReached | ElderPointsLimitReached | - | 4 |
| 0x0101 | ServerForceResurrect | ForceResurrect, ServerForceResurrect | ForceResurrect | - | 4 |
| 0x0110 | ServerUnitGenericError (corrected: ServerGenericError is 0x0106) | ServerGenericError, ServerUnitGenericError | GenericError | - | 3 |
| 0x0160 | ServerScriptResurrect | S2C_ScriptResurrect, ServerScriptResurrect | ScriptResurrect | - | 4 |
| 0x016b | ServerActionBarShortcutUpdate | S2C_ShowActionBarShortcut, ServerActionBarShortcutSetUpdate, ServerActionBarShortcutUpdate | ShowActionBarShortcut | - | 4 |
| 0x01a4 | ServerElderPointsGained | ElderPointsUpdate, ServerElderPointsGained, ServerUpdatePlayerProgress | ElderPointsGained, ChannelUpdate_Progress | supported | 2 |
| 0x01a6 | ServerUpdateGearScore | S2C_UpdateGearScore, ServerGearScoreUpdate, ServerUpdateGearScore | UpdateGearScore | - | 4 |
| 0x036f | ServerSubZoneChanged | EntityStateUpdate, ServerClientEventTrigger, ServerSubZoneChanged | SubZoneChanged | supported | 2 |
| 0x042a | ServerGroupLeaderPhaseChanged | GroupLeaderPhaseChanged, ServerGroupLeaderPhaseChanged | GroupLeaderPhaseChanged | - | 4 |
| 0x0431 | ServerGroupMarkUnitList | S2C_GroupSetMark, ServerGroupMarkUnitList, ServerGroupMarkerUpdate | Group_SetMark | - | 3 |
| 0x0436 | ServerGroupMemberMatchingPenaltyUpdate | S2C_MatchingPenaltyUpdated, ServerGroupMemberMatchingPenaltyUpdate, ServerMatchingPenaltyUpdated | MatchingPenaltyUpdated | - | 3 |
| 0x0438 | ServerGroupMemberOrderChanged | Group_MemberOrderChanged, ServerGroupMemberOrderChanged | Group_MemberOrderChanged | - | 4 |
| 0x043a | ServerGroupMentorLeftAOI {milliseconds u32, timerStop bool} | S2C_Group_MentorLeftAOI, ServerGroupMentorLeftAOI | Group_MentorLeftAOI | - | 3 |
| 0x0441 | ServerGroupMentorRelationship | ServerGroupMentorChange, ServerGroupMentorRelationship | Group_Operation_Result, Group_MentorRelationship, Group_Mentor | supported | 2 |
| 0x056b | ServerItemModified | S2C_ItemModified, ServerItemModified | ItemModified | - | 3 |
| 0x056c | ServerItemModified | ServerItemModified | ItemModified | supported | 2 |
| 0x056d | ServerItemModified | S2C_ItemUpdate, ServerItemModified | ItemModified | supported | 2 |
| 0x05a0 | EldanForgeResult | EldanForgeResult, ServerEldanForgeResult | EldanForgeResult | - | 3 |
| 0x063f | ServerCountdown | ServerCountdown, ServerCountdownTick | CountdownTick | supported | 1 |
| 0x0687 | (not a separate message: shares dispatcher case 0x1403f0bdd with 0x0688, which Bezgelor already names ServerPendingWorldRemovalCancel) | S2C_PendingWorldRemovalCancel, ServerPendingWorldRemovalCancel | PendingWorldRemovalCancel | - | 3 |
| 0x06df | S2C_PrimalMatrixUpdated | S2C_PrimalMatrixUpdated, ServerCharacterEldanAugmentationsUpdated | CharacterEldanAugmentationsUpdated, PrimalMatrixUpdated | supported | 2 |
| 0x088a | UnitMiniMapMarkerChanged | ServerEntityMiniMapMarker, ServerUnitMiniMapMarkerChanged, UnitMiniMapMarkerChanged | UnitMiniMapMarkerChanged | - | 4 |
| 0x0897 | ServerUnitEvaded {unit u32, reason u32} | ServerEntityEvade, ServerUnitEvaded, UnitEvaded | UnitEvaded | - | 3 |
| 0x08a8 | ServerUnitNameChanged | ServerEntityCreatureChange, ServerUnitNameChanged, ServerUnitVisualChanged | UnitNameChanged | supported | 2 |
| 0x08ac | UnitMiniMapMarkerChanged | ServerEntityMiniMapMarkerHidden, ServerUnitMiniMapMarkerChanged, UnitMiniMapMarkerChanged | UnitMiniMapMarkerChanged | - | 4 |
| 0x08cc | ServerUnitNameChanged | S2C_UnitNameChanged, ServerEntityNameChange, ServerUnitNameChanged | UnitNameChanged | - | 3 |
| 0x08f4 | ~~ServerUnitAttributeUpdate~~ (NOT event-supported: the events are reached through callees; the handler stores Field2 in a 24-slot per-unit table at unit +0x510 indexed by Field1, and slot 6 triggers an extra call for the local player; upstream calls it `ServerUnitAttributeUpdate` too, name unconfirmed) | S2C_UnitTargetChanged, ServerUnitAttributeUpdate, ServerUnitPropertyUpdate | none direct | supported | 2 |
| 0x0939 | S2C_UnitTitleChanged | S2C_UnitTitleChanged, ServerEntityNameTitleUpdate, ServerUnitTitleChange | UnitNameChanged, PlayerTitleChange, UnitTitleChanged | supported | 2 |
| 0x093f | ServerEntityHealthCeiling | ServerEntityHealthCeiling, ServerUnitRefreshHealthCeiling, ServerUpdateMaxHealth | RefreshHealthCeiling | - | 3 |
| 0x0940 | ServerEntityHealthFloor | S2C_RefreshHealthFloor, ServerEntityHealthFloor, ServerUnitHealthFloor | RefreshHealthFloor | - | 4 |

## Tier 3: code-only consensus (33)

| Id | Proposed name | Other proposals | Events fired | Gemma verify | Votes |
|---|---|---|---|---|---|
| 0x00b7 | ServerRandomTextLine | ServerRandomText, ServerRandomTextLine, ServerTransmatBindVoice | - | supported | 2 |
| 0x00ca | ServerItemChargesUpdate | ServerItemChargesUpdate, ServerObjectUpdate, ServerUpdateAttribute | - | supported | 1 |
| 0x00fd | ClientPathExplorerPowerMapRequest | ClientPathExplorerPowerMapRequest | - | supported | 1 |
| 0x010d | ServerUnitRandomText | ServerPlayBark, ServerTransmatRecallVoice, ServerUnitRandomText | - | supported | 1 |
| 0x0142 | ClientSpell | ClientSpell | - | supported | 1 |
| 0x019a | ServerSoldierEvent | ServerSoldierEvent | - | supported | 1 |
| 0x01a8 | ServerUpdateObjectField | ServerEntityUpdate, ServerUpdateObjectField | - | supported | 1 |
| 0x01b6 | TimeSync | TimeSync | - | supported | 1 |
| 0x01b8 | Chat | Chat | - | supported | 1 |
| 0x01c1 | ServerChatUpdate | ServerChatUpdate | - | supported | 1 |
| 0x034e | ServerRavelProfileReport | RavelProfileReport, ServerRavelProfileReport | - | - | 3 |
| 0x034f | ServerUnitTrackStart | ServerUnitStateUpdate, ServerUnitTrackStart, ServerUpdateAttribute | - | supported | 1 |
| 0x0350 | RemoveTrackedID | RemoveTrackedID, ServerRemoveAura, ServerRemoveObject | - | supported | 1 |
| 0x0351 | ServerUnitTransformUpdate | ServerUnitMove, ServerUnitTrackSample, ServerUnitTransformUpdate | - | supported | 1 |
| 0x03f0 | ClientConfirmAction | ClientConfirmAction | - | supported | 1 |
| 0x0414 | ServerUnitStatusUpdate | ServerGroupInstanceDifficultyChange, ServerUnitAttributeUpdate, ServerUnitStatusUpdate | - | supported | 2 |
| 0x0468 | ServerUnitBuffsSync | ServerUnitBuffs, ServerUnitBuffsSync | - | supported | 2 |
| 0x0554 | ServerTimerUpdate | ServerTimerUpdate | - | supported | 2 |
| 0x05a1 | ServerLootTable | S2C_LootTable, ServerLootTable | - | - | 3 |
| 0x0701 | ClientPublicEventVote | ClientPublicEventVote | - | supported | 1 |
| 0x074a | ServerUnitAuraUpdate | ServerUnitAuraUpdate, ServerUnitEffectUpdate | - | supported | 2 |
| 0x0775 | ServerEncrypted | ServerEncrypted | - | supported | 1 |
| 0x078c | ServerPing | ServerPing | - | supported | 1 |
| 0x0795 | ClientHardwareInformation | ClientHardwareInformation | - | supported | 1 |
| 0x0825 | ClientSetTimeZone | ClientSetTimeZone | - | supported | 1 |
| 0x0892 | S2C_EntitySelected | S2C_EntitySelected, ServerEntitySelected, ServerTargetUpdate | - | supported | 2 |
| 0x08a4 | ServerLootItem | ServerLootItem | - | supported | 1 |
| 0x08d3 | ServerCreature2DifficultyUpdate | ServerCreature2DifficultyUpdate, ServerCreatureDifficultyUpdate, ServerEntityDifficulty | - | supported | 2 |
| 0x0902 | EntityUpdate | EntityUpdate, ServerUnitUpdate | - | supported | 2 |
| 0x0932 | ServerUnitResourceUpdate | S2C_UpdateObjectValue, ServerEntityCluster, ServerGroupMemberUpdate | - | supported | 1 |
| 0x097a | ServerAccountItems | ServerAccountItems | - | supported | 1 |
| 0x0991 | ServerStoreOfferDetails | ServerStoreOfferDetails | - | supported | 1 |
| 0x10201 | ServerStoreItem | ServerStoreItem | - | supported | 1 |

## Tier 4: the same name proposed for several messages (conflicts) (3)

| Id | Proposed name | Other proposals | Events fired | Gemma verify | Votes |
|---|---|---|---|---|---|
| 0x0183 | ServerSetTarget | ServerSetTarget, ServerUnitStateUpdate | - | supported | 1 |
| 0x01ef | ServerUnitUpdate | ServerSuspectScoreReport, ServerUnitUpdate | - | supported | 2 |
| 0x08f6 | ServerSetTarget | ServerEntityPlugTier, ServerSetTarget, ServerUpdateObjectProperty | - | supported | 1 |

## Tier 5: single proposal (13)

| Id | Proposed name | Other proposals | Events fired | Gemma verify | Votes |
|---|---|---|---|---|---|
| 0x00d7 | ClientResourceConversion | ClientResourceConversion | - | - | 1 |
| 0x0157 | ServerCommand | ServerCommand, ServerSetAttribute | - | unknown | 1 |
| 0x016e | ServerUnknown | ServerUnknown | - | unknown | 1 |
| 0x01b2 | ServerPrimeLevelsAchieved | ServerListUpdate, ServerPrimeLevelsAchieved, ServerUpdateList | - | unknown | 2 |
| 0x0411 | ClientGroupGotoInstance | ClientGroupGotoInstance | - | - | 1 |
| 0x0412 | ClientGroupSetInstanceDifficulty | ClientGroupSetInstanceDifficulty | - | - | 1 |
| 0x0439 | ClientGroupMentoringAOIDialogClosed | ClientGroupMentoringAOIDialogClosed | - | - | 1 |
| 0x043b | ClientGroupMentoringCancel | ClientGroupMentoringCancel | - | - | 1 |
| 0x043e | ClientGroupMentoringAccept | C2S_ChangeIdentity, ClientGroupMentoringAccept | - | - | 1 |
| 0x0634 | ServerUnknown | ServerUnknown | - | unknown | 1 |
| 0x076e | ClientRecruitmentGuildDetailsRequest | C2S_Identity, ClientRecruitmentGuildDetailsRequest | - | - | 1 |
| 0x081d | ClientWorldVolumeExpired (guess) | C2S_EntityHeartbeat, ClientWorldVolumeExpired (guess) | - | - | 1 |
| 0x093d | EntityComponentUpdate | EntityComponentUpdate, ServerUnitAuraUpdate, ServerUnitUpdateAura | - | unknown | 2 |

## No usable proposal (78)

0x0015, 0x003d, 0x0072, 0x00b9, 0x00c8, 0x00cb, 0x00cc, 0x00cd, 0x00ce, 0x00d1, 0x00ed, 0x00fc, 0x010f, 0x011b, 0x011d, 0x012d, 0x0139, 0x0181, 0x01a9, 0x01c4, 0x0253, 0x0347, 0x0348, 0x0349, 0x034a, 0x034b, 0x034c, 0x034d, 0x038f, 0x03e8, 0x045c, 0x0460, 0x04ed, 0x0504, 0x0516, 0x0522, 0x056e, 0x057b, 0x058c, 0x059f, 0x05cf, 0x062a, 0x063e, 0x06de, 0x06e7, 0x06f7, 0x06fb, 0x0718, 0x0760, 0x0762, 0x07b6, 0x07db, 0x07e3, 0x082c, 0x0846, 0x084b, 0x0855, 0x0865, 0x08a0, 0x0928, 0x0942, 0x0986, 0x0989, 0x098d, 0x098f, 0x0990, 0x10000, 0x10100, 0x10101, 0x10102, 0x10103, 0x10202, 0x10302, 0x10303, 0x10402, 0x10403, 0x30101, 0x30201
