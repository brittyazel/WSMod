// character_list - the world scene's list of the characters in the view being drawn. Pure C (host-testable).
//
// The game (build 16042) lists the characters in a view (FUN_14035b0e0, see game/scene_view) before it works out their
// poses and draws them: props of class C_140b65d10, from the scene's +0x14a8, linked through each one's +0x440 (where
// the pointer to it is kept) and +0x448 (the next one). One taken off the list is, for that view, as one outside it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_CHARACTER_LIST_H
#define WSMOD_GAME_CHARACTER_LIST_H

#include <stddef.h>
#include <stdint.h>

/// Where the scene keeps the list's first character.
constexpr size_t WSMOD_CHARACTER_LIST = 0x14a8;
/// Where a character keeps its model (a pointer).
constexpr size_t WSMOD_CHARACTER_MODEL = 0x20;
/// Where a character keeps the frame it was last drawn for the camera in (int32), as the scene counts them (+0x350).
constexpr size_t WSMOD_CHARACTER_DRAWN_FRAME = 0x3c0;

/// Decides about one listed character.
///
/// @param context    What was given with it.
/// @param character  The character.
/// @param min        Its world box: the smallest corner.
/// @param max        The largest.
/// @return True to take it off the list.
typedef bool WSModCharacterLeaveOut(void* context, uint8_t* character, const float min[3], const float max[3]);

/// What wsmod_character_list_filter did.
typedef struct {
    uint32_t listed; ///< Characters on the list before.
    uint32_t left_out; ///< Of them, taken off.
} WSModCharactersLeftOut;

/// Call once the game has built the list, before it is read, on the thread that built it (scene_view's
/// wsmod_scene_view_watch_characters does): takes off, as the game itself does, every character `leave_out` says.
///
/// @param scene      The scene.
/// @param leave_out  Decides; never asked about one without a model or whose box is not one (empty, or not numbers),
///                   which stay.
/// @param context    Handed to it.
/// @return How many characters there were, and how many were taken off.
WSModCharactersLeftOut wsmod_character_list_filter(uint8_t* scene, WSModCharacterLeaveOut* leave_out, void* context);

#endif
