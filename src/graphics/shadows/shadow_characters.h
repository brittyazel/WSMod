// shadow_characters - the shadows of what is around the player, from two close-ups of the sun's view
//
// One shadow map spread over the ground the shadows reach has texels of a couple of centimetres. Seen from a few metres
// their steps show, so the filter blurs every edge by more than a texel, and a character's shadow has no crisp outline.
// So the characters around the player get a map of their own (the character map), 4096 texels over 26 m of ground:
// about three times as fine as the scenery's.
//
// The world's shadow map is drawn as one pass of the game's render queue, whose items each carry their model. Before it
// is drawn, the items of the characters whose whole body lies in the close-up's window are taken out of it
// (pass_items); after it, the game's runner draws them alone, with the light's matrix in the model renderer changed to
// the close-up's (close_up) and our map as the target. The sun's rays are parallel, so all of such a character's shadow
// falls in the window wherever it lands: it is not missed in the game's map, and its blurred edge does not show around
// the sharp one. A character only partly in the window, or near its sides, is in both, and the close-up fades out along
// them.
//
// The game's map is drawn every second frame (shadow_reuse). A crisp shadow drawn that seldom shows twice as its
// character runs: in its place, then a step behind. So in the frames between, the game renders what is around
// the player alone (game/scene_view), the characters into this map: the game binds its own map and clears it as ever,
// and the feature has that clear left out while wsmod_shadow_characters_alone.
//
// What else is rendered then, the scenery and the characters farther off, goes into the second map (the scenery map):
// as many texels over 80 m of ground, cut off 25 m above the player. Under trees hundreds of metres tall the game's map
// holds nothing but the trees, and the game gives what stands in their shade no shadow at all (game/scene_view gives it
// one here): that is where this map is needed. It is drawn in each of those frames (in every second of them, a big
// character walking by was shaded by where it had been, all of it, and flickered). Its draws are recorded on several
// threads where parallel_draws draws the passes: they do not depend on their order, as the game's map's do not. At a
// low frame rate the game's map is drawn every frame, and this one only every tenth of a second (scenery_age): the
// characters farther off, whose shadows the game's map has where they are now, would have a second one trailing behind,
// so they are left out of it. It is forgotten when it gets too old.
//
// The filter (filter_ps) takes the darkest of the three maps. A shadow from either of ours darkens the sky's light too,
// so it shows where a tree already takes the sun; the scenery's less, the higher above the ground what casts it is.
//
// Every call is on the thread that renders, but wsmod_shadow_characters_before_recorded_draw.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_CHARACTERS_H
#define WSMOD_SHADOW_CHARACTERS_H

#include "reuse_rule.h"
#include "shadow_filter.h"
#include "shadow_zoom.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

/// Call once, from the feature's apply. Logs what happened; if the game's code is not known, the characters stay in the
/// game's map.
void wsmod_shadow_characters_install();

/// Whether the character map is on (installed; it may still fail to be made).
///
/// @return True if on.
[[nodiscard]] bool wsmod_shadow_characters_on();

/// Call when the game makes its device.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
void wsmod_shadow_characters_device_made(ID3D11Device* device, ID3D11DeviceContext* immediate);

/// Call when the game replaces its device.
void wsmod_shadow_characters_device_lost();

/// Whether the characters alone are being rendered: the game's map must keep what it holds, and its zoom.
///
/// @return True while they are.
[[nodiscard]] bool wsmod_shadow_characters_alone();

/// Call when the game binds its shadow map to render all of it: what the character map held is no longer used.
void wsmod_shadow_characters_map_bound();

/// Whether the characters are being drawn into the character map now: then a draw of the game's is one of theirs, and
/// wsmod_shadow_characters_before_draw is called for it in place of the map pass.
///
/// @return True while they are.
[[nodiscard]] bool wsmod_shadow_characters_drawing();

/// Whether a frame that uses the game's map again is wanted, as the scenery map was not drawn for long: it is drawn
/// only in those.
///
/// @return What to ask reuse_rule.
[[nodiscard]] WSModShadowReuseWish wsmod_shadow_characters_wish();

/// Call once the rule has answered.
///
/// @param wished  Whether the game's map is used again only because it was wished for.
/// @param slow    Whether the frame rate has been low for a while.
void wsmod_shadow_characters_answered(bool wished, bool slow);

/// Call before each such draw: our targets, viewport and rasterizer state bound, unless they still are.
///
/// @param c  The immediate context.
void wsmod_shadow_characters_before_draw(ID3D11DeviceContext* c);

/// Call before each such draw that is recorded on another context, on the thread recording it: the same bound there.
/// Nothing is put back, since the state ends with the recording.
///
/// @param c     The deferred context.
/// @param ours  The recording's: the rasterizer state of ours it has bound, identity only; nullptr to start. nullptr
///              itself if there is no room to keep it: the state is then worked out at each draw.
void wsmod_shadow_characters_before_recorded_draw(ID3D11DeviceContext* c, ID3D11RasterizerState** ours);

/// Call at a lighting draw that reads the map, for the filter.
///
/// @param zoom  The refit's zoom the game's map was drawn with; nullptr: not zoomed.
/// @return The two maps and how they are looked up; no view for one that holds nothing.
[[nodiscard]] WSModShadowFilterMaps wsmod_shadow_characters_for_filter(const WSModShadowZoom* zoom);

#endif
