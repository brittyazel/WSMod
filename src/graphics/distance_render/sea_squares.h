// sea_squares - the game's squares that have the sea, and one of ours among them
//
// The game draws the sea on the squares of ground of 32 m in view (build 16042), and nothing of it without one. So one
// more is put on the scene's list while it does: a square of ours, which has the waves of one of the game's and lies
// out of sight. The game draws it last, and what is bound then is what the far sea is drawn with.
//
// The game has squares without waves itself, far out, where its own haze hid them. It is made to leave their sea out
// meanwhile: the far sea takes its place, with waves. Only on the thread that renders. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_DISTANCE_RENDER_SEA_SQUARES_H
#define WSMOD_DISTANCE_RENDER_SEA_SQUARES_H

#include <stdint.h>

/// What the game gives a square whose record has no waves: the first kind, and none of that in its pictures. With waves
/// of its own a square has more than one kind.
constexpr uint32_t WSMOD_NO_WAVES = 1;

/// The waves of one of the game's squares.
typedef struct {
    uint32_t kinds; ///< Which of its four kinds of wave there are, a bit for each; up to WSMOD_NO_WAVES: it has none.
    int32_t column; ///< Which square it is, from the west,
    int32_t row; ///< and from the north.
    /// Where on the game's picture of how much of each kind there is those of the square are: a place in the square,
    /// 0 to 1, times the first two and the last two added. The game's shader does that to whatever place it is given.
    float place[4];
} WSModSeaWaves;

/// Call before the game draws the sea, to choose whose waves ours has and to make it. Nothing of the game's changes.
///
/// @param scene   The scene.
/// @param middle  Where the player is, in the world.
/// @return False if there is no square with the sea to take them of: then there is none of ours to add.
[[nodiscard]] bool wsmod_sea_squares_choose(uint8_t* scene, const float middle[3]);

/// Call to learn whose waves were chosen.
///
/// @return They.
[[nodiscard]] const WSModSeaWaves* wsmod_sea_squares_waves();

/// Call right before the game's step that lists the squares it draws: puts ours on the scene's list, and has the game
/// leave out the sea of those without waves.
void wsmod_sea_squares_add();

/// Call right after that step: the game's are as they were.
void wsmod_sea_squares_take_back();

/// Call to learn whether ours is the last of those whose sea the game draws in this picture: then what is bound once it
/// has drawn is ours.
///
/// @param scene  The scene.
/// @return True if so.
[[nodiscard]] bool wsmod_sea_squares_ours_is_last(const uint8_t* scene);

#endif
