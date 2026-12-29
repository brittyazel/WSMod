// options - the foliage feature's settings: the [foliage] section of wsmod/settings.ini and of wsmod/diagnostics.ini
// (its debug_* keys). Pure C (host-testable).
//
// The keys, their defaults and ranges, the text a new settings.ini and diagnostics.ini get for the section, and reading
// the section.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FOLIAGE_OPTIONS_H
#define WSMOD_FOLIAGE_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>
#include <stdint.h>

/// `density_percent` when it is not set.
#define WSMOD_FOLIAGE_DEFAULT_DENSITY_PERCENT 300
/// The smallest `density_percent` accepted: the game's own density.
#define WSMOD_FOLIAGE_MIN_DENSITY_PERCENT 100
/// The largest `density_percent` accepted.
#define WSMOD_FOLIAGE_MAX_DENSITY_PERCENT 700

/// The keys of the [foliage] section, ending with a nullptr.
extern const char* const WSMOD_FOLIAGE_KEYS[];

/// The settings read from the [foliage] section.
typedef struct {
    uint32_t density_percent; ///< How many plants, in percent of the game's.
    bool debug_tune; ///< Take the density from a file while the game runs.
    bool debug_log_squares; ///< Log every 10 seconds how many squares of plants were built, how big and how fast.
} WSModFoliageOptions;

/// The comment written above the [foliage] line in a new settings.ini.
#define WSMOD_FOLIAGE_DESCRIPTION \
    "# On by default. Fuller grass and small plants: the game grows them on each 32 m square of ground by itself,\n" \
    "# sparsely in most places, and stops when a square reaches a fixed size. This grows more of them, on the same\n" \
    "# ground as the game does, and raises that size: no more on roads, and of stones, mushroom caps, and other\n" \
    "# solid things only as many as fit side by side. Where the plants hide the ground, as in a field of wheat,\n" \
    "# it stops too: more would not show. Celestion's flat curls, which all face one way in the\n" \
    "# game, face any direction, and grass whose tufts are all turned alike lies a little less evenly.\n" \
    "# Grass that lies nearly flat in the game stands up more, and plants that come out of a wall are left\n" \
    "# out. The game's clutter density setting still applies. More plants take more of the graphics card's time\n" \
    "# and memory. While the file wsmod\\foliage_off is in the game folder, the game's own plants are back, to\n" \
    "# compare.\n"

/// The text of the [foliage] section for a new settings.ini, without the [foliage] line. It reads back as the defaults;
/// a test checks that.
#define WSMOD_FOLIAGE_DEFAULT_SETTINGS \
    "# how many plants at most, in percent of the game's own (" WSMOD_INI_TEXT(WSMOD_FOLIAGE_MIN_DENSITY_PERCENT) "-" \
    WSMOD_INI_TEXT(WSMOD_FOLIAGE_MAX_DENSITY_PERCENT) ")\n" \
    "density_percent = " WSMOD_INI_TEXT(WSMOD_FOLIAGE_DEFAULT_DENSITY_PERCENT) "\n"

/// The section of diagnostics.ini: the debugging keys.
#define WSMOD_FOLIAGE_DIAGNOSTICS_SETTINGS \
    "# yes = log every 10 seconds how many squares of plants were built, how many are bigger than the game allows\n" \
    "# or were stopped by the limit, their size, how long they took on a worker and the main thread, and how many\n" \
    "# plants were left out as they came out of a wall\n" \
    "debug_log_squares = no\n" \
    "# yes = while the file wsmod\\foliage_density.txt is there, use the number in it instead of density_percent,\n" \
    "# looked at a few times a second, to try densities while the game runs\n" \
    "debug_tune = no\n"

/// Call with the feature's section to get its settings. Unset keys keep their defaults.
///
/// @param section   The [foliage] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message naming the line if a value is wrong.
/// @param err_size  Size of `err`, in bytes.
/// @return False if a value is wrong: log `err` and leave the game as it was.
[[nodiscard]] bool wsmod_foliage_options_read(const WSModIniSection* section, WSModFoliageOptions* out, char* err,
                                              size_t err_size);

#endif
