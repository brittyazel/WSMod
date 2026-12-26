// stand_ins.c - see stand_ins.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "stand_ins.h"

#include "model_pictures.h"
#include "placed_models.h"

#include "../../platform/game/game_file.h"
#include "../../platform/game/map_squares.h"
#include "../../platform/game/picture_file.h"
#include "../../platform/log.h"

#include <stdlib.h>
#include <string.h>

/// How large a texture is, as it is read.
static constexpr size_t TEXTURE_BYTES = (size_t)WSMOD_MODEL_TEXTURE_SIDE * WSMOD_MODEL_TEXTURE_SIDE * 4;

/// The stand-ins of a square.
typedef struct {
    size_t count;
    size_t room;
    WSModStandIn* objects;
} Square;

// only the thread that reads uses these
static uint16_t g_names[WSMOD_MODEL_KINDS][WSMOD_MODEL_NAME_MAX];
static WSModModelReach g_reaches[WSMOD_MODEL_KINDS]; ///< Not known how high: there is nothing to draw of that kind.
static size_t g_kinds;
static uint32_t g_asked_for[WSMOD_MODEL_KINDS]; ///< When each kind last came up, counted in kinds asked for.
static uint32_t g_asked;
static WSModModelKind* g_pending[WSMOD_MODEL_KINDS]; ///< Those whose textures are still to be read.

/// A texture as it was read. Most models of a kind of tree share theirs, and come one after another.
typedef struct {
    uint16_t name[WSMOD_MODEL_NAME_MAX];
    uint8_t* pixels; ///< nullptr: there is nothing here.
    uint32_t used; ///< When it last was.
} Kept;
static Kept g_kept[16];
static uint32_t g_reads;

static volatile LONG g_users[WSMOD_MODEL_KINDS]; ///< How many objects there are of each kind; both threads count.
static volatile LONG g_unfinished; ///< How many kinds were read and do not have their pictures; both threads count.

static SRWLOCK g_lock = SRWLOCK_INIT;
// under the lock
static WSModModelKind* g_fresh[WSMOD_MODEL_KINDS]; ///< Those read whose pictures are to be drawn.
static bool g_outdated[WSMOD_MODEL_KINDS]; ///< The pictures of these numbers are not to be used any more.

// only the thread that renders uses these
static bool g_ready[WSMOD_MODEL_KINDS];
static Square* g_squares[WSMOD_SQUARES];

/// Finds a texture among those kept, or reads it in place of the one longest not used.
///
/// @param name  Its file's name.
/// @return Its pixels, plain grey if it cannot be read; nullptr if there is no memory for them.
static const uint8_t* keep_texture(const uint16_t* name) {
    g_reads++;
    Kept* oldest = &g_kept[0];
    for (size_t i = 0; i < sizeof g_kept / sizeof g_kept[0]; i++) {
        Kept* kept = &g_kept[i];
        if (kept->pixels && _wcsicmp((const wchar_t*)kept->name, (const wchar_t*)name) == 0) {
            kept->used = g_reads;
            return kept->pixels;
        }
        if (oldest->pixels && (!kept->pixels || kept->used < oldest->used)) {
            oldest = kept;
        }
    }
    if (!oldest->pixels) {
        oldest->pixels = malloc(TEXTURE_BYTES);
    }
    if (!oldest->pixels) {
        return nullptr;
    }
    memset(oldest->pixels, 128, TEXTURE_BYTES);
    const WSModGameFile file = wsmod_game_file_open(name);
    (void)wsmod_picture_file_read(&file, WSMOD_MODEL_TEXTURE_SIDE, oldest->pixels); // else it stays grey
    wsmod_game_file_close(&file);
    memcpy(oldest->name, name, sizeof oldest->name);
    oldest->used = g_reads;
    return oldest->pixels;
}

/// Forgets the textures that are kept.
static void forget_textures() {
    for (size_t i = 0; i < sizeof g_kept / sizeof g_kept[0]; i++) {
        free(g_kept[i].pixels);
        g_kept[i].pixels = nullptr;
    }
}

/// Reads a texture of a model's.
///
/// @param name  Its file's name.
/// @return Its pixels; free them. nullptr if there is no memory for them.
static uint8_t* read_texture(const uint16_t* name) {
    const uint8_t* kept = keep_texture(name);
    uint8_t* pixels = kept ? malloc(TEXTURE_BYTES) : nullptr;
    if (pixels) {
        memcpy(pixels, kept, TEXTURE_BYTES);
    }
    return pixels;
}

/// Reads a model, but for its textures.
///
/// @param name  Its file.
/// @return It, or nullptr if it cannot be read (logged).
static WSModModelKind* read_kind(const uint16_t* name) {
    WSModModelKind* kind = calloc(1, sizeof *kind);
    const WSModGameFile file = wsmod_game_file_open(name);
    const bool read = kind && file.bytes && wsmod_model_shape_read(file.bytes, file.size, &kind->shape);
    wsmod_game_file_close(&file);
    if (!read) {
        wsmod_log("lod: %ls has no stand-in: its file cannot be read", (const wchar_t*)name);
        free(kind);
        return nullptr;
    }
    return kind;
}

/// Gives back a kind whose pictures are not drawn any more.
///
/// @param kind  It, or nullptr.
static void give_up(WSModModelKind* kind) {
    if (kind) {
        InterlockedDecrement(&g_unfinished);
        wsmod_model_kind_free(kind);
    }
}

/// Finds a number for a new kind of model. Of those that no object has any more the one that has not come up for
/// longest is given up for it.
///
/// @return It, or WSMOD_MODEL_KINDS if there is none (logged once).
static size_t free_number() {
    if (g_kinds < WSMOD_MODEL_KINDS) {
        g_kinds++;
        return g_kinds - 1;
    }
    size_t oldest = WSMOD_MODEL_KINDS;
    for (size_t i = 0; i < WSMOD_MODEL_KINDS; i++) {
        if (g_users[i] == 0 && (oldest == WSMOD_MODEL_KINDS || g_asked_for[i] < g_asked_for[oldest])) {
            oldest = i;
        }
    }
    if (oldest < WSMOD_MODEL_KINDS) {
        give_up(g_pending[oldest]);
        g_pending[oldest] = nullptr;
        return oldest;
    }
    static bool said;
    if (!said) {
        said = true;
        wsmod_log("lod: more than %d kinds of models are around: the others have no stand-ins", WSMOD_MODEL_KINDS);
    }
    return WSMOD_MODEL_KINDS;
}

/// Finds the kind an object is of; reads its model if it is new.
///
/// @param name  Its file.
/// @param type  What type of object it is.
/// @return Its number, or WSMOD_MODEL_KINDS if there is no room for it.
static size_t kind_of(const uint16_t* name, const WSModObjectType* type) {
    g_asked++;
    for (size_t i = 0; i < g_kinds; i++) {
        if (_wcsicmp((const wchar_t*)g_names[i], (const wchar_t*)name) == 0) {
            g_asked_for[i] = g_asked;
            return i;
        }
    }
    const size_t number = free_number();
    if (number == WSMOD_MODEL_KINDS) {
        return number;
    }
    g_asked_for[number] = g_asked;
    wcsncpy((wchar_t*)g_names[number], (const wchar_t*)name, WSMOD_MODEL_NAME_MAX - 1);
    WSModModelKind* kind = read_kind(name);
    WSModModelReach reach = {};
    if (kind && kind->shape.wide < type->most_times_wider * (kind->shape.high - kind->shape.low)) {
        reach.low = kind->shape.low;
        reach.high = kind->shape.high;
        reach.wide = kind->shape.wide;
        g_pending[number] = kind;
        InterlockedIncrement(&g_unfinished);
    }
    else {
        wsmod_model_kind_free(kind);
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

/// Adds an object to a square's.
///
/// @param context  The Square.
/// @param file     Its model's file.
/// @param place    Where it stands.
static void add_object(void* context, const uint16_t* file, const WSModModelPlace* place) {
    Square* square = context;
    const size_t kind = kind_of(file, place->type);
    if (kind == WSMOD_MODEL_KINDS || !(g_reaches[kind].high > g_reaches[kind].low)) {
        return;
    }
    if (square->count == square->room) {
        const size_t room = square->room > 0 ? square->room * 2 : 64;
        WSModStandIn* more = realloc(square->objects, room * sizeof *more);
        if (!more) {
            return;
        }
        square->objects = more;
        square->room = room;
    }
    square->objects[square->count] = wsmod_stand_in_at(place, &g_reaches[kind], (uint32_t)kind);
    square->count++;
    InterlockedIncrement(&g_users[kind]);
}

/// Logs, once, that every kind of model around has been read.
static void say_all() {
    static bool said;
    for (size_t i = 0; i < g_kinds; i++) {
        if (said || g_pending[i]) {
            return;
        }
    }
    LONG objects = 0;
    size_t kinds = 0;
    for (size_t i = 0; i < g_kinds; i++) {
        objects += g_users[i];
        kinds += g_users[i] > 0;
    }
    said = true;
    wsmod_log("lod: %ld objects of %zu kinds around have stand-ins", objects, kinds);
}

/// Reads the textures of the first kind that waits for them (see WSModSquareReader).
///
/// @return False if none does.
static bool read_textures() {
    size_t number = 0;
    while (number < g_kinds && !g_pending[number]) {
        number++;
    }
    if (number == g_kinds) {
        forget_textures();
        return false;
    }
    WSModModelKind* kind = g_pending[number];
    g_pending[number] = nullptr;
    for (size_t part = 0; part < kind->shape.part_count; part++) {
        for (size_t i = 0; i < WSMOD_MODEL_LAYERS; i++) {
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

/// Reads what stands on a square (see WSModSquareReader).
///
/// @param file    The square's file.
/// @param size    Its size in bytes.
/// @param number  Which it is.
/// @return A Square, or nullptr if nothing on it has a stand-in.
static void* read_square(const void* file, const size_t size, const WSModSquare number) {
    Square* square = calloc(1, sizeof *square);
    if (square) {
        wsmod_placed_models_read(file, size, number, add_object, square);
    }
    if (square && square->count == 0) {
        free(square);
        return nullptr;
    }
    return square;
}

/// Gives a square's stand-ins back, on either thread.
///
/// @param made  The Square.
static void drop_square(void* made) {
    Square* square = made;
    for (size_t i = 0; i < square->count; i++) {
        InterlockedDecrement(&g_users[square->objects[i].kind]);
    }
    free(square->objects);
    free(square);
}

/// Takes the stand-ins of a place away.
///
/// @param place  The place.
static void clear_square(const size_t place) {
    if (g_squares[place]) {
        drop_square(g_squares[place]);
        g_squares[place] = nullptr;
    }
}

/// Has a square's stand-ins drawn from now on.
///
/// @param place   Its place.
/// @param number  Which it is.
/// @param made    The Square.
static void put_square(const size_t place, [[maybe_unused]] const WSModSquare number, void* made) {
    clear_square(place);
    g_squares[place] = made;
}

static const WSModSquareReader READER = {
        .start = wsmod_model_pictures_make, .read = read_square, .drop = drop_square, .put = put_square,
        .clear = clear_square, .read_more = read_textures,
    };

/// Of all squares.
bool wsmod_stand_ins_read() {
    return wsmod_picture_file_known() && wsmod_map_squares_read_for(&READER);
}

/// One kind a frame: it takes eight pictures.
void wsmod_stand_ins_frame() {
    WSModModelKind* kind = nullptr;
    size_t number = 0;
    AcquireSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < WSMOD_MODEL_KINDS; i++) {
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
        g_ready[number] = wsmod_model_pictures_draw(number, kind);
        give_up(kind);
    }
}

/// By their count.
bool wsmod_stand_ins_loading() {
    return g_unfinished > 0;
}

/// From all squares.
size_t wsmod_stand_ins_choose(WSModStandInView* view, WSModStandInDrawn* drawn) {
    view->ready = g_ready;
    size_t count = 0;
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        if (g_squares[i]) {
            count += wsmod_choose_stand_ins(view, g_squares[i]->objects, g_squares[i]->count, &drawn[count],
                                            WSMOD_MOST_STAND_INS - count);
        }
    }
    return count;
}
