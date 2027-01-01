// world_skies - what the world's skies of a frame are together, and what is changed in them
//
// The game works out every sky of the place the camera is in, each frame (platform/game/sky_set): two of the outdoors'
// while one turns into the other, and over them a room's while the camera is in the room. This adds them up by how much
// there is of each: how much of a day it is, how much of the sky is a painted picture, and from what light on things
// glow. And it changes two things in them, each time the game has worked one out: their suns shine (sky_suns), and no
// more glows in rooms than outdoors.
//
// The glow: a room (a cave, a house) can have a small sky of its own. Once the camera is in the room the game takes
// the look of the whole picture from that sky, over about a second and a half: its colors, contrast, and brightness,
// and from what light on things glow. Many interiors have nearly all light glow (a mine from 5% of white on, where the
// outdoors around it has 50%), and the glow is added to the picture: a cave that was dim from outside became bright
// around the player. The room keeps its look here, but light glows in it only from where it does outdoors at that hour
// (at midnight that is 12% there, and with the day's 50% the cave became darker as one walked in). It is raised in the
// room's sky, so the game's own fade between the skies has it come and go.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_WORLD_SKIES_H
#define WSMOD_LIGHTING_WORLD_SKIES_H

/// What is changed in the skies.
typedef struct {
    float sun_shine; ///< How many times as bright the suns are.
    /// The least light that glows in rooms, as a share of that outdoors: 1 for the same. A room that has more keeps it;
    /// 0: as in the game.
    float room_glow;
} WSModSkiesLook;

/// How light glows outdoors.
typedef struct {
    float from; ///< What is brighter than this glows, by as much as it is.
    float strength; ///< How much of that is added to the picture.
} WSModSkiesGlow;

/// Call from the feature's apply: watches the game work out its skies. They stay the game's until
/// wsmod_world_skies_set.
///
/// @return False if they cannot be watched (logged).
[[nodiscard]] bool wsmod_world_skies_install();

/// Call on the thread that renders to set what is changed, from the next sky on.
///
/// @param look  It, or nullptr for the game's own skies.
void wsmod_world_skies_set(const WSModSkiesLook* look);

/// Call once a frame on the thread that renders, after its lights: the skies worked out from then on are the next
/// frame's, whose rooms glow by what was seen of the outdoors in this one.
void wsmod_world_skies_frame_end();

/// Call to learn how much of a day it is outdoors: by the hour in a sky that has a day, by the light in one of a single
/// mood. A room's sky says nothing.
///
/// @param by_the_light  How much of a day it is by the light.
/// @return 0 at night to 1 by day.
[[nodiscard]] float wsmod_world_skies_day(float by_the_light);

/// Call to learn how much of a night it is outdoors, by the hour. A sky of a single mood has none, however dark it is:
/// what light a gloomy place has was chosen for it.
///
/// @return 0 by day to 1 at night.
[[nodiscard]] float wsmod_world_skies_night();

/// Call to learn how light glows outdoors.
///
/// @return As it was in the last frame; all 0 while that is not known.
[[nodiscard]] WSModSkiesGlow wsmod_world_skies_glow();

/// Call to learn how much of the sky that is seen is a painted picture.
///
/// @return 0 to 1; 0 while the skies are the game's.
[[nodiscard]] float wsmod_world_skies_painted();

#endif
