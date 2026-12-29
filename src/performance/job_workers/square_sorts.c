// square_sorts.c - has the game sort the land's squares whole (see square_sorts.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "square_sorts.h"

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
        0x75, 0x10, // jne pieces                   (more than one: cut the list up, sort, and merge it as jobs)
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
void wsmod_square_sorts_install() {
    for (size_t i = 0; i < SORT_COUNT; i++) {
        if (!wsmod_game_image_matches(PIECES_RVAS[i], PIECES_BYTES, sizeof PIECES_BYTES)) {
            wsmod_log("job_workers: the sorts of the land's squares are not the build this knows, they are left alone");
            return;
        }
    }
    for (size_t i = 0; i < SORT_COUNT; i++) {
        uint8_t* const pieces = wsmod_game_image_rva_to_ptr(PIECES_RVAS[i], sizeof PIECES_BYTES);
        if (!pieces || !wsmod_memory_write_code(pieces + JUMP_OFFSET, NO_JUMP, sizeof NO_JUMP)) {
            wsmod_log("job_workers: could not write to the sort at rva 0x%x, it still uses the game's jobs",
                      PIECES_RVAS[i]);
            return;
        }
    }
    wsmod_log("job_workers: the land's squares are sorted without the game's jobs");
}
