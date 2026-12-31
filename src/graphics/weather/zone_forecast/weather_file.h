// weather_file - the weather from a small text file, to try it while the game runs. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_WEATHER_FILE_H
#define WSMOD_WEATHER_FILE_H

#include "weather_state.h"

/// Call to read what the file asks for: "clear", "clouds", or "rain", then, if wanted, how much of it in percent
/// (100 without) and in how many seconds it comes (20 without), as "rain 50 5".
///
/// @param text  What is in the file.
/// @param wish  Receives it.
/// @return False if it does not say that, as for an empty text.
[[nodiscard]] bool wsmod_weather_file_read(const char* text, WSModWeatherWish* wish);

#endif
