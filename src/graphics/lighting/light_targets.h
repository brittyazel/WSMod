// light_targets - the game's three light targets made as 16-bit float instead of 8-bit
//
// The game's renderer makes its screen-size targets in one function (FUN_140254810, build 16042), each with a call of
// the Direct3D 11 renderer's create-target method (FUN_14027b1d0). The first three are the pictures the scene's light
// is added up in (two that take turns, and the water's), as B8G8R8A8_UNORM: light above 1 is cut off, though the bloom
// that reads them keeps up to 4. This hooks the method and changes the format for those three calls, told apart by
// their return addresses. The engine makes the texture and its views from the one format, so they stay in step.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_LIGHTING_LIGHT_TARGETS_H
#define WSMOD_LIGHTING_LIGHT_TARGETS_H

/// Call to check that the game's code is what this expects, before anything is hooked.
///
/// @return True if it is build 16042's.
[[nodiscard]] bool wsmod_light_targets_known();

/// Call from the feature's apply, before the game makes its targets, once wsmod_light_targets_known said yes: from then
/// on the light targets are 16-bit float (again each time the window's size changes). One that cannot be made so is
/// made as the game asked. The first is logged.
///
/// @return False if the method cannot be hooked (logged): the targets stay 8-bit.
[[nodiscard]] bool wsmod_light_targets_install();

/// Call when nothing cuts the light off at 1 again any more: targets made from now on are as the game asks.
void wsmod_light_targets_stop();

#endif
