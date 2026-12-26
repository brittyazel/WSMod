// stand_ins.c - see stand_ins.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "stand_ins.h"

#include "building_shape.h"
#include "model_pictures.h"
#include "placed_models.h"
#include "simple_shapes.h"

#include "../../platform/game/game_file.h"
#include "../../platform/game/map_squares.h"
#include "../../platform/game/picture_file.h"
#include "../../platform/log.h"

#include <stdlib.h>
#include <string.h>

/// The forms a kind can have. A model can be a kind in several: for its small objects and for its large ones.
typedef enum {
    FORM_PICTURE,
    FORM_LARGE, ///< Pictures too, of more pixels.
    FORM_SMALL, ///< And of fewer.
    FORM_SIMPLE,
    FORM_FINE,
    FORM_FINEST,
    FORMS
} Form;

/// The first number a kind of each form can have, how many there are, and what they are called in the log.
static constexpr size_t FIRST[FORMS] = {
        0, WSMOD_PICTURE_KINDS, WSMOD_FIRST_SMALL_KIND, WSMOD_SOLID_KINDS, WSMOD_SOLID_KINDS + WSMOD_SIMPLE_KINDS,
        WSMOD_SOLID_KINDS + WSMOD_SIMPLE_KINDS + WSMOD_FINE_KINDS,
    };
static constexpr size_t ROOM[FORMS] = {
        WSMOD_PICTURE_KINDS, WSMOD_LARGE_KINDS, WSMOD_SMALL_KINDS, WSMOD_SIMPLE_KINDS, WSMOD_FINE_KINDS,
        WSMOD_FINEST_KINDS,
    };
static const char* const NAMES[FORMS] = {
        "pictures", "large pictures", "small pictures", "simple shapes", "fine shapes", "finest shapes",
    };
/// The coarser form a kind gets if there is no room for it in one; FORMS: there is none.
static constexpr Form COARSER[FORMS] = {FORM_SMALL, FORM_PICTURE, FORMS, FORMS, FORM_SIMPLE, FORM_FINE};
/// Of how many simple shapes each form is; 0: it is pictures.
static constexpr size_t PARTS[FORMS] = {0, 0, 0, 1, WSMOD_FINE_PARTS, WSMOD_FINEST_PARTS};

/// From this radius on a solid object is a fine shape, in metres: 600 m away it is some 200 pixels wide on a screen of
/// 1440, and with the few triangles of a simple one it has another outline.
static constexpr float FINE_RADIUS_M = 40.0f;
/// And from this one on another is a large picture: it is over 400 pixels high there, and an ordinary one has 192.
static constexpr float LARGE_RADIUS_M = 80.0f;
/// Up to this one it is a small picture: that is about 96 pixels high there, as many as it has.
static constexpr float SMALL_RADIUS_M = 18.0f;

/// How large a texture is, as it is read.
static constexpr size_t TEXTURE_BYTES = (size_t)WSMOD_MODEL_TEXTURE_SIDE * WSMOD_MODEL_TEXTURE_SIDE * 4;

/// The stand-ins of a square.
typedef struct {
    size_t count;
    size_t room;
    WSModStandIn* objects; ///< In the order of their blocks.
    WSModStandInBlock blocks[WSMOD_BLOCKS_ACROSS * WSMOD_BLOCKS_ACROSS];
} Square;

// only the thread that reads uses these
static uint16_t g_names[WSMOD_ALL_KINDS][WSMOD_MODEL_NAME_MAX];
static uint32_t g_looks[WSMOD_ALL_KINDS]; ///< The look (WSModModelPlace) of each: with another it is another kind.
static uint32_t g_marks[WSMOD_ALL_KINDS]; ///< Worked out of each name, to find it faster.
static WSModModelReach g_reaches[WSMOD_ALL_KINDS]; ///< Not known how high: there is nothing to draw of that kind.
static Form g_coarsest[WSMOD_ALL_KINDS]; ///< The coarsest form each kind's model can have.
static size_t g_counts[FORMS]; ///< How many numbers of each form were given out.
static uint32_t g_asked_for[WSMOD_ALL_KINDS]; ///< When each kind last came up, counted in kinds asked for.
static uint32_t g_asked;
static WSModModelKind* g_pending[WSMOD_ALL_KINDS]; ///< Those whose textures are still to be read.

/// A texture as it was read. Most models of a kind of tree share theirs, and come one after another.
typedef struct {
    uint16_t name[WSMOD_MODEL_NAME_MAX];
    uint8_t* pixels; ///< nullptr: there is nothing here.
    uint32_t used; ///< When it last was.
} Kept;
static Kept g_kept[16];
static uint32_t g_reads;

static volatile LONG g_users[WSMOD_ALL_KINDS]; ///< How many objects there are of each kind; both threads count.
static volatile LONG g_unfinished; ///< How many kinds were read and are not finished; both threads count.

static SRWLOCK g_lock = SRWLOCK_INIT;
// under the lock
static WSModModelKind* g_fresh[WSMOD_ALL_KINDS]; ///< Those read that are to be put on the graphics card.
static bool g_outdated[WSMOD_ALL_KINDS]; ///< What there is of these numbers is not to be used any more.

// only the thread that renders uses these
static bool g_ready[WSMOD_ALL_KINDS];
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

/// Reads the shape of a building.
///
/// @param file  Its file.
/// @param name  That file's name.
/// @param look  Which look it has.
/// @param out   Receives it.
/// @return False if it cannot be read.
static bool read_building(const WSModGameFile* file, const uint16_t* name, const uint32_t look, WSModModelShape* out) {
    uint16_t outside_name[WSMOD_MODEL_NAME_MAX];
    if (!wsmod_building_outside(file->bytes, file->size, name, outside_name)) {
        return false;
    }
    const WSModGameFile outside = wsmod_game_file_open(outside_name);
    const bool read = outside.bytes &&
        wsmod_building_shape_read(file->bytes, file->size, outside.bytes, outside.size, look, out);
    wsmod_game_file_close(&outside);
    return read;
}

/// Reads a model or a building, but for its textures.
///
/// @param name  Its file.
/// @param look  Which look it has.
/// @return It, or nullptr if it cannot be read (logged).
static WSModModelKind* read_kind(const uint16_t* name, const uint32_t look) {
    WSModModelKind* kind = calloc(1, sizeof *kind);
    const WSModGameFile file = wsmod_game_file_open(name);
    const bool read = kind && file.bytes &&
        (wsmod_model_shape_read(file.bytes, file.size, &kind->shape) ||
         read_building(&file, name, look, &kind->shape));
    wsmod_game_file_close(&file);
    if (!read) {
        wsmod_log("lod: %ls has no stand-in: its file cannot be read", (const wchar_t*)name);
        free(kind);
        return nullptr;
    }
    return kind;
}

/// Gives back a kind that is finished, or not needed any more.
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
/// @param form  Its form.
/// @return It, or WSMOD_ALL_KINDS if there is none.
static size_t free_number(const Form form) {
    if (g_counts[form] < ROOM[form]) {
        return FIRST[form] + g_counts[form];
    }
    size_t oldest = WSMOD_ALL_KINDS;
    for (size_t i = FIRST[form]; i < FIRST[form] + ROOM[form]; i++) {
        if (g_users[i] == 0 && (oldest == WSMOD_ALL_KINDS || g_asked_for[i] < g_asked_for[oldest])) {
            oldest = i;
        }
    }
    return oldest;
}

/// Takes a number for a new kind; what was kept of the one that had it is given up.
///
/// @param form    The kind's form.
/// @param number  What free_number gave.
static void take_number(const Form form, const size_t number) {
    if (number == FIRST[form] + g_counts[form]) {
        g_counts[form]++;
    }
    give_up(g_pending[number]);
    g_pending[number] = nullptr;
}

/// Logs, once for each form, that there is no room for more kinds of it.
///
/// @param form  The form.
static void say_full(const Form form) {
    static bool said[FORMS];
    if (!said[form]) {
        said[form] = true;
        wsmod_log("lod: more than %zu kinds are around as %s: the others have %s", ROOM[form], NAMES[form],
                  COARSER[form] != FORMS ? "coarser stand-ins" : "no stand-ins");
    }
}

/// Works a number out of a name, whatever the size of its letters, that hardly another has.
///
/// @param name  The name, with an end.
/// @param look  The look that belongs to it.
/// @return It.
static uint32_t mark_of(const uint16_t* name, const uint32_t look) {
    uint32_t mark = 2166136261u ^ look;
    for (; *name != 0; name++) {
        const uint16_t small = *name >= 'A' && *name <= 'Z' ? (uint16_t)(*name + ('a' - 'A')) : *name;
        mark = (mark ^ small) * 16777619u;
    }
    return mark;
}

/// Finds a kind that was read.
///
/// @param name  Its file.
/// @param look  Its look.
/// @param mark  Of both.
/// @param form  Its form.
/// @return Its number, or WSMOD_ALL_KINDS if there is none.
static size_t find_kind(const uint16_t* name, const uint32_t look, const uint32_t mark, const Form form) {
    for (size_t i = FIRST[form]; i < FIRST[form] + g_counts[form]; i++) {
        if (g_marks[i] == mark && g_looks[i] == look &&
            _wcsicmp((const wchar_t*)g_names[i], (const wchar_t*)name) == 0) {
            g_asked_for[i] = g_asked;
            return i;
        }
    }
    return WSMOD_ALL_KINDS;
}

/// Which form is the coarsest that a model can have.
///
/// @param type  Its type.
/// @param kind  It, or nullptr if there is nothing to draw of it.
/// @return FORM_SIMPLE or a finer one, or FORM_SMALL if it gets pictures.
static Form coarsest_form(const WSModObjectType* type, const WSModModelKind* kind) {
    if (!type->solid) {
        return FORM_SMALL;
    }
    const Form first = type->detailed ? FORM_FINE : FORM_SIMPLE;
    if (!kind || wsmod_simple_shape_can(&kind->shape, PARTS[first])) {
        return first;
    }
    return wsmod_simple_shape_can(&kind->shape, PARTS[first + 1]) ? first + 1 : FORM_SMALL;
}

/// Which form an object has.
///
/// @param reach     Its kind's; not known how high: there is nothing to draw, in any form.
/// @param place     The object.
/// @param coarsest  The coarsest its model can have.
/// @return It.
static Form form_of(const WSModModelReach* reach, const WSModModelPlace* place, const Form coarsest) {
    const float radius = wsmod_stand_in_radius(reach, place->scale);
    if (coarsest != FORM_SMALL) {
        const Form large = place->type->detailed ? FORM_FINEST : FORM_FINE;
        return radius >= FINE_RADIUS_M ? large : coarsest;
    }
    if (radius >= LARGE_RADIUS_M) {
        return FORM_LARGE;
    }
    return radius >= SMALL_RADIUS_M ? FORM_PICTURE : FORM_SMALL;
}

/// Reads a kind of model for an object, and gives it a number: of its form, or of a coarser one if there is no room.
///
/// @param name   Its file.
/// @param place  The object.
/// @return Its number, or WSMOD_ALL_KINDS if there is no room for it.
static size_t new_kind(const uint16_t* name, const WSModModelPlace* place) {
    const WSModObjectType* type = place->type;
    WSModModelKind* kind = read_kind(name, place->look);
    WSModModelReach reach = {};
    const Form coarsest = coarsest_form(type, kind);
    if (kind && (coarsest != FORM_SMALL ||
                 kind->shape.wide < type->most_times_wider * (kind->shape.high - kind->shape.low))) {
        memcpy(reach.min, kind->shape.min, sizeof reach.min);
        memcpy(reach.max, kind->shape.max, sizeof reach.max);
        reach.low = kind->shape.low;
        reach.high = kind->shape.high;
        reach.wide = kind->shape.wide;
    }
    else {
        wsmod_model_kind_free(kind);
        kind = nullptr;
    }
    Form form = form_of(&reach, place, coarsest);
    size_t number = free_number(form);
    while (number == WSMOD_ALL_KINDS) {
        say_full(form);
        form = COARSER[form];
        if (form == FORMS) {
            wsmod_model_kind_free(kind);
            return number;
        }
        number = free_number(form);
    }
    take_number(form, number);
    if (kind) {
        g_pending[number] = kind;
        InterlockedIncrement(&g_unfinished);
    }
    g_asked_for[number] = g_asked;
    g_marks[number] = mark_of(name, place->look);
    g_looks[number] = place->look;
    wcsncpy((wchar_t*)g_names[number], (const wchar_t*)name, WSMOD_MODEL_NAME_MAX - 1);
    g_reaches[number] = reach;
    g_coarsest[number] = coarsest;
    // what is there is of another kind
    AcquireSRWLockExclusive(&g_lock);
    give_up(g_fresh[number]);
    g_fresh[number] = nullptr;
    g_outdated[number] = true;
    ReleaseSRWLockExclusive(&g_lock);
    return number;
}

/// Finds the kind an object is of; reads its model if it is new.
///
/// @param name   Its file.
/// @param place  The object.
/// @return Its number, or WSMOD_ALL_KINDS if there is no room for it.
static size_t kind_of(const uint16_t* name, const WSModModelPlace* place) {
    g_asked++;
    const uint32_t mark = mark_of(name, place->look);
    size_t found[FORMS];
    size_t known = WSMOD_ALL_KINDS;
    for (Form form = 0; form < FORMS; form++) {
        found[form] = find_kind(name, place->look, mark, form);
        known = found[form] < WSMOD_ALL_KINDS ? found[form] : known;
    }
    if (known == WSMOD_ALL_KINDS) {
        // without room a model is not read again for each of its objects
        const Form usual = place->type->solid ? FORM_SIMPLE : FORM_SMALL;
        if (free_number(usual) == WSMOD_ALL_KINDS) {
            say_full(usual);
            return WSMOD_ALL_KINDS;
        }
        return new_kind(name, place);
    }
    if (!(g_reaches[known].high > g_reaches[known].low)) {
        return known;
    }
    for (Form form = form_of(&g_reaches[known], place, g_coarsest[known]); form != FORMS; form = COARSER[form]) {
        if (found[form] < WSMOD_ALL_KINDS) {
            return found[form];
        }
        if (free_number(form) < WSMOD_ALL_KINDS) {
            return new_kind(name, place);
        }
    }
    return known;
}

/// Adds an object to a square's.
///
/// @param context  The Square.
/// @param file     Its model's file.
/// @param place    Where it stands.
static void add_object(void* context, const uint16_t* file, const WSModModelPlace* place) {
    Square* square = context;
    const size_t kind = kind_of(file, place);
    if (kind == WSMOD_ALL_KINDS || !(g_reaches[kind].high > g_reaches[kind].low)) {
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

/// Logs, once, that every kind of model around has been read. There is nothing that waits.
static void say_all() {
    static bool said;
    LONG objects = 0;
    size_t kinds[FORMS] = {};
    for (size_t form = 0; form < FORMS && !said; form++) {
        for (size_t i = FIRST[form]; i < FIRST[form] + ROOM[form]; i++) {
            objects += g_users[i];
            kinds[form] += g_users[i] > 0;
        }
    }
    if (objects > 0) {
        said = true;
        wsmod_log("lod: %ld objects around have stand-ins: %zu kinds as pictures, %zu as large ones, %zu as small "
                  "ones, %zu as simple shapes, %zu as fine ones, %zu as the finest", objects,
                  kinds[FORM_PICTURE], kinds[FORM_LARGE],
                  kinds[FORM_SMALL], kinds[FORM_SIMPLE], kinds[FORM_FINE], kinds[FORM_FINEST]);
    }
}

/// Makes a solid kind's shape, and gives back the textures it was coloured with.
///
/// @param number  The kind's number.
/// @param kind    The kind.
static void make_simple(const size_t number, WSModModelKind* kind) {
    Form form = FORM_SIMPLE;
    while (form + 1 < FORMS && number >= FIRST[form + 1]) {
        form++;
    }
    const size_t parts = PARTS[form];
    kind->simple = malloc(parts * sizeof *kind->simple);
    if (kind->simple &&
        !wsmod_simple_shape_make(&kind->shape, kind->textures, WSMOD_MODEL_TEXTURE_SIDE, parts, kind->simple)) {
        wsmod_log("lod: %ls has no stand-in: it cannot be made simple", (const wchar_t*)g_names[number]);
        free(kind->simple);
        kind->simple = nullptr;
    }
    for (size_t i = 0; i < WSMOD_MODEL_PARTS * WSMOD_MODEL_LAYERS; i++) {
        uint8_t** texture = &kind->textures[i / WSMOD_MODEL_LAYERS][i % WSMOD_MODEL_LAYERS];
        free(*texture);
        *texture = nullptr;
    }
}

/// Reads the textures of the first kind that waits for them, and makes its simple shape if it gets one (see
/// WSModSquareReader).
///
/// @return False if none does.
static bool read_textures() {
    size_t number = 0;
    while (number < WSMOD_ALL_KINDS && !g_pending[number]) {
        number++;
    }
    if (number == WSMOD_ALL_KINDS) {
        forget_textures();
        say_all();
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
    if (number >= WSMOD_SOLID_KINDS) {
        make_simple(number, kind);
    }
    AcquireSRWLockExclusive(&g_lock);
    g_fresh[number] = kind;
    ReleaseSRWLockExclusive(&g_lock);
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
    if (square) {
        wsmod_stand_ins_sort(square->objects, square->count, square->blocks);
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

/// Makes what the stand-ins are kept in.
///
/// @param context  The game's immediate context.
/// @return False if it cannot be made (logged).
static bool start(ID3D11DeviceContext* context) {
    return wsmod_model_pictures_make(context) && wsmod_simple_shapes_make(context);
}

static const WSModSquareReader READER = {
        .start = start, .read = read_square, .drop = drop_square, .put = put_square,
        .clear = clear_square, .read_more = read_textures,
    };

/// Of all squares.
bool wsmod_stand_ins_read() {
    return wsmod_picture_file_known() && wsmod_map_squares_read_for(&READER);
}

/// Puts a kind that was read on the graphics card.
///
/// @param number  Its number.
/// @param kind    It.
/// @return False if there is nothing to draw of it.
static bool finish(const size_t number, const WSModModelKind* kind) {
    if (number < FIRST[FORM_LARGE]) {
        return wsmod_model_pictures_draw(number, 1, kind);
    }
    if (number < FIRST[FORM_SMALL]) {
        const size_t parts = WSMOD_FINE_ACROSS * WSMOD_FINE_ACROSS;
        const size_t first = WSMOD_PICTURE_KINDS + (number - FIRST[FORM_LARGE]) * parts;
        return wsmod_model_pictures_draw(first, WSMOD_FINE_ACROSS, kind);
    }
    if (number < FIRST[FORM_SIMPLE]) {
        return wsmod_model_pictures_draw(WSMOD_PICTURES + number - FIRST[FORM_SMALL], 1, kind);
    }
    if (kind->simple && number < FIRST[FORM_FINE]) {
        wsmod_simple_shapes_put(number - FIRST[FORM_SIMPLE], kind->simple, 1);
    }
    else if (kind->simple && number < FIRST[FORM_FINEST]) {
        const size_t first = WSMOD_SIMPLE_KINDS + (number - FIRST[FORM_FINE]) * WSMOD_FINE_PARTS;
        wsmod_simple_shapes_put(first, kind->simple, WSMOD_FINE_PARTS);
    }
    else if (kind->simple) {
        const size_t first = WSMOD_FIRST_FINEST_SHAPE + (number - FIRST[FORM_FINEST]) * WSMOD_FINEST_PARTS;
        wsmod_simple_shapes_put(first, kind->simple, WSMOD_FINEST_PARTS);
    }
    return kind->simple != nullptr;
}

/// One kind of picture a frame, as it takes eight of them, and all the simple shapes.
void wsmod_stand_ins_frame() {
    WSModModelKind* taken[WSMOD_ALL_KINDS] = {};
    bool any_picture = false;
    AcquireSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < WSMOD_ALL_KINDS; i++) {
        if (g_outdated[i]) {
            g_outdated[i] = false;
            g_ready[i] = false;
        }
        const bool is_picture = i < WSMOD_SOLID_KINDS;
        if (g_fresh[i] && !(is_picture && any_picture)) {
            any_picture = any_picture || is_picture;
            taken[i] = g_fresh[i];
            g_fresh[i] = nullptr;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
    for (size_t i = 0; i < WSMOD_ALL_KINDS; i++) {
        if (taken[i]) {
            g_ready[i] = finish(i, taken[i]);
            give_up(taken[i]);
        }
    }
}

/// By their count.
bool wsmod_stand_ins_loading() {
    return g_unfinished > 0;
}

/// From all squares, block by block.
void wsmod_stand_ins_choose(WSModStandInView* view, WSModStandInsDrawn* drawn) {
    view->ready = g_ready;
    drawn->picture_count = 0;
    drawn->simple_count = 0;
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        const Square* square = g_squares[i];
        for (size_t k = 0; square && k < sizeof square->blocks / sizeof square->blocks[0]; k++) {
            const WSModStandInBlock* block = &square->blocks[k];
            if (wsmod_stand_in_block_shows(view, block)) {
                wsmod_choose_stand_ins(view, &square->objects[block->first], block->count, drawn);
            }
        }
    }
}
