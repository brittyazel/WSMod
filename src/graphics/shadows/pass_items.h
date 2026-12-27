// pass_items - taking the items of some models out of a pass of the game's render queue, and drawing only those after
//
// A pass's list is a chain of items (game/render_sort has their layout), each with its model; a character's armour,
// weapon and hair are models of their own, attached to its body's. wsmod_pass_items_take walks the chain once, notes
// the items of the wanted models, and clears the mask of those that are to be drawn only later: the runner leaves out
// an item with no mask. wsmod_pass_items_only then makes the chain hold just the noted items for a second run, and
// wsmod_pass_items_put_back makes it what it was. Works on the game's memory, but calls nothing of the game's, so it is
// tested on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PASS_ITEMS_H
#define WSMOD_PASS_ITEMS_H

#include <stddef.h>
#include <stdint.h>

/// The most models wanted, and items noted; past them the rest stay as they are.
constexpr size_t WSMOD_PASS_ITEMS_MODELS = 128;
constexpr size_t WSMOD_PASS_ITEMS_MAX = 1024;

/// A model whose items are wanted.
typedef struct {
    const uint8_t* model; ///< A character's body.
    bool only_later; ///< Its items are left out of the first run; false: they are in both.
} WSModPassItemsModel;

/// The wanted models and their items: zero it to start.
typedef struct {
    WSModPassItemsModel models[WSMOD_PASS_ITEMS_MODELS];
    size_t model_count;
    uint8_t* items[WSMOD_PASS_ITEMS_MAX];
    uint32_t masks[WSMOD_PASS_ITEMS_MAX]; ///< As they were.
    uint8_t* nexts[WSMOD_PASS_ITEMS_MAX]; ///< As they were.
    uint8_t* links[WSMOD_PASS_ITEMS_MAX]; ///< Where the pointer to each was kept, as they were.
    size_t item_count;
    bool full; ///< The last walk had no room for an item of a wanted model.
    uint8_t* renderer; ///< The model renderer the noted items are drawn by; with none, that of the pass's first model;
                       ///< nullptr without one.
    uint8_t* first; ///< The chain's first item as it was, between _only and _put_back.
} WSModPassItems;

/// Call before the first run: notes the wanted models' items (those of the models attached to them too), and takes out
/// the ones drawn only later.
///
/// @param items  The wanted models (model_count of them); receives their items.
/// @param head   Where the chain starts: the pass's list in the queue.
/// @param mask   Which items are drawn.
/// @param draw   The models' draw: only items whose handler draws with it are noted, and only those of one renderer.
void wsmod_pass_items_take(WSModPassItems* items, uint8_t* const* head, uint32_t mask, const void* draw);

/// Call instead of _only and _put_back when the noted items are to be left out of a run and not drawn by themselves:
/// gives them their masks back after it.
///
/// @param items  The items; none are noted after it.
void wsmod_pass_items_give_back(WSModPassItems* items);

/// Call after the first run: gives the noted items their masks back, and makes the chain hold only them.
///
/// @param items  The items.
/// @param head   Where the chain starts.
void wsmod_pass_items_only(WSModPassItems* items, uint8_t** head);

/// Call after the second run: makes the chain what it was, both ways, even if the run sorted it. (The game empties the
/// chain through each item's link to where the pointer to it is kept: with a wrong one it never ends.)
///
/// @param items  The items.
/// @param head   Where the chain starts.
void wsmod_pass_items_put_back(WSModPassItems* items, uint8_t** head);

#endif
