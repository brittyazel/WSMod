# Protocol findings from live capture (build 16042, Bezgelor server)

## How this was produced (read first)
- **Gemma servers:** local `http://127.0.0.1:13305` and the household PC `http://192.168.0.61:13305`, model `Gemma-4-26B-A4B-it-MTP-GGUF`.
  **At most 2 parallel streams per server.** Check the open connections after launching a batch.
- **Jobs:** `/mnt/storage/WildStar/protocol_mining/tools/jobrun.py <server-url> <worker>` (claim-based queue, 2 workers per server). Full process, scripts,
  data and resume steps: `/mnt/storage/WildStar/protocol_mining/README.md` (also linked from `/mnt/storage/WildStar/AGENTS.md` section 9).
- **Live data:** the WSMod proxy DLL (`packet_log`, `event_tracer`, `sender_tracer`) on the game under Wine; decode with `tools/packet_decode.py`.
- **Gemma answers are leads.** Every name here is checked against live captures, Lua event links or the code; each row says which.

Working notes from `packet_log` and `event_tracer` sessions. Each finding says how it was established. Nothing here
has been sent to the Bezgelor team; names are proposals for review. Message ids are hex.

## Already named upstream
The Bezgelor repo's own opcode tables name 30 of the 194 messages that its generated docs still list as unnamed (the docs lag the code). Our live captures
and event links agree with 19 of them, differ on 6 (mostly because our reading was vaguer, e.g. 0x0879 is `ServerUnitAware`, 0x08f5 `ServerUnitStealth`, 0x098e
`ServerStorePurchaseHistory` answering `ClientStorefrontRequestHistory` 0x082e) and had no proposal for 5. See `protocol-upstream-comparison.md`. Candidate
names for the rest: `protocol-name-candidates.md`, `protocol-field-candidates.md`.

## Overnight run, 2026-12-13 to 14 (summary)
- Gemma jobs (two servers, two streams each): 58 verification jobs and field naming for 82 of 85 messages (the other three, among them large ones, never produced an
  answer even with a 20000-token budget and a shorter excerpt). 51 of the 58 verifications came back "supported"; I do not trust that, because several contradict
  live data (for 0x093e Gemma said `ServerUnitTargetUpdate`; it is `ServerUnitTagOwner`), so verification only ranks candidates.
- `protocol-name-candidates.md`: tier 0 upstream names, tier 1 live, tier 2 (32) event-supported, tier 3 (33) code-only consensus, tier 4 conflicts, tier 5 single proposals,
  and 78 messages with no usable proposal. None of the tier 2 names has been seen live yet.
- `protocol-field-candidates.md`: 82 high and 50 medium field names for the unnamed fields of named messages. Spot checks against live data and upstream:
  0x0938 (`UnitId`, `Stat`, `Value`) and 0x0935 agree with both; Gemma's 0x0937 `Unknown0` = `HasShield` and 0x0905 `Unknown6` = `IsPartialUpdate` are RETRACTED (session 6 below): the handlers do not support those names.
- Not done: the `message_injector` deep copy, any live test of the tier 2 messages, the zero fields of 0x0111 (need dyed, charged, glyphed or circuit items).

## Session 5 (2026-12-14, two logs): stealth and combat
Caveat: the client in these captures was connected to a Bezgelor server, not to retail. What a message does *on the client* (the Lua events it fires) is real client
evidence. When and why the server sends it (the timings below, such as combat ending after stealth) is Bezgelor's behaviour, not retail's.
- **0x08f5 `ServerUnitStealth {UnitId u32, Stealthed bool}`:** 20 samples. 1 starts stealth, 0 ends it; each 0 comes in the same millisecond as `ServerSpellBuffRemove` (0x0811)
  on the player (spell ids 0xc05, 0x208d, 0x13fa, 0x215f), i.e. the stealth buff coming off. Fires `CombatLogStealth`. A 0 is followed 0.1-0.2 s later by `UnitEnteredCombat` true for the
  creature and the player (the attack from stealth). Stealthing while in combat (3 cases) is followed 0.1-0.2 s later by `UnitEnteredCombat` false for both: Bezgelor's server ends
  combat (the client does not), which says nothing about retail. Only the player's own unit id seen. **High.**
- **0x0879:** 17 of 17 samples pair with a 0x093e with identical first 8 bytes in the first log; in the second, 5 follow the creature's `UnitEnteredCombat` true by ~80 ms. Second field is
  always the player. Upstream calls it `ServerUnitAware`; the name is not contradicted but its purpose is still not shown by an event.
- **0x093e `ServerUnitTagOwner`:** 20 samples; the third field (u64) is 0 in all, so no group-owner value yet.
- **0x01a7:** a second item (guid 0x207d7, 0.87) shows the first field is a per-item guid; 0x207d3 fell 0.64, 0.63, 0.62, 0.61, 0.60. The event's integer argument (18, 17, 17, 17, 16) is
  not a simple function of the float and is unexplained.
- Still all zero in the first log: `ServerItemAdd` (0x0111) `Unknown1/10/11/15/16/21` (52 samples) and `ServerEntityHealthUpdate` `Unknown0` (213 samples).
- Seen but already named: 0x0176 `ServerQuestSpellShortcut`, 0x07f8 `ServerSpellEffectResultAnnounce`, client 0x04b1 `ClientGuildOperation`. 0x082e, 0x098e and 0x0568 did not occur.
- The `packet_log` limit was raised from 8000 to 100000 packets and the noisy, understood messages 0x0637, 0x093c, 0x0355, 0x04db, 0x023c added to `skip` (in the game's `settings.ini`, not in the repo).

## Session 6 (2026-12-14): store, item swap, and checking the leads against Bezgelor 1.2.3
Bezgelor 1.2.3 (`e1f09e876`) names 68 of the 194 messages its generated docs still list as unnamed (30 at 1.2.2), documents 0x098b, 0x098e, 0x0568, 0x0635, 0x0269 and 0x00fb in more depth
than our captures do, and our live samples agree with all of it. Nothing below is a new finding for it except the last item.
- **0x0568 `ServerItemSwap`:** each entry is `{item guid u64, drag-drop word u64}`, the word being `location << 8 | bag index` (Equipped = 0, inventory = 1). Live: two swaps of items 0x20511 and 0x5082a;
  word 1 = Equipped slot 1 (`PlayerEquippedItemChanged` fires with `i=1`), word 0x10f = inventory slot 15; swapping back flips them. Same as upstream's `ServerItemSwap`.
- **0x082e / 0x098e:** `ClientStorefrontRequestHistory` (no payload) and `ServerStorePurchaseHistory`. The 0x098e entry is `{purchase id 269, offer id 2278, currency 6, real currency 0, price 1.0, name, refunded 0,
  timestamp 2026-12-05 22:00:03 UTC, quantity 1}`; offer 2278 is "Title: Smart Shopper" in the 0x098b catalog. Our earlier "loyalty rewards" reading was wrong.
- **0x098b `ServerStoreOffers`:** captured whole (18 samples, 480 offers, no decode errors). `Field3` is two floats: the price in currencies 11 and 7 (456 of 480 offers) and in currency 6 (459 of 480).
  The offer-level `Unknown6` and the currency `TimeSinceExpiry` were all the same FILETIME, the capture time plus 14 days: Bezgelor's own default, not retail data.
- **0x00fb (client):** one float, 0.0049, sent from the player's movement update (`FUN_1403a25c0`) only when a float in the movement state is above 0; upstream calls it `impact_severity` (placeholder name).
- **Retracted:** 0x0937 `Unknown0` is not `HasShield`. The handler (`FUN_1403da270`) only calls the dead-flag routine `0x14045ec90` when the bit is set and health is 0; 14 live deaths all had the bit at 0.
  0x0905 `Unknown6` is not `IsPartialUpdate`: the handler (`FUN_1403dbb70`) always applies race and sex to the unit's current look and writes its second stored copy (`+0xe8`, `+0xec`) only when the bit is 0.
  The only difference from upstream's docs is that second one: the facts about 0x0905 `Unknown6` are offered to Bezgelor as a doc comment (branch `docs/entity-visual-update-unknown6` in `/mnt/storage/bezgelor`, uncommitted; the three names below are on the same branch).
- **What 0x0905 `Unknown6` is for (code reading, not confirmed):** the model refresh `FUN_140467990` looks something up by race and sex (`FUN_1400323e0`) and gives it to the model only when the bit is 0 and the stored copy
  (`+0xe8`, `+0xec`) still equals the displayed one (`+0xd8`, `+0x34`); the entity-create path writes both copies of sex together. `Unit:GetRaceId` / `GetGender` read the displayed copies, `GetUnitRaceId` reads `+0xd0`;
  nothing in Lua reads the stored copy or the bit. So a set bit marks a race and sex that are not the unit's own: possibly a disguise (the client's spell effects include `Disguise`, `MimicDisguise`, `DisguiseOutfit`;
  Bezgelor's Scorchwing script notes it has no Disguise effect). No sender of a set bit was found, and it was 0 in all 91 samples. What would settle it: a 0x0905 captured while disguised. Candidate names, unproven: `IsDisguise`, `IsTemporaryLook`.
- **New names found in the client code (no live samples; the handlers were read):** the 194 unnamed messages were checked against the call-graph event links (`msg_events.json`). Of the 126 still unnamed at 1.2.3,
  five fire a Lua event directly. Three give names Bezgelor can use (offered on the same branch, in `opcode.ex`'s names-only block): **0x0110 `ServerUnitGenericError`** `{unit u32, u18, u32, error u8}` (the case at `0x1403ef0ab`
  runs the same error display as 0x0106 `ServerGenericError`, only when the unit is the local player; the two middle fields are not read), **0x043a `ServerGroupMentorLeftAOI`** `{milliseconds u32, timerStop bool}`
  (fires `Group_MentorLeftAOI`, first word divided by 1000), **0x0897 `ServerUnitEvaded`** `{unit u32, reason u32}` (fires `UnitEvaded` only for a known unit and reason 4, while the event's docs list 2, 5 and 6: weaker).
  The other two do not hold: **0x0687** shares dispatcher case `0x1403f0bdd` with 0x0688, which Bezgelor already names `ServerPendingWorldRemovalCancel`; **0x08f4** has no event of its own (its handler stores a value in a per-unit
  24-slot table). The tier 2 rows for these five are corrected in `protocol-name-candidates.md`.
- Open: 0x0905 `Unknown6` was 0 in all 91 live samples; the 126 messages still unnamed upstream; 0x07a5 `ClientReplayLevelRequest` has no handler (upstream's comment says it replays the level-up effect).

## Cipher
- The client's cipher (decrypt RVA 0xc2de0, encrypt 0xc2d10, key at cipher+0x28, state at +0xa8) is the one
  Bezgelor's `PacketCrypt` implements. The auth key computed from build 16042 and 0x97998A0 equals the key the
  client logged. **Verified.**

## Framing seen on the wire (decrypted)
- Every packet starts with a u16 message number, then the payload bits.
- The client's outgoing bundle 0x038c is: 5 bits, padding, u32 length (counts itself), then number and payload of
  one message. **Verified** against Bezgelor's handler and real packets.
- 0x0262 is `ServerEntityCreate`, an ordinary message, not a wrapper.

## Previously unnamed messages seen live
| Id | Direction | Finding | Evidence | Confidence |
|---|---|---|---|---|
| 0x01a7 | server to client | `ItemDurabilityUpdate`: item guid (u64) and durability as a fraction (float, 0.66 in the sample) | the event `ItemDurabilityUpdate (Oi)` fired from this message, with i=18 | high |
| 0x093e | server to client | `ServerUnitTagOwner` (already identified by Bezgelor): unit, owner, group owner | fired right after the first hit on a creature; second field is the player | high |
| 0x0879 | server to client | two unit ids: a creature and the player who just attacked it; arrives with 0x093e, after the spell and before the tag message. Probably "this creature is now engaged by that unit"; no event fires | 4 samples, all in combat | field types high, name unknown |
| 0x082e | client to server | no payload; sent when the store window is opened, and answered 47 ms later by 0x098e | 2 samples | pairing high |
| 0x098e | server to client | answer to 0x082e; one entry holding two ids, a float 1.0 and a text beginning "Title: Sma..." (full bytes not yet captured) | 2 identical samples | unknown |

## Layout validation (sessions 3 and 4)
- All 93 server messages seen with complete samples decode cleanly with the layouts in Bezgelor's `messages.json`
  (no failures, under 8 bits left over). Messages 0x019d, 0x054e, 0x092c, 0x093a, which looked short in the first
  capture, only looked short because the log had cut long lines; with the fix they decode fully. **Verified.**

## Placeholder fields with live values
| Message | Field | What the values show | Confidence |
|---|---|---|---|
| 0x01a7 (unnamed) | Field0, Field1 | item id/guid 133075 and a fraction 0.66, then 0.65 on the next hit: a durability ratio that falls with use. Event `ItemDurabilityUpdate` fires. Proposed `ServerItemDurabilityUpdate {ItemGuid, Durability}` | high |
| 0x0938 ServerEntityStatUpdateInteger | Field0, Field1, Field2 | unit id (player 0x200005e3 or a creature), stat id (20 or 15), value. Fires `RefreshHealthShieldBar`. Proposed `UnitId, Stat, Value` | high for the unit id, medium for the others |
| 0x08f5 (unnamed) | Field0, Field1 | player unit id, then 1 (stealth on) or 0 (off). Fires `CombatLogStealth` (and `ChatMessage`); see session 5. `ServerUnitStealth {UnitId, Stealthed}` | high |
| 0x0879 (unnamed) | Field0, Field1 | creature id, then the player's id every time (6 of 6); sent just before 0x093e (tag owner) | fields high, purpose unknown |
| 0x098b ServerStoreOffers | Offers[].Unknown6 | always 134429150970000000: a Windows FILETIME, 2026-12-28 07:04:57 UTC, likely when the offer ends | medium |
| 0x098b ServerStoreOffers | Offers[].Field3 | 8 bytes that are two floats; the second is always half the first: (230, 115), (790, 395), (150, 75). Two prices | medium |
| 0x098e (unnamed) | Entries[] | one entry: ids 269 and 2278, 6, 0, 1.0, "Title: Smart Shopper", 0, 0x6b148963, 1. Answers client 0x082e (no payload) sent when the store opens. Looks like loyalty rewards (a title reward) | low to medium |
| 0x0568 ServerItemSwap | Entries[].Field0_0/1 | 133079 and 156003, and 0 or 277; first looks like item ids. Fires `UpdateInventory` and `PlayerEquippedItemChanged` | low |
| 0x0111 ServerItemAdd | Unknown1, 10, 11, 15, 16, 21 | all 0 in 50 samples (plain items only) | no information yet |

## Still to do
- Samples of items with dye, charges, glyphs or random circuits, to see the zero fields of 0x0111 change.
