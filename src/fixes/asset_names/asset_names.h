// asset_names - gives the game the files it asks for by a wrong name
//
// The game's data and code name some files that are not in its archives, though the file that was meant is there under
// a slightly different name (right_names). The game then goes without: a weapon without its texture, an effect that
// does not show. For a texture its code wants at once it writes an error report with a dump into its Errors folder, as
// for the picture shown once the server has been silent for 7 seconds: the interface asks for it in UI\\Icons, and the
// folder is UI\\Icon.
//
// Every file is opened by name through one function, and looked for by name through another. Only when one of them
// finds nothing is the name looked up in the list, and the function called again with the right one. So a file that is
// there is never replaced, not by a list entry either, and files that are found cost nothing more.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ASSET_NAMES_H
#define WSMOD_ASSET_NAMES_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_asset_names_feature;

#endif
