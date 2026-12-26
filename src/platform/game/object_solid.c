// object_solid.c - see object_solid.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "object_solid.h"

static WSModObjectSolid* g_solid;

/// The last who says so.
void wsmod_object_solid_tell(WSModObjectSolid* solid) {
    g_solid = solid;
}

/// Asks them.
float wsmod_object_solid(const WSModBody* body) {
    return g_solid ? g_solid(body) : 1.0f;
}
