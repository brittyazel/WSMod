// parallel_sorts.c - has the game sort the scene's two lists whole (see parallel_sorts.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "parallel_sorts.h"

#include "../../platform/game/image.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"

#include <stddef.h>
#include <stdint.h>

/// Where each sort has worked out how many pieces to cut its list into (rsi), build 16042: in FUN_140370f00 (items
/// linked at +0x70) and in FUN_140371550 (+0x588). Both read the same from here to the call's address.
static constexpr uint32_t PIECES_RVAS[] = {0x370f91, 0x3715e4};
static constexpr uint8_t PIECES_BYTES[] = {
        0x48, 0x83, 0xfe, 0x01, // cmp rsi, 1
        0x75, 0x10, // jne pieces                   (more than one: cut the list up, sort and merge it as jobs)
        0x45, 0x33, 0xc9, // xor r9d, r9d           (one: sort it here; no context for the comparison)
        0x49, 0x8b, 0xd2, // mov rdx, r10           (where the items keep their links)
        0xe8, // call FUN_140370b30                 (the game's list sort), then return
    };
static constexpr size_t SORT_COUNT = sizeof PIECES_RVAS / sizeof PIECES_RVAS[0];

/// The jump in PIECES_BYTES, and what goes in its place: two instructions that do nothing.
static constexpr size_t JUMP_OFFSET = 4;
static constexpr uint8_t NO_JUMP[] = {0x90, 0x90};

/// Checks both sorts, then takes the jump out of each. With only one of them written the other's list is still cut
/// up, which does no harm.
///
/// @param settings  Not read: the feature has no settings of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    for (size_t i = 0; i < SORT_COUNT; i++) {
        if (!wsmod_game_image_matches(PIECES_RVAS[i], PIECES_BYTES, sizeof PIECES_BYTES)) {
            wsmod_log("parallel_sorts: the scene's list sorts are not the build this knows, nothing changed");
            return;
        }
    }
    for (size_t i = 0; i < SORT_COUNT; i++) {
        uint8_t* const pieces = wsmod_game_image_rva_to_ptr(PIECES_RVAS[i], sizeof PIECES_BYTES);
        if (!wsmod_memory_write_code(pieces + JUMP_OFFSET, NO_JUMP, sizeof NO_JUMP)) {
            wsmod_log("parallel_sorts: could not write to the scene's list sort at %x, it still uses the game's jobs",
                      PIECES_RVAS[i]);
            return;
        }
    }
    wsmod_log("parallel_sorts: the scene's two lists are sorted without the game's jobs");
}

/// The defaults it changed: off until 0.2.0, so an older settings.ini's "enabled = no" is that old default.
static const WSModDefaultChange CHANGED_DEFAULTS[] = {
        {.version = "0.2.0", .key = "enabled", .value = "no"},
        {},
    };

const WSModFeature wsmod_parallel_sorts_feature = {
        .name = "parallel_sorts",
        .enabled_by_default = true,
        .description =
        "# Experimental, on by default. Every frame the game sorts two of the scene's lists by splitting each into\n"
        "# tiny jobs, and every job waits its turn at one lock that all of the game's threads share. This has the\n"
        "# game sort them whole, as it does short lists, in the same order, so its threads wait less for each other.\n",
        .default_settings = nullptr,
        .diagnostics_settings = nullptr,
        .keys = nullptr,
        .changed_defaults = CHANGED_DEFAULTS,
        .apply = apply,
    };
