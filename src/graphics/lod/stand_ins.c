// stand_ins.c - see stand_ins.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "stand_ins.h"

#include "kinds.h"
#include "model_pictures.h"
#include "models_ahead.h"
#include "placed_models.h"
#include "simple_shapes.h"

#include "../../platform/d3d11/video_memory.h"
#include "../../platform/game/map_squares.h"
#include "../../platform/game/picture_file.h"
#include "../../platform/log.h"

#include <stdlib.h>

/// The least memory of its own that a graphics card needs, in bytes: between a card sold with 4 GB and one with 6. In
/// Thayd at 3440x1440 the game takes 4.0 GB with all of WSMod on, the 350 MB of the stand-ins among them.
static constexpr uint64_t LEAST_VIDEO_MEMORY = 5ull << 30;

/// The stand-ins of a square.
typedef struct {
    size_t count;
    size_t room;
    WSModStandIn* objects; ///< In the order of their blocks.
    WSModStandInBlock blocks[WSMOD_BLOCKS_ACROSS * WSMOD_BLOCKS_ACROSS];
} Square;

// only the thread that renders uses these
static Square* g_squares[WSMOD_SQUARES];
/// Made anew: each is to go in place of the other once all its kinds are on the graphics card.
static Square* g_next[WSMOD_SQUARES];

/// Has room in a square for one more object.
///
/// @param square  The square.
/// @return False if there is no memory for it.
static bool make_room(Square* square) {
    if (square->count < square->room) {
        return true;
    }
    const size_t room = square->room > 0 ? square->room * 2 : 64;
    WSModStandIn* more = realloc(square->objects, room * sizeof *more);
    if (!more) {
        return false;
    }
    square->objects = more;
    square->room = room;
    return true;
}

/// Adds an object to a square's.
///
/// @param context  The Square.
/// @param file     Its model's file.
/// @param place    Where it stands.
static void add_object(void* context, const uint16_t* file, const WSModModelPlace* place) {
    Square* square = context;
    WSModModelReach reach;
    if (!make_room(square)) {
        return;
    }
    const uint32_t kind = wsmod_kind_for(file, place, &reach);
    if (kind != WSMOD_NO_KIND) {
        square->objects[square->count] = wsmod_stand_in_at(place, &reach, kind);
        square->count++;
    }
}

/// Announces an object's model.
///
/// @param context  Not used.
/// @param file     The model's file.
/// @param place    Where it stands.
static void announce_object([[maybe_unused]] void* context, const uint16_t* file, const WSModModelPlace* place) {
    wsmod_kind_announce(file, place);
}

/// Reads what stands on a square: the models first, as others help with those (see WSModSquareReader).
///
/// @param file    The square's file.
/// @param size    Its size in bytes.
/// @param number  Which it is.
/// @return A Square, or nullptr if nothing on it has a stand-in.
static void* read_square(const void* file, const size_t size, const WSModSquare number) {
    Square* square = calloc(1, sizeof *square);
    if (square) {
        wsmod_placed_models_read(file, size, number, announce_object, nullptr);
        wsmod_models_read_wanted();
        wsmod_placed_models_read(file, size, number, add_object, square);
        wsmod_models_forget();
    }
    if (square && square->count == 0) {
        free(square->objects);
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
        wsmod_kind_leave(square->objects[i].kind);
    }
    free(square->objects);
    free(square);
}

/// Takes the stand-ins of a place away.
///
/// @param place  The place.
static void clear_square(const size_t place) {
    Square** const both[] = {&g_squares[place], &g_next[place]};
    for (size_t i = 0; i < sizeof both / sizeof both[0]; i++) {
        if (*both[i]) {
            drop_square(*both[i]);
            *both[i] = nullptr;
        }
    }
}

/// Has a square's stand-ins drawn from now on, or once they can be if it has others.
///
/// @param place   Its place.
/// @param number  Which it is.
/// @param made    The Square.
static void put_square(const size_t place, [[maybe_unused]] const WSModSquare number, void* made) {
    if (!g_squares[place]) {
        g_squares[place] = made;
        return;
    }
    if (g_next[place]) {
        drop_square(g_next[place]);
    }
    g_next[place] = made;
}

/// Puts those that were made anew in place of the others, if they can be drawn.
static void take_next() {
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        Square* next = g_next[i];
        if (next && wsmod_kinds_finished(next->objects, next->count)) {
            drop_square(g_squares[i]);
            g_squares[i] = next;
            g_next[i] = nullptr;
        }
    }
}

/// Whether the graphics card has the memory for the stand-ins; logged. If it cannot be told, it has.
///
/// @param context  The game's immediate context.
/// @return True if so.
static bool has_room(ID3D11DeviceContext* context) {
    constexpr double a_gb = 1024.0 * 1024.0 * 1024.0;
    const uint64_t memory = wsmod_d3d11_video_memory(context);
    const bool room = memory == 0 || memory >= LEAST_VIDEO_MEMORY;
    wsmod_log("lod: the graphics card has %.1f GB of memory of its own%s", (double)memory / a_gb,
              memory == 0 ? " (it does not say)" : room ? "" : ", too little for stand-ins: there are none");
    return room;
}

/// Makes what the stand-ins are kept in, if there is room for it.
///
/// @param context  The game's immediate context.
/// @return False if there is none, or it cannot be made (logged): then nothing is read for them either.
static bool start(ID3D11DeviceContext* context) {
    if (!has_room(context)) {
        return false;
    }
    return wsmod_model_pictures_make(context) && wsmod_simple_shapes_make(context);
}

static const WSModSquareReader READER = {
        .start = start, .read = read_square, .drop = drop_square, .put = put_square,
        .clear = clear_square, .read_more = wsmod_kinds_go_on, .rest = wsmod_kinds_rest,
    };

/// Of all squares.
bool wsmod_stand_ins_read() {
    return wsmod_picture_file_known() && wsmod_map_squares_read_for(&READER);
}

/// By reading the squares again.
void wsmod_stand_ins_make_anew() {
    wsmod_map_squares_read_again(&READER);
}

/// From all squares, block by block.
void wsmod_stand_ins_choose(WSModStandInView* view, WSModStandInsDrawn* drawn) {
    take_next();
    view->ready = wsmod_kinds_ready();
    drawn->picture_count = 0;
    drawn->simple_count = 0;
    drawn->fading_pictures = 0;
    drawn->fading_simple = 0;
    drawn->left_out = 0;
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
