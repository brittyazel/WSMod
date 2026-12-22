// shadow_casters - takes the characters whose shadows cannot show off the shadow map's list. Pure C
// (host-testable).
//
// The list is the game's (build 16042): the scene's (+0x14a8) list of character props (class C_140b65d10) in the view
// being drawn, linked through each prop's +0x440 (where the pointer to it is kept) and +0x448 (the next one).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_POSES_SHADOW_CASTERS_H
#define WSMOD_PARALLEL_POSES_SHADOW_CASTERS_H

#include "model_set.h"

#include "../../utils/shadow_reach.h"

#include <stddef.h>
#include <stdint.h>

/// Where the scene keeps the list's first prop.
static constexpr size_t WSMOD_CASTERS_LIST = 0x14a8;

/// What wsmod_shadow_casters_drop did.
typedef struct {
    uint32_t listed; ///< Props on the list before.
    uint32_t dropped; ///< Of them, taken off.
} WSModCastersDropped;

/// Call once the game has built the list for the shadow map, before it is read, on the thread that built it: takes
/// off, as the game itself takes a prop off, every prop whose shadow cannot show (wsmod_shadow_reach_may_show).
///
/// @param scene   The scene.
/// @param camera  What the shadow map is drawn for.
/// @param unseen  Receives the models of the props taken off (one that does not fit leaves its prop on).
/// @return How many props there were, and how many were taken off.
WSModCastersDropped wsmod_shadow_casters_drop(uint8_t* scene, const WSModShadowCamera* camera,
                                              WSModModelSet* unseen);

#endif
