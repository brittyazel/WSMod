// url_mapper - redirect the web addresses the game contacts
//
// The client takes its web addresses from two places, neither of them the command line: the RealmDataCenter data
// table (the banner host, the login hosts, the shop) and its own image (the crash report address, the default
// patcher host). They belong to a service that no longer exists. This feature logs the table row's strings and
// overwrites any string that matches a replace rule in settings.ini with a text of the same length or shorter,
// in the row before the game uses it and in the image at startup.
//
// The rules' {server} is the server the game is started with, so that it is said in one place: args_fixer and
// custom_server come before this feature in the list, and settle the command line. That matters most for the crash
// reports, which hold the player's Windows name, the command line and a dump: they went to Bezgelor from players of any
// other server.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_URL_MAPPER_H
#define WSMOD_URL_MAPPER_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. It hooks a function at a fixed address, so it first checks that the
/// bytes there are the ones it expects and, with a log line saying so, does not hook it if they are not (the
/// strings in the image are replaced before that check).
extern const WSModFeature wsmod_url_mapper_feature;

#endif
