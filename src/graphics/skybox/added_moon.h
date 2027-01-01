// added_moon - a moon for skies that have none
//
// 26 of the skies that go around have no moon in their file, and at night the light comes from where nothing is to be
// seen. A sky's file lists its models, and the game loads, places, and gives back each of them by that list: a moon put
// at its end, as the file is unpacked, is one of the sky's own from then on. It is listed as clear at every hour, as the
// moons are that the game never shows, and sky_places shows it by night as it does those.
//
// Five of them stay without: their clouds or canopy are drawn before the moon is, which would stand in front of them.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ADDED_MOON_H
#define WSMOD_ADDED_MOON_H

/// Call once at start, before the game loads a sky.
///
/// @return False if the game's code is not known or a hook cannot be installed: no sky is given one.
[[nodiscard]] bool wsmod_added_moon_install();

#endif
