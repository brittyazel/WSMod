// test_kinds.c - host test of `lod`'s `kinds`, with as many threads as in the game
//
// One thread is the one that reads the map's squares: it takes objects of many more models than there is room for, and
// lets them go again. Two help, and the main one is the one that renders. While they are at it an object that was
// handed over has what was made of its own model or nothing yet, and in the end each has it. The models and textures
// are made up here.
//
// Built with ThreadSanitizer, on what tests/support/windows has of Windows. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/lod/kept_textures.h"
#include "graphics/lod/kinds.h"
#include "graphics/lod/model_pictures.h"
#include "graphics/lod/models_ahead.h"
#include "graphics/lod/simple_shapes.h"
#include "platform/clock.h"
#include "platform/game/game_file.h"
#include "platform/game/map_squares.h"
#include "platform/game/picture_file.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <threads.h>
#include <time.h>

/// How many models there are: more trees than small pictures, more rocks than simple shapes.
#define TREES (WSMOD_SMALL_KINDS + 60)
#define ROCKS (WSMOD_SIMPLE_KINDS + 60)
#define MODELS (TREES + ROCKS)
/// How many objects there are at once: of nearly every model one, so that a number that gets free is taken at once. And
/// how often one goes and another comes.
#define OBJECTS 2600
#define CHANGES 12000
#define HELPERS 2
/// A model reaches a little higher than another by its number: so what was made of it can be told.
static constexpr float STEP_M = 1.0f / 1024.0f;
/// Many models share a texture.
#define TEXTURES 24

static const WSModObjectType TREE = {};
static const WSModObjectType ROCK = {.solid = true};

/// An object: its model, and its kind.
typedef struct {
    uint32_t model;
    uint32_t kind; ///< WSMOD_NO_KIND: there is none.
} Object;

static Object g_objects[OBJECTS]; ///< Only the thread that reads uses it, and the main one once that is done.
/// An object that the thread that reads has handed over, as it does a square: it stays until the main one was at it.
static Object g_handed;
static atomic_bool g_is_handed;
static atomic_size_t g_looked_at; ///< How many of those there were.
static atomic_bool g_done; ///< No object changes any more.
static atomic_bool g_over; ///< The helpers are to end.
static uint32_t g_pictures[WSMOD_PICTURES + WSMOD_SMALL_KINDS]; ///< Which model's each is, by the main thread.
static uint32_t g_shapes[WSMOD_SIMPLE_SHAPES];
static bool g_comes_now; ///< While the next shape is put on the graphics card, another kind comes and is made.
static Object g_came; ///< It.
static atomic_size_t g_open; ///< How many files are.
static atomic_size_t g_models_read; ///< How many models were.
static atomic_size_t g_wrong; ///< How many textures were not the right one's.

/// Lets the other threads go on for a tenth of a millisecond.
static void rest() {
    const struct timespec time = {.tv_nsec = 100000};
    (void)thrd_sleep(&time, nullptr);
}

/// Which model it is by how high it reaches.
static uint32_t model_of(const float high) {
    return (uint32_t)((high - 1.0f) / STEP_M + 0.5f);
}

/// Writes into a file.
static void put(uint8_t* file, const size_t at, const void* data, const size_t size) {
    memcpy(file + at, data, size);
}

/// Writes a list's count and place.
static void put_list(uint8_t* file, const size_t at, const uint64_t count, const uint64_t place) {
    const uint64_t list[2] = {count, place};
    put(file, at, list, sizeof list);
}

/// Makes a model's file: a pyramid, as high as its number says, of one texture.
/// With holes in its texture if that is said.
static WSModGameFile make_model(const uint32_t model, const uint32_t holes) {
    constexpr size_t head = 0x630;
    constexpr size_t geometry = head + 0x400;
    constexpr size_t base = geometry + 0xd0;
    constexpr size_t size = base + 0x200;
    uint8_t* file = calloc(1, size);
    put(file, 0, "LDOM", 4);
    put_list(file, 0x1c0, 1, 0);
    put_list(file, head + 0x10, 3, 0);
    const uint16_t texture[3] = {'t', (uint16_t)('a' + model % TEXTURES)};
    put(file, head + 0x20, texture, sizeof texture);
    put_list(file, 0x1f0, 1, 0x100);
    put_list(file, head + 0x100 + 0x20, 1, 0);
    put(file, head + 0x130 + 8, &holes, sizeof holes); // its only layer's record
    put_list(file, 0x250, 1, 0x400);
    const uint32_t points = 4;
    const uint16_t stride = 20;
    const uint8_t kinds[11] = {1, 0, 0, 0, 0, 0, 0, 0, 5};
    const uint8_t places[11] = {0, 0, 0, 0, 0, 0, 0, 0, 12};
    put(file, geometry + 0x18, &points, sizeof points);
    put(file, geometry + 0x1c, &stride, sizeof stride);
    put(file, geometry + 0x20, kinds, sizeof kinds);
    put(file, geometry + 0x2b, places, sizeof places);
    const float at[4][3] = {{-1, 0, -1}, {1, 0, -1}, {0, 0, 1}, {0, 1.0f + (float)model * STEP_M, 0}};
    for (size_t i = 0; i < 4; i++) {
        put(file, base + i * stride, at[i], sizeof at[i]);
    }
    static const uint16_t indices[12] = {0, 1, 2, 0, 3, 1, 1, 3, 2, 2, 3, 0};
    const uint32_t count = 12;
    const uint8_t index_bytes = 2;
    const uint64_t indices_at = 0x80;
    put(file, geometry + 0x68, &count, sizeof count);
    put(file, geometry + 0x6c, &index_bytes, sizeof index_bytes);
    put(file, geometry + 0x78, &indices_at, sizeof indices_at);
    put(file, base + indices_at, indices, sizeof indices);
    put_list(file, geometry + 0x80, 1, 0xa0);
    const uint32_t part[4] = {0, 0, count, points};
    put(file, base + 0xa0, part, sizeof part);
    const WSModGameFile made = {.bytes = file, .size = size, .buffer = file};
    return made;
}

/// A model by its number, or a texture: its file is its letter.
WSModGameFile wsmod_game_file_open(const uint16_t* name) {
    atomic_fetch_add(&g_open, 1);
    if (name[0] == 't') {
        uint8_t* letter = malloc(1);
        letter[0] = (uint8_t)name[1];
        const WSModGameFile made = {.bytes = letter, .size = 1, .buffer = letter};
        return made;
    }
    atomic_fetch_add(&g_models_read, 1);
    uint32_t model = 0;
    for (size_t i = 1; name[i] != 0; i++) {
        model = model * 10 + (uint32_t)(name[i] - '0');
    }
    return make_model(model, name[0] == 'h');
}

void wsmod_game_file_close(const WSModGameFile* file) {
    atomic_fetch_sub(&g_open, 1);
    free(file->buffer);
}

/// The letter of a texture that cannot be read.
#define UNREADABLE '!'

/// Fills it with its letter, slowly enough for others to come meanwhile.
bool wsmod_picture_file_read(const WSModGameFile* file, const uint32_t side, uint8_t* pixels) {
    const uint8_t* letter = file->bytes;
    rest();
    if (letter[0] == UNREADABLE) {
        return false;
    }
    memset(pixels, letter[0], (size_t)side * side * 4);
    return true;
}

/// Notes whose pictures they are.
bool wsmod_model_pictures_draw(const size_t first, const size_t across, const WSModModelKind* kind) {
    const uint32_t model = model_of(kind->shape.high);
    const uint8_t letter = (uint8_t)('a' + model % TEXTURES);
    const uint8_t* texture = kind->textures[0][0];
    const size_t last = (size_t)WSMOD_MODEL_TEXTURE_SIDE * WSMOD_MODEL_TEXTURE_SIDE * 4 - 1;
    if (!texture || texture[0] != letter || texture[last] != letter) {
        atomic_fetch_add(&g_wrong, 1);
    }
    rest(); // the graphics card takes its time: its number can go to another meanwhile
    for (size_t i = 0; i < across * across; i++) {
        g_pictures[first + i] = model;
    }
    return true;
}

static void take(Object* object, uint32_t model);

/// Whether a kind has a small picture.
static bool has_small_picture(const uint32_t kind) {
    return wsmod_form_of_kind(kind) == WSMOD_FORM_SMALL;
}

/// The same of simple shapes.
void wsmod_simple_shapes_put(const size_t first, const WSModSimpleShape* shapes, const size_t count) {
    if (g_comes_now) {
        g_comes_now = false;
        take(&g_came, TREES + 1);
        while (wsmod_kinds_go_on()) {}
    }
    float high = 0.0f;
    for (size_t i = 0; i < WSMOD_SIMPLE_TRIANGLES * 3; i++) {
        high = shapes->corners[i].place[1] > high ? shapes->corners[i].place[1] : high;
    }
    for (size_t i = 0; i < count; i++) {
        g_shapes[first + i] = model_of(high);
    }
}

/// The helpers do not wait for it here: they look for something to do every now and then.
void wsmod_map_squares_more() {}

int64_t wsmod_clock_ticks() {
    struct timespec now;
    (void)timespec_get(&now, TIME_UTC);
    return now.tv_sec * 1000000000LL + now.tv_nsec;
}

double wsmod_clock_ms(const int64_t ticks) {
    return (double)ticks / 1e6;
}

/// Makes a model's name.
static void make_name(const uint32_t model, uint16_t name[8]) {
    uint32_t left = model;
    memset(name, 0, 8 * sizeof *name);
    name[0] = 'm';
    for (size_t i = 4; i > 0; i--) {
        name[i] = (uint16_t)('0' + left % 10);
        left /= 10;
    }
}

/// Takes an object of a model.
static void take(Object* object, const uint32_t model) {
    uint16_t name[8];
    make_name(model, name);
    const WSModModelPlace place = {.scale = 1.0f, .type = model < TREES ? &TREE : &ROCK};
    WSModModelReach reach = {};
    object->model = model;
    object->kind = wsmod_kind_for(name, &place, &reach);
    CHECK(object->kind == WSMOD_NO_KIND || model_of(reach.high) == model);
}

/// Lets it go.
static void leave(const Object* object) {
    if (object->kind != WSMOD_NO_KIND) {
        wsmod_kind_leave(object->kind);
    }
}

/// Takes every number there is for small pictures. Then the last one goes from model to model, while a helper is still
/// at the one before, or the main thread is.
static void pass_number_on() {
    for (uint32_t i = 0; i < WSMOD_SMALL_KINDS; i++) {
        take(&g_objects[i], i);
        CHECK(g_objects[i].kind != WSMOD_NO_KIND);
    }
    Object* last = &g_objects[WSMOD_SMALL_KINDS - 1];
    for (uint32_t i = 0; i < 1200; i++) {
        const uint32_t kind = last->kind;
        leave(last);
        take(last, WSMOD_SMALL_KINDS + i % (TREES - WSMOD_SMALL_KINDS));
        CHECK(last->kind == kind);
        for (uint32_t k = 0; k < i % 11; k++) {
            // from none to longer than it takes to be drawn
            rest();
        }
        if (i % 5 == 4) {
            g_handed = *last;
            atomic_store(&g_is_handed, true);
            while (atomic_load(&g_is_handed)) {
                rest();
            }
        }
    }
    for (uint32_t i = 0; i < WSMOD_SMALL_KINDS; i++) {
        leave(&g_objects[i]);
    }
}

/// The thread that reads the squares.
static void* read_objects([[maybe_unused]] void* unused) {
    uint32_t chance = 1;
    const Object* handed = nullptr;
    pass_number_on();
    // as squares do it: the models of some objects are read together first, of the last more than there is room for
    for (uint32_t first = 0; first < OBJECTS;) {
        const uint32_t end = first < 1200 ? first + 60 : OBJECTS;
        for (uint32_t i = first; i < end; i++) {
            uint16_t name[8];
            const uint32_t model = i * 7 % MODELS;
            const WSModModelPlace place = {.scale = 1.0f, .type = model < TREES ? &TREE : &ROCK};
            make_name(model, name);
            wsmod_kind_announce(name, &place);
        }
        const size_t read = atomic_load(&g_models_read);
        wsmod_models_read_wanted();
        CHECK(first > 0 || atomic_load(&g_models_read) - read <= 60);
        for (uint32_t i = first; i < end; i++) {
            take(&g_objects[i], i * 7 % MODELS);
        }
        CHECK(first > 0 || atomic_load(&g_models_read) - read <= 60); // none was read again
        wsmod_models_forget();
        first = end;
    }
    for (uint32_t i = 0; i < CHANGES; i++) {
        chance = chance * 1103515245u + 12345u;
        Object* object = &g_objects[(chance >> 8) % OBJECTS];
        if (object == handed && atomic_load(&g_is_handed)) {
            continue;
        }
        leave(object);
        take(object, (chance >> 4) % MODELS);
        if (!atomic_load(&g_is_handed)) {
            handed = object;
            g_handed = *object;
            atomic_store(&g_is_handed, true);
        }
    }
    atomic_store(&g_done, true);
    return nullptr;
}

/// A helper.
static void* help([[maybe_unused]] void* unused) {
    while (!atomic_load(&g_over)) {
        if (!wsmod_kinds_go_on()) {
            rest();
        }
    }
    return nullptr;
}

/// Looks what an object has.
///
/// @param object  It.
/// @return True if it is what was made of its own model.
static bool has_its_own(const Object* object) {
    const uint32_t slot = wsmod_first_slot(object->kind);
    const bool solid = WSMOD_FORM_ROOMS[wsmod_form_of_kind(object->kind)].solid;
    return solid == (object->model >= TREES) && (solid ? g_shapes[slot] : g_pictures[slot]) == object->model;
}

/// Draws a frame, and looks at the object that was handed over before it: until there is something to see of it, which
/// is still to come so long.
static void draw_frame() {
    const bool is_handed = atomic_load(&g_is_handed);
    wsmod_kinds_frame(1.0f);
    if (!is_handed) {
        return;
    }
    if (g_handed.kind != WSMOD_NO_KIND && !wsmod_kinds_ready()[g_handed.kind]) {
        CHECK(wsmod_kinds_loading());
        return;
    }
    CHECK(g_handed.kind == WSMOD_NO_KIND || has_its_own(&g_handed));
    atomic_fetch_add(&g_looked_at, 1);
    atomic_store(&g_is_handed, false);
}

/// A kind that comes while a frame is being drawn, and is made before that ends, is finished too.
static void test_comes_while_drawn() {
    Object first;
    take(&first, TREES);
    while (wsmod_kinds_go_on()) {}
    const struct timespec time = {.tv_nsec = 200000000}; // a frame that took long has time for more than one
    (void)thrd_sleep(&time, nullptr);
    g_comes_now = true;
    wsmod_kinds_frame(1.0f);
    CHECK(!g_comes_now && g_came.kind > first.kind && g_came.kind != WSMOD_NO_KIND);
    for (size_t i = 0; i < 3; i++) {
        wsmod_kinds_frame(1.0f);
    }
    CHECK(!wsmod_kinds_loading() && wsmod_kinds_ready()[first.kind] && wsmod_kinds_ready()[g_came.kind]);
    leave(&first);
    leave(&g_came);
}

/// Once no object is left there is room for as many new models as there are numbers.
static void test_room_again() {
    for (size_t i = 0; i < OBJECTS; i++) {
        leave(&g_objects[i]);
    }
    for (uint32_t i = 0; i < WSMOD_SMALL_KINDS; i++) {
        take(&g_objects[i], (i * 5 + 3) % TREES);
        CHECK(g_objects[i].kind != WSMOD_NO_KIND);
    }
}

/// An object that is not high enough for its type where stand-ins take over has no kind, by its model's size times its
/// own. A meter is one pixel high until the last lines.
static void test_too_small() {
    static const WSModObjectType sign = {.solid = true, .least_pixels = 24.0f};
    WSModModelReach reach;
    WSModModelPlace place = {.scale = 5.0f, .type = &sign}; // this model's radius is 1.7 m
    CHECK(wsmod_kind_for(u"m1000", &place, &reach) == WSMOD_NO_KIND);
    const size_t read = atomic_load(&g_models_read);
    CHECK(wsmod_kind_for(u"m1000", &place, &reach) == WSMOD_NO_KIND && atomic_load(&g_models_read) == read);
    place.scale = 10.0f;
    const uint32_t kind = wsmod_kind_for(u"m1000", &place, &reach);
    CHECK(kind != WSMOD_NO_KIND);
    wsmod_kind_leave(kind);
    // of two objects one is large enough: a helper reads it once for both
    place.scale = 4.0f;
    wsmod_kind_announce(u"m3001", &place);
    place.scale = 10.0f;
    wsmod_kind_announce(u"m3001", &place);
    const size_t before = atomic_load(&g_models_read);
    CHECK(wsmod_kinds_go_on() && atomic_load(&g_models_read) == before + 1);
    wsmod_models_read_wanted();
    const uint32_t large = wsmod_kind_for(u"m3001", &place, &reach);
    CHECK(large != WSMOD_NO_KIND);
    place.scale = 4.0f;
    CHECK(wsmod_kind_for(u"m3001", &place, &reach) == WSMOD_NO_KIND && atomic_load(&g_models_read) == before + 1);
    wsmod_kind_leave(large);
    wsmod_models_forget();
    wsmod_kinds_frame(2.0f); // stand-ins begin at half the distance now
    const uint32_t nearer = wsmod_kind_for(u"m3001", &place, &reach);
    CHECK(nearer != WSMOD_NO_KIND);
    wsmod_kind_leave(nearer);
    wsmod_kinds_frame(1.0f);
}

/// A model that cannot be as coarse as the only form there is room for has no stand-in, and is not read for each of its
/// objects.
static void test_no_room() {
    static const WSModObjectType fine = {.solid = true, .detailed = true};
    const WSModModelPlace place = {.scale = 1.0f, .type = &fine};
    WSModModelReach reach;
    uint16_t name[8];
    for (uint32_t i = 0; i < WSMOD_FINE_KINDS; i++) {
        make_name(7000 + i, name);
        g_objects[i].kind = wsmod_kind_for(name, &place, &reach);
        CHECK(wsmod_form_of_kind(g_objects[i].kind) == WSMOD_FORM_FINE);
    }
    const size_t before = atomic_load(&g_models_read);
    for (uint32_t i = 0; i < 5; i++) {
        CHECK(wsmod_kind_for(u"m9000", &place, &reach) == WSMOD_NO_KIND);
    }
    CHECK(atomic_load(&g_models_read) == before + 1);
    for (uint32_t i = 0; i < WSMOD_FINE_KINDS; i++) {
        leave(&g_objects[i]);
    }
}

/// What cannot be made simple gets pictures if its type has them: a model with holes, here.
static void test_no_pictures() {
    static const WSModObjectType with = {.solid = true};
    static const WSModObjectType without = {.solid = true, .no_pictures = true};
    WSModModelReach reach;
    WSModModelPlace place = {.scale = 1.0f, .type = &with};
    const uint32_t kind = wsmod_kind_for(u"h9100", &place, &reach);
    CHECK(kind != WSMOD_NO_KIND && has_small_picture(kind));
    wsmod_kind_leave(kind);
    place.type = &without;
    CHECK(wsmod_kind_for(u"h9101", &place, &reach) == WSMOD_NO_KIND);
    const uint32_t whole = wsmod_kind_for(u"m9102", &place, &reach);
    CHECK(whole != WSMOD_NO_KIND && !has_small_picture(whole));
    wsmod_kind_leave(whole);
}

/// Once nothing can be drawn any more nothing is made.
static void test_stop() {
    Object late;
    take(&late, 9500);
    wsmod_kinds_stop();
    CHECK(!wsmod_kinds_go_on());
    leave(&late);
}

/// Makes a rock whose layer glows, and looks whether its simple shape does.
///
/// @param from    What says how much glows.
/// @param own     The letter of its texture.
/// @param second  That of the texture that says it, if another does.
/// @return True if any of it glows.
static bool glows(const WSModGlowFrom from, const char own, const char second) {
    uint16_t name[8];
    make_name(TREES + 2, name);
    WSModModelKind* kind = wsmod_model_kind_read(name, 0);
    CHECK(kind);
    WSModModelLayer* layer = &kind->shape.parts[0].layers[0];
    layer->file[1] = (uint16_t)own;
    layer->glow_from = from;
    layer->glow = 1.0f;
    layer->glow_file[0] = 't';
    layer->glow_file[1] = (uint16_t)second;
    layer->glow_file[2] = 0;
    for (size_t i = 0; i < 3; i++) {
        layer->glow_color[i] = 1.0f;
    }
    CHECK(wsmod_model_kind_make(kind, WSMOD_FORM_SIMPLE));
    bool any = false;
    for (size_t i = 0; i < WSMOD_SIMPLE_TRIANGLES * 3; i++) {
        any = any || kind->simple->corners[i].glow != 0.0f;
    }
    wsmod_model_kind_free(kind);
    return any;
}

/// What a texture would say of the glow is not known if it cannot be read: then nothing glows, whoever read it first.
static void test_unread_glow() {
    CHECK(glows(WSMOD_GLOW_ALPHA, 'a', 'b') && glows(WSMOD_GLOW_NOT_ALPHA, 'a', 'b'));
    CHECK(glows(WSMOD_GLOW_BLUE, 'a', 'b') && glows(WSMOD_GLOW_NOT_RED, 'a', 'b'));
    CHECK(!glows(WSMOD_GLOW_ALPHA, UNREADABLE, 'b') && !glows(WSMOD_GLOW_NOT_ALPHA, UNREADABLE, 'b'));
    CHECK(!glows(WSMOD_GLOW_BLUE, 'a', UNREADABLE) && !glows(WSMOD_GLOW_NOT_RED, 'a', UNREADABLE));
    CHECK(glows(WSMOD_GLOW_EVEN, UNREADABLE, 'b')); // this one no texture says
    wsmod_kept_textures_forget();
}

/// More models than can be read ahead: the others are read when they are asked for.
static void test_many_new() {
    const WSModModelPlace place = {.scale = 1.0f, .type = &ROCK};
    constexpr uint32_t many = 400;
    const size_t before = atomic_load(&g_models_read);
    uint16_t name[8];
    for (uint32_t i = 0; i < many; i++) {
        make_name(5000 + i, name);
        wsmod_kind_announce(name, &place);
    }
    wsmod_models_read_wanted();
    const size_t ahead = atomic_load(&g_models_read) - before;
    CHECK(ahead > 100 && ahead < many);
    for (uint32_t i = 0; i < many; i++) {
        take(&g_objects[i], 5000 + i);
        CHECK(g_objects[i].kind != WSMOD_NO_KIND);
    }
    CHECK(atomic_load(&g_models_read) - before == many);
    wsmod_models_forget();
}

/// Runs the threads until all is there, then looks what each object has.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_comes_while_drawn();
    pthread_t reader;
    pthread_t helpers[HELPERS];
    CHECK(pthread_create(&reader, nullptr, read_objects, nullptr) == 0);
    for (size_t i = 0; i < HELPERS; i++) {
        CHECK(pthread_create(&helpers[i], nullptr, help, nullptr) == 0);
    }
    const int64_t begun = wsmod_clock_ticks();
    bool in_time = true;
    while (in_time && (!atomic_load(&g_done) || wsmod_kinds_loading())) {
        draw_frame();
        rest();
        in_time = wsmod_clock_ms(wsmod_clock_ticks() - begun) < 60000.0;
    }
    CHECK(in_time); // else something is never finished
    CHECK(pthread_join(reader, nullptr) == 0);
    atomic_store(&g_over, true);
    for (size_t i = 0; i < HELPERS; i++) {
        CHECK(pthread_join(helpers[i], nullptr) == 0);
    }
    const bool* ready = wsmod_kinds_ready();
    size_t there = 0;
    for (size_t i = 0; i < OBJECTS; i++) {
        if (g_objects[i].kind != WSMOD_NO_KIND) {
            CHECK(ready[g_objects[i].kind] && has_its_own(&g_objects[i]));
            there++;
        }
    }
    CHECK(there > OBJECTS / 2 && atomic_load(&g_looked_at) > 240);
    CHECK(atomic_load(&g_wrong) == 0 && atomic_load(&g_open) == 0);
    wsmod_kinds_rest();
    test_room_again();
    for (size_t i = 0; i < WSMOD_SMALL_KINDS; i++) {
        leave(&g_objects[i]);
    }
    test_too_small();
    test_many_new();
    for (size_t i = 0; i < 400; i++) {
        leave(&g_objects[i]);
    }
    test_no_room();
    test_no_pictures();
    test_unread_glow();
    test_stop();
    return check_report();
}
