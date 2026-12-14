// args_fixer - the Args Fixer feature
//
// The game expects its command line to start with its first argument, not with the program name that Windows
// puts there. This makes the game see it that way, whatever started it. Without it the game falls into
// launcher mode and exits. Needed for every use of the loader.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ARGS_FIXER_H
#define WSMOD_ARGS_FIXER_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_args_fixer_feature;

#endif
