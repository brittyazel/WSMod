// clouds - the shadows that the game's clouds cast, for what it does not light itself
//
// The game's lighting takes up to 60% of the sun's light away under clouds. How much cloud there is where is the last
// channel of a cube picture of the sky, which it draws anew ten times a second or more often. This says what it takes
// to look that up: clouds.hlsl does. Only for the thread that renders. Build 16042.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_CLOUDS_H
#define WSMOD_GAME_CLOUDS_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stdint.h>

/// What clouds.hlsl needs, in the world.
typedef struct {
    ID3D11ShaderResourceView* sky; ///< The cube picture; nullptr: there are no shadows. Kept here.
    float from[3]; ///< Where the shadows are measured from.
    float most; ///< How dark they are at most, 0 to 1.
    float way[3]; ///< The way to the clouds.
    float plane[4]; ///< Times a place from there, and 1: how far along that way they are.
} WSModClouds;

/// Call to get a scene's.
///
/// @param context  The immediate context.
/// @param scene    The scene.
/// @param clouds   Receives them; with `most` 0 if there are none.
void wsmod_clouds_of(ID3D11DeviceContext* context, const uint8_t* scene, WSModClouds* clouds);

#endif
