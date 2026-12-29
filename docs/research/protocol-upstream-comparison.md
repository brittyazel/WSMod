# Comparison with the names already in Bezgelor

Source: the opcode tables in `jrimmer/bezgelor` at commit `4aaa2cf1f733e0b3dc457b7aa9605c67c57a7d1b`
(`apps/bezgelor_protocol/lib/bezgelor_protocol/opcode/table.ex` and `opcode.ex`), compared on 2026-12-13 with the 194 messages still unnamed in the
generated docs there (`unknown-messages.md`, `messages.json`; the generated docs lag the repo's own opcode tables).

**30 of the 194 already have a name upstream.** Our independent work (live captures, Lua event links, Gemma and analyst proposals) agrees with 19,
differs on 6, and had no proposal for 5. The upstream packet modules cite the client's own handlers and some retail captures, so where we differ their
name should be preferred unless our live data says otherwise; each differing row needs a look.

| Id | Upstream name | Our evidence | Result |
|---|---|---|---|
| 0x0073 | ClientPetBarCommand | - | we had nothing |
| 0x007e | ServerItemModified | vote: ItemModified; vote: ServerItemModified | agrees |
| 0x00b6 | ClientItemBankOperation | vote: BagItemInteraction; vote: ClientBankDepositItem | agrees |
| 0x00fb | ClientUnknown0x00FB | vote: ClientMovementPlatformFloat (guess) | differs |
| 0x00ff | ClientPurchaseFlightPath | vote: ClientPurchaseFlightPath | agrees |
| 0x014c | ClientRepairItems | vote: ClientVendorRepair | agrees |
| 0x014d | ServerRepairCompleted | vote: RepairItemCompleted; vote: ServerRepairItemCompleted | agrees |
| 0x0167 | ClientSellJunkToVendor | vote: ClientSellJunkToVendor | agrees |
| 0x016d | ServerBindPoint | vote: ServerBindPointUpdate; vote: ServerSetState | agrees |
| 0x0186 | ServerFlightPathAdd | verify: ServerUnitUpdate; vote: ServerFlightPathAdd; vote: ServerUnitUpdate | agrees |
| 0x0187 | ServerFlightPathClear | vote: FlightPathUpdate; vote: ServerFlightPathClear | agrees |
| 0x019c | ServerUnlockedAmps | vote: S2C_CharacterUnlockedInlaidEldanAugmentation; vote: ServerAmpActiveList | agrees |
| 0x01a7 | ServerItemDurabilityUpdate | live: ServerItemDurabilityUpdate; vote: ItemDurabilityUpdate; vote: ServerItemDurabilityUpdate | agrees |
| 0x01b0 | ClientVehicleBoard | vote: C2S_UseAbility; vote: ClientEntityInteractUnit (guess) | differs |
| 0x0459 | ClientZoneMapPing | vote: ClientZoneMapPing; vote: ZoneMapPing | agrees |
| 0x045a | ServerZoneMapPing | vote: ServerGroupZoneMapPing; vote: ServerZoneMapPing | agrees |
| 0x0461 | ServerQuestShareResult | verify: ServerQuestUpdate; vote: QuestUpdate; vote: ServerQuestUpdate | agrees |
| 0x0512 | ClientHousingNeighbourInvite | vote: ClientHousingNeighborInvite; vote: HousingRequest | agrees |
| 0x0513 | ClientHousingNeighbourInviteResponse | vote: ClientHousingNeighborInviteResponse | agrees |
| 0x0567 | ServerItemFlags | verify: EntityPropertyUpdate; vote: EntityPropertyUpdate; vote: ServerSetObjectState | differs |
| 0x068a | ClientPetCommand | - | we had nothing |
| 0x082e | ClientStorefrontRequestHistory | live: (client store request) | differs |
| 0x083a | ServerTaxiLanding | - | we had nothing |
| 0x0879 | ServerUnitAware | live: (unit engaged by a unit); verify: ServerUnitUpdate; vote: ServerUnitUpdate | agrees |
| 0x0889 | ServerUnitFlags | verify: ServerUnitStatus; vote: ServerUnitCombatState; vote: ServerUnitStatus | agrees |
| 0x08f5 | ServerUnitStealth | live: (stealth state change); verify: ServerUpdateEntityFlag; vote: ServerEntityUpdate; vote: ServerEntityVisible | differs |
| 0x093e | ServerUnitTagOwner | live: ServerUnitTagOwner; verify: ServerUnitTargetUpdate; vote: S2C_SetTarget; vote: ServerEntityTag | agrees |
| 0x098a | ServerStoreError | - | we had nothing |
| 0x098c | ServerStorePurchaseOfferResult | - | we had nothing |
| 0x098e | ServerStorePurchaseHistory | live: (store loyalty rewards reply) | differs |

Other upstream notes that bear on the unnamed list (from `docs/research/` there):
- 0x00ca: an item's charges changed; the client only stores the count and raises no event (matches our analyst reading, `ServerItemChargesUpdate`).
- 0x0879 `ServerUnitAware`: sent when a creature is first hit, before `ServerUnitTagOwner`, hitter as second word; the client plays the creature's "aware" sound (matches our capture exactly).
- 0x08f5 `ServerUnitStealth` (unit id u32, stealthed 1 bit): matches our capture (fires `CombatLogStealth`).
- Housing 0x04ed, 0x0504, 0x0522, 0x0523 are registered but never sent by the client; 0x0516 is never handled.
- Other projects' names noted there: 0x00d7 ClientResourceConversion, 0x0411 ClientGroupGotoInstance, 0x0412 ClientGroupInstanceDifficulty, 0x0431 ServerGroupMarkers, 0x010f ServerCharacter.
