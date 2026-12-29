// time_of_day - the world's day or night on demand (a diagnostic)
//
// For looking at the lighting at another hour without waiting for it. While the file wsmod\time_of_day.txt is there the
// world's clock stands at the time in it ("day", "night", "22", or "22:30"), or runs from it ("5:00 120": a day in 120
// seconds); once it is gone the clock goes on where it would be by now. Only this client's picture of the world
// changes: the server is told nothing.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TIME_OF_DAY_H
#define WSMOD_TIME_OF_DAY_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_time_of_day_feature;

#endif
