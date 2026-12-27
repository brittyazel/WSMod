// near_maps - the two shadow maps of what is around the player: what they show, where they lie, when they can be used
//
// One shadow map spread over the ground the shadows reach has texels of about 5 cm. Seen from a few metres
// their steps show, so the filter blurs every edge by more than a texel, and a character's shadow has no crisp outline.
// So the characters around the player get a map of their own (the character map), 4096 texels over 26 m of ground:
// about three times as fine as the scenery's.
//
// The scenery, and the characters farther off, have the second (the scenery map): as many texels over 80 m of ground,
// cut off 25 m above the player. Under trees hundreds of metres tall the game's map holds nothing but the trees, and
// the game gives what stands in their shade no shadow at all (game/scene_view gives it one here): that is where this
// map is needed.
//
// Both are looked up from the game's own map (close_up): from a point's place on that follows its place on them. The
// game's map is drawn every second frame (shadow_reuse) and moves when it is, so this module is told of that, and works
// a map's place out anew or has it not used. Which characters go in is near_casters', the drawing near_draws', and the
// order of it all shadow_pass's. Every call is on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_NEAR_MAPS_H
#define WSMOD_NEAR_MAPS_H

#include "close_up.h"
#include "shadow_filter.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// Texels across, each of the two (32 MB).
constexpr UINT WSMOD_NEAR_MAP_TEXELS = 4096;

/// The two maps.
typedef enum {
    WSMOD_NEAR_CHARACTERS, ///< The characters around the player, crisp, drawn every frame.
    WSMOD_NEAR_SCENERY, ///< The scenery around the player, and the characters farther off than the other map.
    WSMOD_NEAR_MAPS,
} WSModNearMap;

/// What one of the two maps shows, and how it is drawn.
typedef struct {
    char name[16]; ///< For the log.
    float size_m; ///< How much ground it spans.
    /// Along its sides what it shows fades out over this much ground. A character reaching in there is in both the
    /// character map and the others: the close-up's shadow would end at the side in a line that moves with the player.
    float edge_m;
    float above_m; ///< How far above and below the player its depths reach.
    float below_m;
    bool held; ///< They are counted from a height that stays while the player jumps (wsmod_close_up_hold).
    bool flattened; ///< Casters past them are flattened onto its ends; false: they are cut away.
    /// The depth bias in place of the game's 8 steps of 1.8 cm, in this map's own steps (2.4 and 1.5 mm).
    INT depth_bias;
} WSModNearMapKind;

/// Where a map lies as it is drawn.
typedef struct {
    WSModCloseUp close_up; ///< In the clip space the scene has now, to draw it with.
    WSModCloseUp in_map; ///< In the clip space of the game's map as it is now, to look it up from.
} WSModNearPlace;

/// Call when the game makes its device.
///
/// @param device  The game's device.
void wsmod_near_maps_device_made(ID3D11Device* device);

/// Call when the game replaces its device: neither map is used any more.
void wsmod_near_maps_device_lost();

/// Call before drawing into them: makes both maps, the first time.
///
/// @return False if one could not be made, now or before (logged).
[[nodiscard]] bool wsmod_near_maps_ready();

/// Whether making them was tried and failed.
///
/// @return True if so: there is nothing to draw into.
[[nodiscard]] bool wsmod_near_maps_broken();

/// Call to learn how a map is drawn.
///
/// @param map  The map.
/// @return Its kind.
[[nodiscard]] const WSModNearMapKind* wsmod_near_maps_kind(WSModNearMap map);

/// Call, after wsmod_near_maps_ready, for what to draw into.
///
/// @param map  The map.
/// @return Its depth target, identity only.
[[nodiscard]] ID3D11DepthStencilView* wsmod_near_maps_target(WSModNearMap map);

/// Call once a frame, before the game's shadow map is rendered: one drawn anew lies elsewhere. Where is known from
/// wsmod_near_maps_games_placed, which does not come when nothing casts a shadow: the last trees' shadows slid over a
/// bare plain with the camera.
///
/// @param rendered  Whether it is drawn anew.
void wsmod_near_maps_games_starts(bool rendered);

/// Call when the game's map is about to be drawn anew: what the scenery map holds is looked up from the new one, if it
/// is not too old.
///
/// @param to_clip  The scene's matrix from the world to the light's clip space.
void wsmod_near_maps_games_placed(const float to_clip[4][4]);

/// Call when the game binds its map to render all of it: what the character map held is not used until it is drawn.
/// (The scenery's stays: wsmod_near_maps_games_placed has it looked up from the new one.)
void wsmod_near_maps_games_bound();

/// Whether it is known where the game's map lies as it is now.
///
/// @return True if so: ours can be placed for a frame that uses it again.
[[nodiscard]] bool wsmod_near_maps_games_known();

/// Call with the viewport the game draws its map through, for the lookups: it is half a texel in, which is several of
/// ours. One that cannot be the map's is left out, and what was kept stays.
///
/// @param game  The viewport.
void wsmod_near_maps_games_viewport(const D3D11_VIEWPORT* game);

/// Call to place a map around the player before it is drawn.
///
/// @param map      The map.
/// @param to_clip  The scene's matrix from the world to the light's clip space.
/// @param again    Whether the game's map is used again in this frame, and lies where it was drawn.
/// @param place    Receives where.
/// @return False if there is no player or its place cannot be used.
[[nodiscard]] bool wsmod_near_maps_place(WSModNearMap map, const float to_clip[4][4], bool again,
                                         WSModNearPlace* place);

/// Call once a map is drawn: from now on it is used.
///
/// @param map    The map.
/// @param place  Where it lies.
/// @param used   Where in it anything is, as uv: from [0], [1] to [2], [3].
void wsmod_near_maps_drawn(WSModNearMap map, const WSModNearPlace* place, const float used[4]);

/// Call when what a map held is not right any more: it is not used until it is drawn.
///
/// @param map  The map.
void wsmod_near_maps_forget(WSModNearMap map);

/// Call at a lighting draw, for the filter.
///
/// @param map  The map.
/// @return How the filter reads it (without `sunk_m`); no view if it holds nothing.
[[nodiscard]] WSModShadowFilterMap wsmod_near_maps_lookup(WSModNearMap map);

#endif
