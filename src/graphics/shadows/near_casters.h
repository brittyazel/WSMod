// near_casters - which characters go into which shadow map
//
// The world's shadow map is drawn as one pass of the game's render queue, whose items each carry their model. Before it
// is drawn, the items of the characters whose whole body lies in the character map's window (near_maps) are taken out
// of it (pass_items), to be drawn alone after it. The sun's rays are parallel, so all of such a character's shadow
// falls in the window wherever it lands: it is not missed in the game's map, and its blurred edge does not show around
// the sharp one. A character only partly in the window, or near its sides, is in both, and the character map fades out
// along them.
//
// While shadows show in the air (godrays), what flies high is left out of the game's map: a lone bird drew a streak of
// shade across the sky. And how high the large ones in the maps drawn in turn are is noted, as a lift going down would
// lie in its own shadow (sinking). Every call is on the thread that renders, for one pass after the other.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_NEAR_CASTERS_H
#define WSMOD_NEAR_CASTERS_H

#include "close_up.h"
#include "sinking.h"

#include <stdint.h>

/// Call at the start of each pass: nothing is listed or taken for it.
void wsmod_near_casters_clear();

/// Call after that, with the character map placed: lists the characters in its window, and those that fly.
///
/// @param scene     The world's scene, while its shadow map is drawn.
/// @param to_clip   Its matrix from the world to the light's clip space.
/// @param close_up  The character map's close-up, in that clip space.
/// @param around    Whether only what is around the player is rendered: what flies then stays.
void wsmod_near_casters_list(const uint8_t* scene, const float to_clip[4][4], const WSModCloseUp* close_up,
                             bool around);

/// Call after that: takes the items of what was listed out of the pass, but for those that are in both maps.
///
/// @param head    Where the pass's list starts.
/// @param mask    Which items are drawn.
/// @param around  As for wsmod_near_casters_list.
void wsmod_near_casters_take(uint8_t* const* head, uint32_t mask, bool around);

/// Call after that to learn what the pass's models are drawn by.
///
/// @return The model renderer; nullptr if there is no model in the pass (or, unless `around`, no character listed).
[[nodiscard]] uint8_t* wsmod_near_casters_renderer();

/// Where in the character map those listed are.
///
/// @return As uv: from [0], [1] to [2], [3].
[[nodiscard]] const float* wsmod_near_casters_used();

/// Call once the pass is drawn: what flies is given back, and the list made to hold the characters' items alone.
///
/// @param head  Where the pass's list starts.
/// @return False if there are none: the list is as it was, and wsmod_near_casters_put_back is not called.
[[nodiscard]] bool wsmod_near_casters_only(uint8_t** head);

/// Call once those are drawn: makes the list what it was.
///
/// @param head  Where the pass's list starts.
void wsmod_near_casters_put_back(uint8_t** head);

/// Call once for each pass, after the listing, to say which of the maps drawn in turn it draws.
///
/// @param drawn  The map.
void wsmod_near_casters_in(WSModSinkingMap drawn);

/// Call to learn how far something has sunk since one of those maps was drawn.
///
/// @param map  The map.
/// @return How far, in metres; 0: nothing has.
[[nodiscard]] float wsmod_near_casters_sunk(WSModSinkingMap map);

#endif
