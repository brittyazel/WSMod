# Candidate names for placeholder fields

Generated 2026-12-13 from the Gemma field-naming pass (`jobrun.py`, `fields` jobs) over the 85 named server messages that still have `Unknown*` / `Field*` fields
and a handler in the client. Gemma is told to answer "unknown" when a field is stored but never read. **Leads, not facts**: only rows marked high or medium are
listed, and a field is "live" when the 2026-12-13 captures also constrain it (see `protocol-findings.md`).

### 0x00d3 ServerHideInstanceGameModeDialog

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field0 | gameMode | high | The game mode associated with the instance dialog being hidden. |

### 0x00d6 ServerPublicEventEnd

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Struct_14007b930.Field0 | MetricId | high | The identifier for the specific metric or statistic being reported in the associated Values array. |
| TeamStats[].Struct_14007b9e0.Field0 | TeamId | high | The identifier for the team. |
| TeamStats[].Struct_14007b9e0.Struct_14007b930.Field0 | MetricId | high | The identifier for the specific metric or statistic being reported in the team's Values array. |
| ParticipantStats[].Struct_14007ba50.Struct_14007b930.Field0 | MetricId | high | The identifier for the specific metric or statistic being reported in the participant's Values array. |

### 0x0130 ServerPublicEventStatsUpdate

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| TeamStats[].Struct_14007b9e0.Field0 | TeamId | high | The identifier for the team associated with these statistics. |
| TeamStats[].Struct_14007b9e0.Struct_14007b930.Field0 | StatId | medium | The identifier for the specific statistic being updated. |
| ParticipantStats[].Struct_14007ba50.Struct_14007b930.Field0 | StatId | medium | The identifier for the specific statistic being updated for this participant. |

### 0x0132 ServerPublicEventObjectiveUpdate

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field0 | EventId | medium | The unique identifier for the public event. |
| Struct_14007b2d0.Field0 | ObjectiveId | high | The unique identifier for the specific objective within the event. |
| Struct_14007b2d0.Field1 | ObjectiveType | medium | The type of objective (e.g., kill, collect, interact). |
| Struct_14007b2d0.Field2 | ObjectiveStatus | medium | The current state of the objective (e.g., active, completed, failed). |
| Struct_14007b2d0.Field3 | Progress | high | The current progress value, often represented as a percentage or float. |
| Struct_14007b2d0.Field4 | CurrentValue | medium | The integer representation of the current progress (e.g., 5 kills out of 10). |
| Struct_14007b2d0.Field5 | VariantType | high | A discriminator used to identify which member of the Variant union is active. |
| Struct_14007b2d0.Variant.case3.Field0 | EntryCount | medium | The number of entries in the list of targets or sub-objectives. |
| Struct_14007b2d0.Variant.case3.Entries[].Field1_0 | TargetId | medium | The identifier for a specific target related to the objective. |
| Struct_14007b2d0.Variant.case3.Entries[].Field1_1 | TargetValue | medium | The value or count associated with a specific target. |

### 0x0134 ServerPublicEventObjectiveStatusUpdate

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field0 | update_count | medium | Number of objective status updates in this message |
| Struct_14007b2d0.Field0 | public_event_id | medium | The unique identifier for the public event |
| Struct_14007b2d0.Field1 | objective_id | medium | The unique identifier for the specific objective within the event |
| Struct_14007b2d0.Field2 | objective_type | medium | The type or category of the objective |
| Struct_14007b2d0.Field3 | progress | medium | The current progress value of the objective |
| Struct_14007b2d0.Field4 | status | medium | The current status of the objective (e.g., active, completed, failed) |
| Struct_14007b2d0.Field5 | variant_type | high | Discriminator for the Variant union |
| Struct_14007b2d0.Variant.case3.Field0 | sub_objective_count | high | Number of sub-objectives included in this update |
| Struct_14007b2d0.Variant.case3.Entries[].Field1_0 | sub_objective_id | medium | The unique identifier for a sub-objective |
| Struct_14007b2d0.Variant.case3.Entries[].Field1_1 | sub_objective_status | medium | The status or progress of the sub-objective |

### 0x0137 ServerPublicEventPersonalStatsUpdate

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field0 | EntityID | high | The unique identifier of the entity (player or NPC) whose personal statistics are being updated. |
| Struct_14007b930.Field0 | StatID | medium | The identifier for the specific statistic being updated (e.g., Strength, Agility, etc.). |

### 0x0145 ServerCharacterAppearanceResult

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field0 | ResultCode | high | The status or result code of the character appearance/recustomization process. |

### 0x0158 ServerShowInstanceRestrictedDialog

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field0 | reason | medium | The reason code or type for the instance restriction that triggers the dialog. |

### 0x0188 ServerFlightPathUpdate

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field0 | flightPathCount | high | The number of flight path IDs included in the update message. |
| Field1 | flightPathIds | high | An array of flight path identifiers being updated (learned, built, or expired). |

### 0x01b7 ServerChatFlag

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field0 | ChatType | high | The type of chat channel (e.g., Say, Guild, System) associated with the flag update. |

### 0x0264 ServerSpellVisualGroupAdd

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Unknown | SpellId | medium | The ID of the spell associated with the visual group. |

### 0x0355 ServerEntityDestroy

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Unknown0 | isDeath | medium | Flag indicating if the entity destruction is due to death rather than a standard despawn. |

### 0x0359 ServerQuestLuaEvent

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field0 | LuaEventTableId | high | The ID used to look up the specific Lua event table record. |
| Field1 | EventCount | high | The number of Lua events contained in the LuaEvents array. |
| LuaEvents[].LuaEvent.case0.Field0 | Value | medium | The data value associated with LuaEventType 0. |
| LuaEvents[].LuaEvent.case1.Field0 | Value | medium | The data value associated with LuaEventType 1 (string). |
| LuaEvents[].LuaEvent.case2.Field0 | Value | medium | The data value associated with LuaEventType 2. |
| LuaEvents[].LuaEvent.case3.Field0 | Value | medium | The data value associated with LuaEventType 3. |
| LuaEvents[].LuaEvent.case4.Field0 | Value | medium | The data value associated with LuaEventType 4. |
| LuaEvents[].LuaEvent.case5.Field0 | Value | medium | The data value associated with LuaEventType 5. |

### 0x03cf ServerFortuneCardUpdate

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Unknown | FortuneCardType | medium | The type or ID of the fortune card game being updated. |

### 0x0466 ServerGroupMemberStatUpdate

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| SomeStatList[].Struct_1400823c0.Field0 | StatId | high | The identifier for a specific statistic being updated. |
| SomeStatList[].Struct_1400823c0.Field1 | StatValue | high | The new value for the associated statistic. |

### 0x046f ServerGuildBankInventoryAdd

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Item.Unknown15 | RuneSlots | medium | An array of two slots, likely for runes or sockets, as indicated by the ItemModified Lua event which mentions  |

### 0x047a ServerGuildBankTabInventory

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field3 | InventoryItemsCount | high | The number of items in the inventory array. |
| InventoryItems[].Item.Unknown1 | TemplateId | medium | The template identifier for the item. |
| InventoryItems[].Item.Unknown10 | SocketCount | medium | The number of active sockets in the item. |
| InventoryItems[].Item.Unknown15 | Sockets | high | An array of socket information for the item. |
| InventoryItems[].Item.Unknown15[].Field15_0 | SocketType | high | The type of the socket. |
| InventoryItems[].Item.Unknown15[].Field15_1 | SocketId | high | The unique identifier for the socket. |
| InventoryItems[].Item.Unknown15[].Field15_2 | SocketValue | high | The value or content stored in the socket. |
| InventoryItems[].Item.Unknown21Count | AttributeCount | medium | The number of attributes or properties applied to the item. |
| InventoryItems[].Item.Unknown21 | Attributes | medium | An array of attribute or property ID/Value pairs. |

### 0x0487 ServerGuildEventLogChange

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Struct_140091140.Field3 | EventTime | high | A float representing the time of the event (likely days since an epoch), used to calculate a full timestamp. |

### 0x0489 ServerGuildEventLog

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| LogEntry[].Struct_140091140.Field2 | strName | high | The name of the entity (player, item, or perk) associated with the guild event. |
| LogEntry[].Struct_140091140.Field3 | fOccuredAgoDays | high | A value used to calculate the time the event occurred, expressed in Lua as days ago. |

### 0x04ca ServerGuildResult2

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field1 | GuildID | medium | The unique identifier for the guild, used to look up the guild object passed to the Lua event. |
| Field2 | ResultCode | medium | A status or result code, incremented by 1 before being passed to Lua. |
| Field3 | Message | medium | A string containing the result or error message. |
| Field4 | ExtraValue | medium | An additional integer value associated with the result. |

### 0x0553 ServerInspectPlayerResponse

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Items[].Item.Unknown1 | TemplateId | medium | The unique template identifier for the item type, following the instance-specific Guid. |
| Items[].Item.Unknown11 | Rarity | medium | The rarity or quality tier of the item. |
| Items[].Item.Unknown15 | Enchantments | medium | A collection of enchantment or socket data associated with the item. |
| Items[].Item.Unknown15[].Field15_0 | EnchantmentType | medium | The type or category of the enchantment. |
| Items[].Item.Unknown15[].Field15_1 | EnchantmentValue1 | medium | The first numerical value associated with the enchantment. |
| Items[].Item.Unknown15[].Field15_2 | EnchantmentValue2 | medium | The second numerical value associated with the enchantment. |
| Items[].Item.Unknown21Count | LinkedItemCount | medium | The number of linked or associated items/identities. |
| Items[].Item.Unknown21 | LinkedItems | medium | A list of identities (likely GUIDs) for items linked to this item. |

### 0x0561 ServerAuctionExpired

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Struct_140099c90.UnknownArrayCount | ItemDataCount | medium | The number of ItemData entries in the ItemData array. |
| Struct_140099c90.UnknownArray | ItemData | medium | An array of ItemData entries (packed property IDs and values) describing the item's specific properties. |
| Struct_140099c90.Unknown2 | SocketDataCount | medium | The number of socket entries in the SocketData array. |

### 0x0562 ServerAuctionOutbid

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Struct_140099c90.UnknownArrayCount | ModifierCount | medium | The number of item modifiers or socketed items attached to the auctioned item. |
| Struct_140099c90.UnknownArray | Modifiers | medium | An array of item modifiers, enchantments, or socketed item data. |

### 0x0563 ServerAuctionSearchResults

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Auctions[].Struct_140099c90.UnknownArrayCount | ModifierCount | medium | The number of item modifiers present on the auctioned item. |
| Auctions[].Struct_140099c90.UnknownArray | ModifierIds | medium | An array of item modifier identifiers. |

### 0x0565 ServerAuctionCancelResult

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Struct_140099c90.UnknownArrayCount | ModifierCount | medium | The number of item modifiers being returned with the item. |
| Struct_140099c90.UnknownArray | ModifierIds | medium | A list of IDs for the item's modifiers. |
| Struct_140099c90.Unknown2 | ErrorCode | medium | A specific error code if the auction cancellation failed. |

### 0x0598 ServerPlayerInfoBasicResponse

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field3 | NameLength | medium | The number of 16-bit characters (shorts) in the Name string. |
| Field4 | Name | medium | The player's name, encoded as a null-terminated UTF-16 string. |

### 0x0599 ServerPlayerInfoFullResponse

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Struct_1400a2eb0.Field3 | NameLength | high | The number of 16-bit characters (shorts) in the player's name string. |
| Struct_1400a2eb0.Field4 | Name | high | The player's name as a UTF-16 string. |

### 0x05e5 ServerMatchingMatchPvpPoolUpdated

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field0 | poolIdAndCount | medium | The ID of the PvP respawn pool and the updated count or size of that pool. |

### 0x05e9 ServerMatchingMatchPvpFinished

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field2 | MatchID | high | The unique 64-bit identifier for the PvP match that has just concluded. |

### 0x05ea ServerMatchingMatchPvpStateUpdated

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field0 | matchState | high | The current state of the PvP match (e.g., 1, 2, or 3), used to determine which time limit to apply from the Ma |
| Field1 | timestamp | high | The server timestamp at which the match state was updated, used to calculate the remaining time for the curren |

### 0x05ee ServerMatchingPvpTeamInfoUpdate

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Entries[].Field0_0 | TeamName | high | The name of the PvP team being updated. |
| Entries[].Field1 | TeamID | medium | The unique identifier for the PvP team. |

### 0x0638 ServerEntityCommand

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Commands[].Struct_1400af930.Model.case0.Field0 | AnimationId | medium | The ID of the animation to play. |
| Commands[].Struct_1400af930.Model.case1.Field0 | EffectId | medium | The ID of the visual effect to play. |
| Commands[].Struct_1400af930.Model.case6.Field2 | Speed | high | The speed of the spline movement. |
| Commands[].Struct_1400af930.Model.case18.Field0 | Color | medium | The RGBA color to apply. |
| Commands[].Struct_1400af930.Model.case18.Field1 | IsAdditive | medium | Whether the color should be applied additively. |
| Commands[].Struct_1400af930.Model.case24.Field0 | MaterialId | medium | The ID of the material to apply. |
| Commands[].Struct_1400af930.Model.case27.Field0 | SoundId | medium | The ID of the sound to play. |

### 0x066c ServerPathSettlerBuildResult

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Unknown | HasImprovement | medium | A flag indicating whether the message contains a valid settler improvement object to be processed. |

### 0x0678 ServerPathSoldierTowerDefenseUnitUpdate

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Struct_14007a040.Field0 | SubUnitId | medium | An identifier used to look up a specific sub-unit or component within the soldier's collection. |
| Struct_14007a040.Field1 | HealthType | medium | A discriminator that determines whether the provided value (MaxHealth) should be applied to the current health |

### 0x067a ServerPathSoldierTowerDefenseUnitRemove

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Struct_14007a040.Field0 | X | medium | The X-coordinate of the tower defense unit to be removed. |
| Struct_14007a040.Field1 | Y | medium | The Y-coordinate of the tower defense unit to be removed. |

### 0x067b ServerPathSoldierHoldoutStatus

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Units[].Struct_14007a040.Field0 | UnitType | medium | The type or classification of the unit in the holdout wave. |
| Units[].Struct_14007a040.Field1 | UnitSubtype | medium | The subtype or specific variation of the unit type. |

### 0x06b9 ServerPathExplorerScavengerHuntClueAddUnitList

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field0 | ClueID | high | The unique identifier for the scavenger hunt clue to which units are being added. |
| Field1 | UnitCount | high | The number of units being added to the clue. |
| Field2 | UnitIDs | high | A list of unit identifiers to be associated with the clue. |

### 0x06dd ServerAuctionPostResult

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Struct_140099c90.UnknownArrayCount | SocketedItemCount | medium | The number of socketed items or modifiers attached to the item. |
| Struct_140099c90.UnknownArray | SocketedItemIds | medium | An array of IDs for the items socketed into the item's enhancement slots. |

### 0x06fe ServerPublicEventDetailedVoteInitiate

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Tallies[].Struct_14007a040.Field0 | OptionId | medium | The identifier for the specific voting option or choice. |
| Tallies[].Struct_14007a040.Field1 | Count | medium | The number of votes cast for the associated OptionId. |

### 0x0768 ServerRecruitmentGuildDemands

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field2 | RequirementData | medium | A 12-byte payload containing a 64-bit requirement identifier and a 32-bit requirement value or amount, used to |

### 0x076a ServerRecruitmentGuildDetails

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field6 | GuildLevelMemberCountExperience | medium | A composite field containing the guild's level, current member count, and guild experience. |

### 0x076b ServerRecruitmentGuildsUpdate

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Entries[].Struct_140091390.Field3 | level | medium | The level of the guild or the required level for recruitment. |
| Entries[].Struct_140091390.Field4 | memberCount | medium | The current number of members in the guild or the required member count. |
| Entries[].Struct_140091390.Field5 | guildType | medium | The category or type of the guild (e.g., Social, Hardcore). |

### 0x07cd ServerRewardTrackAdd

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field2 | MaxPoints | medium | The maximum number of points required to complete the reward track. |

### 0x07d3 ServerRewardTracksReload

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| RewardsTracks[].Struct_14008fcb0.Field2 | RewardPointsRequired | medium | The total number of points required to complete the reward track or reach the next reward tier. |

### 0x07d5 ServerRewardTrackUpdate

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field2 | ZoneId | high | The ID of the zone used to look up the current reward track. |

### 0x081a Server081A

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field3 | count | high | number of entries in the array |

### 0x081b Server081B

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field0 | GroupID | medium | The ID of the group or parent entity being updated. |
| Field1 | Timestamp | high | The server timestamp for the update, used to create a history snapshot. |
| Field3 | Count | high | The number of entities included in this update. |
| Field4 | EntityIDs | high | An array of entity IDs that are being updated with a relative position offset. |

### 0x081c Server081C

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field0 | entityId | medium | The unique identifier for the entity being referenced in the message. |

### 0x08b7 ServerPathSettlerHubUpdate

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field0 | ImprovementID | medium | The unique identifier for the improvement being updated. |
| Field1 | ImprovementTimeData | medium | A 12-byte block containing time-related information for the improvement, split into three 32-bit integers. |

### 0x08bb ServerPublicEventUnitAdd

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field0 | EventId | high | The unique identifier for the public event type, used to look up the appropriate event manager or handler. |
| Field1 | Count | high | The number of operations contained in the Operations array. |

### 0x0905 ServerEntityVisualUpdate

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Unknown6 | ~~IsPartialUpdate~~ (retracted, see `protocol-findings.md` session 6: the client applies Race and Sex either way and only skips its second stored copy; Gemma also said Outfit, it is Sex) | high | A flag that, when set (1), indicates that the Race and OutfitInfo fields should be skipped during the visual u |

### 0x090b ServerVendorItemsUpdated

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Items[].Struct_140097ae0.Unknown4 | Quantity | medium | The quantity of the item available for the player to purchase. |
| Items[].Struct_140097ae0.Unknown5 | Stock | medium | The total stock of the item available at the vendor. |
| Items[].Struct_140097ae0.Unknown9 | ItemInstanceId | medium | A unique 64-bit identifier for this specific item instance in the vendor. |
| Items[].Struct_140097ae0.Entries[].Field11_0 | EntryType | medium | The type of the entry modifier. |
| Items[].Struct_140097ae0.Entries[].Field11_1 | EntryValue | medium | The primary value associated with the entry modifier. |
| Items[].Struct_140097ae0.Entries[].Field11_2 | EntryExtraValue | medium | The secondary/extra value associated with the entry modifier. |

### 0x0935 ServerEntityStatUpdateFloat

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field2 | Value | high | The new float value for the specified stat being updated. |

### 0x0937 ServerEntityHealthUpdate

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Unknown0 | ~~HasShield~~ (retracted, see `protocol-findings.md` session 6: nothing in the handler concerns shields) | high | A flag indicating whether the unit currently has an active shield. |

### 0x0938 ServerEntityStatUpdateInteger

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Field0 | EntityID | high | The unique identifier of the entity being updated. |
| Field1 | StatID | medium | The identifier for the specific statistic being updated. |
| Field2 | Value | high | The new integer value for the specified statistic. |

### 0x0958 ServerWarPlotPlugState

| Field | Proposed name | Confidence | Meaning |
|---|---|---|---|
| Unknown1 | UnplacedDecorCount | medium | The number of decorations currently in the player's inventory that are not in a crate and not placed on the wa |


Totals: 50 high, 97 medium, 158 unknown or low or unnamed.
