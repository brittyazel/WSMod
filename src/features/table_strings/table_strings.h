// table_strings - look at (and later replace) the text in the game's RealmDataCenter table
//
// The client takes the web addresses it contacts, such as the store banner host, from the RealmDataCenter data
// table, not from the command line, and the addresses in it belong to a service that no longer exists. This
// feature finds those strings in the loaded row, logs them, and can overwrite one with a text of the same
// length or shorter (replace rules in settings.ini), before the game uses it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TABLE_STRINGS_H
#define WSMOD_TABLE_STRINGS_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. It hooks a function at a fixed address, so it first checks that the
/// bytes there are the ones it expects and does nothing, with a log line saying so, if they are not.
extern const WSModFeature wsmod_table_strings_feature;

#endif
