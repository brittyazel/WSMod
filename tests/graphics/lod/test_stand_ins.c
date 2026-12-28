// test_stand_ins.c - host unit tests of `lod`'s `stand_ins`
//
// Which modules it calls, in what order, and that each object that got a kind lets it go once: a square's objects are
// made up here, and so are the modules around it. The choice itself is stand_in's own.
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer, on what tests/support/windows has of Windows' names. Run:
// meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lod/kinds.h"
#include "graphics/lod/model_pictures.h"
#include "graphics/lod/models_ahead.h"
#include "graphics/lod/simple_shapes.h"
#include "graphics/lod/stand_ins.h"
#include "platform/d3d11/video_memory.h"
#include "platform/game/map_squares.h"
#include "platform/game/picture_file.h"
#include "platform/log.h"

#include <string.h>

static const WSModViewpoints VIEWS = {}; ///< Nobody moves.
static const WSModSquare NOWHERE = {}; ///< Which square it is does not matter.

/// How many objects a square's file has: the file is their number. More than there is room for at first.
#define MANY 150
/// One of so many has no stand-in.
#define NONE_OF 5

static const WSModSquareReader* g_reader; ///< What stand_ins gave.
static bool g_ready[WSMOD_ALL_KINDS];
static int g_users[WSMOD_ALL_KINDS];
static int g_announced; ///< Since the last forget.
static bool g_read; ///< What was announced was read.
static int g_forgotten;
static int g_anew; ///< How often the squares were to be read again.
static bool g_known; ///< The game's code for pictures is.
static bool g_pictures; ///< Room for pictures can be made.
static uint64_t g_memory; ///< What the graphics card has.
static int g_asked; ///< How often room for pictures was asked for.

bool wsmod_map_squares_read_for(const WSModSquareReader* reader) {
    g_reader = reader;
    return true;
}

void wsmod_map_squares_read_again(const WSModSquareReader* reader) {
    CHECK(reader == g_reader);
    g_anew++;
}

/// Those that are ready are finished here, and of the others none.
bool wsmod_kinds_finished(const WSModStandIn* objects, const size_t count) {
    bool finished = true;
    for (size_t i = 0; i < count; i++) {
        finished = finished && g_ready[objects[i].kind];
    }
    return finished;
}

uint64_t wsmod_d3d11_video_memory([[maybe_unused]] ID3D11DeviceContext* context) {
    return g_memory;
}

void wsmod_log([[maybe_unused]] const char* format, ...) {
}

bool wsmod_picture_file_known() {
    return g_known;
}

bool wsmod_model_pictures_make([[maybe_unused]] ID3D11DeviceContext* context) {
    g_asked++;
    return g_pictures;
}

bool wsmod_simple_shapes_make([[maybe_unused]] ID3D11DeviceContext* context) {
    return true;
}

bool wsmod_kinds_go_on() {
    return false;
}

void wsmod_kinds_rest() {
}

const bool* wsmod_kinds_ready() {
    return g_ready;
}

/// So many objects, on a line to the east.
void wsmod_placed_models_read(const void* file, const size_t size, const WSModSquare square, WSModModelFound* found,
                              void* context) {
    int count;
    CHECK(size == sizeof count);
    memcpy(&count, file, sizeof count);
    for (int i = 0; i < count; i++) {
        const uint16_t name[2] = {(uint16_t)(i + 1)};
        const WSModModelPlace place = {
                .scale = 1.0f, .turn = {0.0f, 0.0f, 0.0f, 1.0f}, .tint = {1.0f, 1.0f, 1.0f},
                .at = {(float)square.column * WSMOD_SQUARE_M + 3.0f * (float)i, 0.0f, 10.0f},
            };
        found(context, name, &place);
    }
}

void wsmod_kind_announce([[maybe_unused]] const uint16_t* name, [[maybe_unused]] const WSModModelPlace* place) {
    CHECK(!g_read); // all of a square, before any is read
    g_announced++;
}

void wsmod_models_read_wanted() {
    g_read = true;
}

void wsmod_models_forget() {
    g_read = false;
    g_announced = 0;
    g_forgotten++;
}

/// Every name is a kind of its own, of simple shapes.
uint32_t wsmod_kind_for(const uint16_t* name, [[maybe_unused]] const WSModModelPlace* place, WSModModelReach* reach) {
    CHECK(g_read && g_announced > 0);
    const uint32_t number = name[0] - 1u;
    if (number % NONE_OF == 0) {
        return WSMOD_NO_KIND;
    }
    const WSModModelReach box = {
            .min = {-5.0f, 0.0f, -5.0f}, .max = {5.0f, 10.0f, 5.0f}, .low = 0.0f, .high = 10.0f, .wide = 7.0f,
        };
    *reach = box;
    const uint32_t kind = WSMOD_FORM_ROOMS[WSMOD_FORM_SIMPLE].first_kind + number;
    g_users[kind]++;
    return kind;
}

void wsmod_kind_leave(const uint32_t kind) {
    g_users[kind]--;
}

/// How many objects have kinds.
static int users() {
    int all = 0;
    for (size_t i = 0; i < WSMOD_ALL_KINDS; i++) {
        CHECK(g_users[i] >= 0);
        all += g_users[i];
    }
    return all;
}

/// The game draws nothing itself.
static float not_there([[maybe_unused]] const WSModBody* body) {
    return 0.0f;
}

/// And nothing hides anything.
static bool in_sight([[maybe_unused]] const uint8_t* scene, [[maybe_unused]] const float min[3],
                     [[maybe_unused]] const float max[3]) {
    return false;
}

/// Chooses what is drawn, with everything in the picture.
///
/// @return How many simple shapes.
static size_t choose() {
    static WSModStandInsDrawn drawn;
    WSModStandInView view = {
            .to_clip = {{1.0f}, {0.0f, 1.0f}, {0.0f}, {0.0f, 0.0f, 0.0f, 1e6f}}, .views = &VIEWS,
            .far_m = 2048.0f, .landmark_m = 2048.0f, .solid = not_there,
            .hidden = in_sight,
        };
    wsmod_view_sides(view.to_clip, &view.sides);
    drawn.left_out = 7; // the last frame's
    wsmod_stand_ins_choose(&view, &drawn);
    CHECK(drawn.picture_count == 0 && drawn.left_out == 0);
    return drawn.simple_count;
}

/// It reads only if the game's pictures can be, and starts only on a card with room for what is made.
static void test_start() {
    CHECK(!wsmod_stand_ins_read() && !g_reader);
    g_known = true;
    CHECK(wsmod_stand_ins_read() && g_reader);
    CHECK(!g_reader->start(nullptr));
    g_pictures = true;
    CHECK(g_reader->start(nullptr)); // how much the card has cannot be told
    g_asked = 0;
    g_memory = 4095ull << 20;
    CHECK(!g_reader->start(nullptr) && g_asked == 0); // a card with 4 GB: nothing is made
    g_memory = 5900ull << 20;
    CHECK(g_reader->start(nullptr) && g_asked == 1); // one with 6
}

/// Reads a square of so many objects.
static void* read(const int count, const int32_t column) {
    const WSModSquare square = {.column = column};
    return g_reader->read(&count, sizeof count, square);
}

/// A square's objects are drawn from when it is put in until it is taken out or another is put in its place.
static void test_squares() {
    const int each = MANY - MANY / NONE_OF;
    memset(g_ready, true, sizeof g_ready);
    CHECK(!read(1, 0) && !read(0, 0)); // nothing on it has a stand-in
    CHECK(users() == 0 && g_forgotten == 2);
    void* first = read(MANY, 0);
    CHECK(first && users() == each && choose() == 0);
    g_reader->clear(3); // there was none
    g_reader->put(3, NOWHERE, first);
    CHECK(choose() == (size_t)each);
    void* second = read(MANY, 1);
    CHECK(users() == 2 * each);
    g_reader->put(4, NOWHERE, second);
    CHECK(choose() == 2 * (size_t)each);
    g_ready[WSMOD_FORM_ROOMS[WSMOD_FORM_SIMPLE].first_kind + 1] = false; // not on the graphics card yet
    CHECK(choose() == 2 * (size_t)each - 2);
    g_ready[WSMOD_FORM_ROOMS[WSMOD_FORM_SIMPLE].first_kind + 1] = true;
    g_reader->drop(read(MANY, 5)); // nobody wants it any more
    CHECK(users() == 2 * each);
    g_reader->clear(3);
    g_reader->clear(4);
    CHECK(users() == 0 && choose() == 0);
}

/// A square that is made anew comes in place of the other only once all of it can be drawn.
static void test_anew() {
    const uint32_t late = WSMOD_FORM_ROOMS[WSMOD_FORM_SIMPLE].first_kind + 8;
    wsmod_stand_ins_make_anew();
    CHECK(g_anew == 1);
    g_reader->put(3, NOWHERE, read(6, 2));
    CHECK(users() == 4 && choose() == 4);
    g_ready[late] = false;
    g_reader->put(3, NOWHERE, read(11, 2));
    CHECK(users() == 4 + 8 && choose() == 4);
    g_reader->put(3, NOWHERE, read(10, 2)); // and once more before that
    CHECK(users() == 4 + 8 && choose() == 4);
    g_ready[late] = true;
    CHECK(choose() == 8 && users() == 8);
    g_ready[late] = false;
    g_reader->put(3, NOWHERE, read(MANY, 2));
    CHECK(choose() == 7);
    g_reader->clear(3); // the camera has gone on: both go
    CHECK(users() == 0 && choose() == 0);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_start();
    test_squares();
    test_anew();
    return check_report();
}
