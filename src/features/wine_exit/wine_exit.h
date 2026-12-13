// wine_exit - a fix for the game hanging on exit under Wine
//
// Under Wine the game sometimes freezes while shutting down (window frozen, audio still playing) and has to
// be force quit. When the game asks to exit, this ends the process at once instead of running the normal
// ExitProcess shutdown, whose DLL-detach and thread-teardown phase is where Wine can get stuck. Only active
// under Wine; real Windows is left alone.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WINE_EXIT_H
#define WSMOD_WINE_EXIT_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. It does nothing off Wine, never fails the caller and logs what it did.
extern const WSModFeature wsmod_wine_exit_feature;

#endif
