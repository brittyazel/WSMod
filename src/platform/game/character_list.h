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
/// Where a character keeps its model (a pointer), and the next character in the list.
constexpr size_t WSMOD_CHARACTER_MODEL = 0x20;
constexpr size_t WSMOD_CHARACTER_NEXT = 0x448;
/// Where a model keeps its place in the world (three floats: the last row of its matrix). A character's box is loose:
/// its middle moves by over a metre while the character stands still.
constexpr size_t WSMOD_MODEL_PLACE = 0x80;

/// Call to learn how much room a character takes in the world: the one box every feature goes by.
///
/// The box the scene keeps for it (+0x100) has room for all its animations, 20 m across for a man of 2 m, so it says
/// hidden, out of view or near too seldom. The box is the one round its model's body in the animations it plays now,
/// made larger by a margin, and no larger than the scene's; or the scene's where the model has none (all 0: small
/// things, whose scene box is close enough). The model keeps that box (+0x610 and +0x620), but the game brings it up to
/// date only when something asks for it: one an animation was started after (+0x630 is 0) is worked out here, and the
/// model left as it is.
///
/// Call it where the game itself reads the models: in the job that lists the characters, or as they are drawn. Working
/// out a pose frees the animations that have ended.
///
/// @param character  The character.
/// @param margin_m   What to allow on every side for what the body's box may lack: what the character holds or rides,
///                   and how far it has moved since the box was worked out.
/// @param min        Receives the smallest corner.
/// @param max        Receives the largest.
/// @return False if it has no model, or the scene's box is not one (empty, or not numbers).
[[nodiscard]] bool wsmod_character_box(const uint8_t* character, float margin_m, float min[3], float max[3]);

/// Decides about one listed character.
///
/// @param context    What was given with it.
/// @param character  The character.
/// @param min        Its box (wsmod_character_box): the smallest corner.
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
/// @param margin_m   The boxes' margin, as wsmod_character_box has it.
/// @param leave_out  Decides; never asked about one that has no box, which stays.
/// @param context    Handed to it.
/// @return How many characters there were, and how many were taken off.
WSModCharactersLeftOut wsmod_character_list_filter(uint8_t* scene, float margin_m, WSModCharacterLeaveOut* leave_out,
                                                   void* context);

#endif
