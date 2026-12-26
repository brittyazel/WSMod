// far_trees.c - see far_trees.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "far_trees.h"

#include "picture_file.h"
#include "tree_pictures.h"

#include "../../platform/game/game_file.h"
#include "../../platform/log.h"

#include <stdlib.h>
#include <string.h>

/// What is wider to one side than this many times its height lies on the ground: it would look wrong standing up.
static constexpr float MOST_TIMES_WIDER = 2.0f;

static bool g_can_draw; ///< Set before the thread that reads is started.

// only the thread that reads uses these
static uint16_t g_names[WSMOD_TREE_KINDS][WSMOD_TREE_NAME_MAX];
static WSModTreeReach g_reaches[WSMOD_TREE_KINDS]; ///< Not known how high: there is nothing to draw of that kind.
static size_t g_kinds;
static WSModTreeKind* g_pending[WSMOD_TREE_KINDS]; ///< Those whose textures are still to be read.

static volatile LONG g_users[WSMOD_TREE_KINDS]; ///< How many trees of each kind there are; both threads count.

static volatile LONG g_unfinished; ///< How many kinds were read and do not have their pictures; both threads count.

static SRWLOCK g_lock = SRWLOCK_INIT;
// under the lock
static WSModTreeKind* g_fresh[WSMOD_TREE_KINDS]; ///< Those read whose pictures are to be drawn.
static bool g_outdated[WSMOD_TREE_KINDS]; ///< The pictures of these numbers are not to be used any more.

// only the thread that renders uses these
static bool g_ready[WSMOD_TREE_KINDS];
static WSModTreeSquare g_squares[WSMOD_SQUARES];

/// The pictures.
void wsmod_far_trees_start(ID3D11DeviceContext* context) {
    g_can_draw = wsmod_tree_pictures_make(context);
}

/// Reads a texture of a tree's.
///
/// @param name  Its file's name.
/// @return Its pixels; free them. nullptr if it cannot be read.
static uint8_t* read_texture(const uint16_t* name) {
    uint8_t* pixels = malloc((size_t)WSMOD_TREE_TEXTURE_SIDE * WSMOD_TREE_TEXTURE_SIDE * 4);
    const WSModGameFile file = wsmod_game_file_open(name);
    const bool read = pixels && wsmod_picture_file_read(&file, WSMOD_TREE_TEXTURE_SIDE, pixels);
    wsmod_game_file_close(&file);
    if (!read) {
        free(pixels);
        return nullptr;
    }
    return pixels;
}

/// Reads a kind of tree, but for its textures.
///
/// @param name  Its model's file.
/// @return It, or nullptr if it cannot be read (logged).
static WSModTreeKind* read_kind(const uint16_t* name) {
    WSModTreeKind* kind = calloc(1, sizeof *kind);
    const WSModGameFile file = wsmod_game_file_open(name);
    const bool read = kind && file.bytes && wsmod_tree_file_read(file.bytes, file.size, &kind->shape);
    wsmod_game_file_close(&file);
    if (!read) {
        wsmod_log("distance_render: the trees of %ls are not drawn far away: its file cannot be read",
                  (const wchar_t*)name);
        free(kind);
        return nullptr;
    }
    return kind;
}

/// Gives back a kind whose pictures are not drawn any more.
///
/// @param kind  It, or nullptr.
static void give_up(WSModTreeKind* kind) {
    if (kind) {
        InterlockedDecrement(&g_unfinished);
        wsmod_tree_kind_free(kind);
    }
}

/// Finds a number for a new kind of tree. One that no tree has any more is given up for it.
///
/// @return It, or WSMOD_TREE_KINDS if there is none (logged once).
static size_t free_number() {
    if (g_kinds < WSMOD_TREE_KINDS) {
        g_kinds++;
        return g_kinds - 1;
    }
    for (size_t i = 0; i < WSMOD_TREE_KINDS; i++) {
        if (g_users[i] == 0) {
            give_up(g_pending[i]);
            g_pending[i] = nullptr;
            return i;
        }
    }
    static bool said;
    if (!said) {
        said = true;
        wsmod_log("distance_render: more than %d kinds of trees: the others are not drawn far away",
                  WSMOD_TREE_KINDS);
    }
    return WSMOD_TREE_KINDS;
}

/// Finds a kind of tree; reads it if it is new.
///
/// @param name  Its model's file.
/// @return Its number, or WSMOD_TREE_KINDS if there is no room for it.
static size_t kind_of(const uint16_t* name) {
    for (size_t i = 0; i < g_kinds; i++) {
        if (_wcsicmp((const wchar_t*)g_names[i], (const wchar_t*)name) == 0) {
            return i;
        }
    }
    const size_t number = free_number();
    if (number == WSMOD_TREE_KINDS) {
        return number;
    }
    wcsncpy((wchar_t*)g_names[number], (const wchar_t*)name, WSMOD_TREE_NAME_MAX - 1);
    WSModTreeKind* kind = read_kind(name);
    WSModTreeReach reach = {};
    if (kind && kind->shape.wide < MOST_TIMES_WIDER * (kind->shape.high - kind->shape.low)) {
        reach.low = kind->shape.low;
        reach.high = kind->shape.high;
        reach.wide = kind->shape.wide;
        g_pending[number] = kind;
        InterlockedIncrement(&g_unfinished);
    }
    else {
        wsmod_tree_kind_free(kind);
    }
    g_reaches[number] = reach;
    // the pictures there are of another kind's
    AcquireSRWLockExclusive(&g_lock);
    give_up(g_fresh[number]);
    g_fresh[number] = nullptr;
    g_outdated[number] = true;
    ReleaseSRWLockExclusive(&g_lock);
    return number;
}

/// Adds a tree to a square's.
///
/// @param context  The WSModTreeSquare.
/// @param file     Its model's file.
/// @param place    Where it stands.
static void add_tree(void* context, const uint16_t* file, const WSModTreePlace* place) {
    WSModTreeSquare* square = context;
    const size_t kind = kind_of(file);
    if (kind == WSMOD_TREE_KINDS || !(g_reaches[kind].high > g_reaches[kind].low)) {
        return;
    }
    if (square->count == square->room) {
        const size_t room = square->room > 0 ? square->room * 2 : 64;
        WSModTree* more = realloc(square->trees, room * sizeof *more);
        if (!more) {
            return;
        }
        square->trees = more;
        square->room = room;
    }
    square->trees[square->count] = wsmod_tree_at(place, &g_reaches[kind], (uint32_t)kind);
    square->count++;
    InterlockedIncrement(&g_users[kind]);
}

/// Logs, once, that every kind of tree around has been read.
static void say_all() {
    static bool said;
    for (size_t i = 0; i < g_kinds; i++) {
        if (said || g_pending[i]) {
            return;
        }
    }
    LONG trees = 0;
    size_t kinds = 0;
    for (size_t i = 0; i < g_kinds; i++) {
        trees += g_users[i];
        kinds += g_users[i] > 0;
    }
    said = true;
    wsmod_log("distance_render: there are %ld trees of %zu kinds on the land around", trees, kinds);
}

/// The first that waits.
bool wsmod_far_trees_read_textures() {
    size_t number = 0;
    while (number < g_kinds && !g_pending[number]) {
        number++;
    }
    if (number == g_kinds) {
        return false;
    }
    WSModTreeKind* kind = g_pending[number];
    g_pending[number] = nullptr;
    for (size_t part = 0; part < kind->shape.part_count; part++) {
        for (size_t i = 0; i < WSMOD_TREE_LAYERS; i++) {
            const uint16_t* texture = kind->shape.parts[part].layers[i].file;
            kind->textures[part][i] = texture[0] != 0 ? read_texture(texture) : nullptr;
        }
    }
    AcquireSRWLockExclusive(&g_lock);
    g_fresh[number] = kind;
    ReleaseSRWLockExclusive(&g_lock);
    say_all();
    return true;
}

/// None if they cannot be drawn.
void wsmod_far_trees_read(const void* file, const size_t size, const WSModSquare square, WSModTreeSquare* out) {
    memset(out, 0, sizeof *out);
    if (g_can_draw) {
        wsmod_tree_places_read(file, size, square, add_tree, out);
    }
}

/// And forgets them.
void wsmod_far_trees_free(WSModTreeSquare* trees) {
    for (size_t i = 0; i < trees->count; i++) {
        InterlockedDecrement(&g_users[trees->trees[i].kind]);
    }
    free(trees->trees);
    memset(trees, 0, sizeof *trees);
}

/// In place of those that were there.
void wsmod_far_trees_put(const size_t place, WSModTreeSquare* trees) {
    wsmod_far_trees_free(&g_squares[place]);
    g_squares[place] = *trees;
    memset(trees, 0, sizeof *trees);
}

/// Frees them.
void wsmod_far_trees_clear(const size_t place) {
    wsmod_far_trees_free(&g_squares[place]);
}

/// One kind a frame: it takes eight pictures.
void wsmod_far_trees_frame() {
    WSModTreeKind* kind = nullptr;
    size_t number = 0;
    AcquireSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < WSMOD_TREE_KINDS; i++) {
        if (g_outdated[i]) {
            g_outdated[i] = false;
            g_ready[i] = false;
        }
        if (g_fresh[i] && !kind) {
            number = i;
            kind = g_fresh[i];
            g_fresh[i] = nullptr;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
    if (kind) {
        g_ready[number] = wsmod_tree_pictures_draw(number, kind);
        give_up(kind);
    }
}

/// By their count.
bool wsmod_far_trees_loading() {
    return g_unfinished > 0;
}

/// From all squares.
size_t wsmod_far_trees_choose(WSModTreeView* view, WSModTreeDrawn* drawn) {
    view->ready = g_ready;
    size_t count = 0;
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        count += wsmod_choose_trees(view, g_squares[i].trees, g_squares[i].count, &drawn[count],
                                    WSMOD_MOST_TREES_DRAWN - count);
    }
    return count;
}
