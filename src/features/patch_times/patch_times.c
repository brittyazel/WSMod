// patch_times.c - takes the comparison of times out of the game's check of its patch files (see patch_times.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "patch_times.h"

#include "../../platform/game/image.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"

#include <stddef.h>
#include <stdint.h>

/// Where FUN_1401ba2a0 has worked out how far a file's time is from its record's (rax), build 16042.
static constexpr uint32_t COMPARE_RVA = 0x1ba32d;
static constexpr uint8_t COMPARE_BYTES[] = {
        0x48, 0x3d, 0x00, 0x2d, 0x31, 0x01, // cmp rax, 20000000   (two seconds)
        0x76, 0x0a, // jbe same                                    (go on to the SHA-1)
        0xb8, 0x07, 0x00, 0x03, 0xa0, // mov eax, 0xa0030007       (the file's time is wrong)
    };

/// The jump in COMPARE_BYTES, and what goes in place of its first byte: the same jump, always taken.
static constexpr size_t JUMP_OFFSET = 6;
static constexpr uint8_t ALWAYS_JUMP[] = {0xeb};

/// Checks the game's code, then has it take the jump at any time. This is before the game's own code runs, so before
/// it looks at the files.
///
/// @param settings  Not read: the feature has no settings of its own.
static void apply([[maybe_unused]] const WSModIniSection* settings) {
    if (!wsmod_game_image_matches(COMPARE_RVA, COMPARE_BYTES, sizeof COMPARE_BYTES)) {
        wsmod_log("patch_times: the code that checks the patch files is not the build this knows, nothing changed");
        return;
    }
    uint8_t* const compare = wsmod_game_image_rva_to_ptr(COMPARE_RVA, sizeof COMPARE_BYTES);
    if (!compare || !wsmod_memory_write_code(compare + JUMP_OFFSET, ALWAYS_JUMP, sizeof ALWAYS_JUMP)) {
        wsmod_log("patch_times: could not write to the code that checks the patch files, nothing changed");
        return;
    }
    wsmod_log("patch_times: the patch files may have any date; the game still checks what is in them");
}

const WSModFeature wsmod_patch_times_feature = {
        .name = "patch_times",
        .enabled_by_default = true,
        .description =
        "# The game does not start if the dates of the files in its Patch folder have changed, as copying them can do:\n"
        "# it opens the old launcher, which says \"Patch failed\". This has it take any date. It still checks what is in\n"
        "# the files.\n",
        .default_settings = nullptr,
        .keys = nullptr,
        .apply = apply,
    };
