// weather - rain and gray skies that come and go (a trial)
//
// The game has no weather that changes: some places have a sky it always rains from. This lets it rain from the others,
// and turns their sky gray for as long. It is in two parts:
//
// - zone_forecast/ decides what weather there is in a zone, whoever says so, and how it turns into other weather. So far
//   only a file says so (weather_file), in Galeras alone.
// - weather_effects/ shows it: gray skies (sky_weather) and the rain (rain_drawing). It asks the forecast what there is.
//   The forecast knows nothing of it.
//
// Off by default. The file wsmod\weather_off takes the weather away while the game runs.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WEATHER_H
#define WSMOD_WEATHER_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_weather_feature;

#endif
