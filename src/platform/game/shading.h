// shading - the numbers by which the game's own shaders light things, and by which a color is bright
//
// Read by the C code and by the shaders alike, so that neither has a copy of its own: only #defines and comments. After
// a change run tools/build_shaders.py; a test compares the compiled shaders with what they were made from.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_SHADING_H
#define WSMOD_GAME_SHADING_H

/// How bright a color looks to the eye: these shares of its red, green, and blue (WorldPS has them).
#define WSMOD_EYE_RED 0.2125f
#define WSMOD_EYE_GREEN 0.7154f
#define WSMOD_EYE_BLUE 0.0721f

/// What most of the game's materials give back of the light on them: of the sky's, and of the sun's on what faces it
/// (the middle one of the game's 69).
#define WSMOD_MATERIAL_SKY 0.92f
#define WSMOD_MATERIAL_SUN 0.83f

/// The sky's light on a surface that faces n, from the nine numbers a color has: the first times EVEN; the next three
/// times ACROSS and -n.y, n.z, and -n.x; the fifth, sixth, and eighth times PAIR and n.x n.y, -n.y n.z, and -n.z n.x;
/// the seventh times DEPTH_SQUARED and n.z n.z - 1/3; the ninth times DIFFERENCE and n.x n.x - n.y n.y.
#define WSMOD_SKY_EVEN 0.28209481f
#define WSMOD_SKY_ACROSS 0.32573500f
#define WSMOD_SKY_PAIR 0.27313712f
#define WSMOD_SKY_DEPTH_SQUARED 0.23654369f
#define WSMOD_SKY_DIFFERENCE 0.13656856f

#endif
