// sky_set - the moment the game works out what a sky looks like, shared by the features that change it
//
// Every frame FUN_1407d3560(sky, time) sets where each of a sky's models stands, their colors, and the light the sky
// gives, for the time of day its manager holds (build 16042); two skies while one turns into the other. This module
// owns the single hook on it, so features can act before and after it without hooking it twice.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_SKY_SET_H
#define WSMOD_GAME_SKY_SET_H

#include <stdint.h>

/// What a feature does around it, on the thread that renders.
typedef struct {
    /// Runs before the game works a sky out. May be nullptr.
    ///
    /// @param sky  The sky.
    void (*before)(uint8_t* sky);

    /// Runs once it has.
    ///
    /// @param sky  The sky.
    void (*after)(uint8_t* sky);
} WSModSkyWatcher;

/// Call to check, before hooking anything, that the function is the build this was written for.
///
/// @return True if its first bytes are what this build has, or were before this module hooked it.
[[nodiscard]] bool wsmod_sky_set_known();

/// Call from a feature's apply to act around it. The first call installs the hook.
///
/// @param watcher  What to do; copied.
/// @return False if the game's code is not known, the hook cannot be installed, or there are too many. The reason is in
///         the log.
[[nodiscard]] bool wsmod_sky_set_watch(const WSModSkyWatcher* watcher);

/// Call from a watcher's `after`: the game works out every sky of the place it is in, one that another covers wholly
/// too.
///
/// @param sky  The sky.
/// @return How much of what is seen and lights things is its, 0 to 1.
[[nodiscard]] float wsmod_sky_share(const uint8_t* sky);

/// Call from a watcher's `after`: how much of the outdoors' sky a sky is. The game lays others over that, as a room's
/// while the camera is in it; this does not go down for them.
///
/// @param sky  The sky.
/// @return It, from 0 (it is one laid over) up; the outdoors' together are the whole.
[[nodiscard]] float wsmod_sky_outdoor_share(const uint8_t* sky);

/// Call from a watcher's `after`: how much a sky is a room's, laid over the outdoors' while the camera is in the room;
/// two rooms' while it goes from one into the other. (The game has a third kind of its own, laid over both.)
///
/// @param sky  The sky.
/// @return It, from 0 (it is no room's) up; the rooms' together are the whole.
[[nodiscard]] float wsmod_sky_room_share(const uint8_t* sky);

/// Call to learn which skies a sky is one of: they change with the world.
///
/// @param sky  The sky.
/// @return What works them out, to compare.
[[nodiscard]] const uint8_t* wsmod_sky_skies(const uint8_t* sky);

/// Call to tell the world's skies from those of a picture in the interface, which the game works out the same way.
///
/// @param sky  The sky.
/// @return True if it is one of the world's.
[[nodiscard]] bool wsmod_sky_of_world(const uint8_t* sky);

/// Call to get at the file a sky was loaded from, as it is in memory.
///
/// @param sky  The sky.
/// @return It.
[[nodiscard]] const uint8_t* wsmod_sky_file(const uint8_t* sky);

/// Call before reading what a sky was loaded with, or adding to it: the game makes a sky first and loads it in the
/// background.
///
/// @param sky  The sky.
/// @return True once it is all there.
[[nodiscard]] bool wsmod_sky_loaded(const uint8_t* sky);

/// Call to learn where a sky keeps the path of its file, for wsmod_file_name_text (game/sky_models).
///
/// @param sky  The sky.
/// @return The address of the text; 0 if it has none.
[[nodiscard]] uint64_t wsmod_sky_path(const uint8_t* sky);

#endif
