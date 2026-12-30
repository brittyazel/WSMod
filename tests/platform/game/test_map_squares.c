// test_map_squares.c - host test of `game/map_squares`, on a map made up here
//
// Two readers get every square, each on a thread of its own and one after the other, while others open the files, and
// both have the same square put. The camera goes on and the map changes while they are at it. Then what is left for
// later never ends, and the threads at it are counted: a few help at any time, all of them only while a loading screen
// is up.
//
// Built with ThreadSanitizer, on what tests/support/windows has of Windows. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/game/closing.h"
#include "platform/game/game_file.h"
#include "platform/game/image.h"
#include "platform/game/map_squares.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <threads.h>
#include <time.h>

/// How many threads there are to be, and how many of them are at work at any time: two read, and two help.
#define THREADS 8
#define USUAL 4
#define READERS 2
/// How many files are to be open at most: those that are wanted. Besides, a thread may still be at one that is not any
/// more, and lets it go next: a reader when it has read it, and, once the squares change, any thread.
#define WANTED_OPEN 8

static atomic_ullong g_now_ms = 100000;
static atomic_bool g_any_work;
static atomic_int g_at_it; ///< How many threads are.

uint64_t GetTickCount64() {
    return atomic_load(&g_now_ms);
}

/// The time goes on by it, and really passes too, but less.
void Sleep(const DWORD ms) {
    atomic_fetch_add(&g_now_ms, ms);
    const struct timespec time = {.tv_nsec = 100000};
    (void)thrd_sleep(&time, nullptr);
}

static WSModClosing* g_closing; ///< What is told that the game closes.

bool wsmod_closing_tell(WSModClosing* closing) {
    CHECK(!g_closing);
    g_closing = closing;
    return true;
}

// the game's: a scene, which has a map, which has a class; and where the scene is seen from
static uint8_t g_scene[0x400];
static uint8_t g_map[0x500];
static const char CLASS;

void* wsmod_game_image_rva_to_ptr([[maybe_unused]] uint32_t rva, [[maybe_unused]] size_t size) {
    return (void*)&CLASS;
}

static atomic_int g_open; ///< How many files are.
static atomic_int g_most_open;
static atomic_int g_opened; ///< How many were.
static atomic_bool g_held; ///< Those that are being opened are not until this is over.
static atomic_int g_holding; ///< How many are.

/// Works a number out of a file's name.
static uint32_t number_of(const uint16_t* name) {
    uint32_t number = 0;
    for (size_t i = 0; name[i] != 0; i++) {
        number = number * 31 + name[i];
    }
    return number;
}

/// A file has the number of its name; one of seven is not there.
WSModGameFile wsmod_game_file_open(const uint16_t* name) {
    const uint32_t number = number_of(name);
    const WSModGameFile none = {};
    if (number % 7 == 0) {
        return none;
    }
    const int open = atomic_fetch_add(&g_open, 1) + 1;
    int most = atomic_load(&g_most_open);
    while (open > most && !atomic_compare_exchange_weak(&g_most_open, &most, open)) {}
    atomic_fetch_add(&g_opened, 1);
    const struct timespec time = {.tv_nsec = 300000};
    atomic_fetch_add(&g_holding, 1);
    do {
        (void)thrd_sleep(&time, nullptr);
    }
    while (atomic_load(&g_held));
    atomic_fetch_sub(&g_holding, 1);
    uint32_t* bytes = malloc(sizeof *bytes);
    *bytes = number;
    const WSModGameFile file = {.bytes = bytes, .size = sizeof *bytes, .buffer = bytes};
    return file;
}

void wsmod_game_file_close(const WSModGameFile* file) {
    if (file->buffer) {
        atomic_fetch_sub(&g_open, 1);
        free(file->buffer);
    }
}

/// What a reader makes of a square.
typedef struct {
    WSModSquare square;
    uint32_t number; ///< Its file's.
} Made;

/// A reader's.
typedef struct {
    atomic_int at_once; ///< How many threads are in its read.
    atomic_int made; ///< How many there are: neither put nor dropped.
    Made* there[WSMOD_SQUARES]; ///< Only the main thread uses it.
} Reader;

static Reader g_seen[READERS];
static bool g_again; ///< The second reads every square again.
static atomic_bool g_makes_nothing; ///< It makes nothing of any square now.

/// Waits.
static void rest(const long ms) {
    const struct timespec time = {.tv_nsec = ms * 1000000};
    (void)thrd_sleep(&time, nullptr);
}

/// Reads a square for a reader.
static void* read_for(Reader* reader, const void* file, const size_t size, const WSModSquare square) {
    CHECK(atomic_fetch_add(&reader->at_once, 1) == 0 && size == sizeof(uint32_t));
    Made* made = malloc(sizeof *made);
    made->square = square;
    const struct timespec time = {.tv_nsec = reader == g_seen ? 100000 : 500000};
    (void)thrd_sleep(&time, nullptr);
    memcpy(&made->number, file, sizeof made->number); // it is still open
    atomic_fetch_add(&reader->made, 1);
    atomic_fetch_sub(&reader->at_once, 1);
    return made;
}

static void* read_first(const void* file, const size_t size, const WSModSquare square) {
    return read_for(&g_seen[0], file, size, square);
}

static void* read_second(const void* file, const size_t size, const WSModSquare square) {
    if (atomic_load(&g_makes_nothing)) {
        return nullptr;
    }
    return read_for(&g_seen[1], file, size, square);
}

static void drop_first(void* made) {
    atomic_fetch_sub(&g_seen[0].made, 1);
    free(made);
}

static void drop_second(void* made) {
    atomic_fetch_sub(&g_seen[1].made, 1);
    free(made);
}

/// Puts a square, which is the one it was read for, of the map there is now.
static void put_for(Reader* reader, const size_t place, const WSModSquare square, Made* made) {
    uint16_t name[WSMOD_SQUARE_NAME_MAX];
    CHECK(wsmod_square_file_name((const uint16_t*)(g_map + 0x10), (const uint16_t*)(g_map + 0x218), square, name));
    CHECK(made->number == number_of(name));
    if (reader->there[place]) {
        // read again
        CHECK(g_again && reader == &g_seen[1]);
        atomic_fetch_sub(&reader->made, 1);
        free(reader->there[place]);
        reader->there[place] = nullptr;
    }
    CHECK(made->square.column == square.column && made->square.row == square.row);
    reader->there[place] = made;
}

static void put_first(const size_t place, const WSModSquare square, void* made) {
    put_for(&g_seen[0], place, square, made);
}

static void put_second(const size_t place, const WSModSquare square, void* made) {
    put_for(&g_seen[1], place, square, made);
}

static void clear_first(const size_t place) {
    if (g_seen[0].there[place]) {
        drop_first(g_seen[0].there[place]);
        g_seen[0].there[place] = nullptr;
    }
}

static void clear_second(const size_t place) {
    if (g_seen[1].there[place]) {
        drop_second(g_seen[1].there[place]);
        g_seen[1].there[place] = nullptr;
    }
}

/// Goes to a place on the map.
static void go_to(const float east, const float south) {
    const float at[3] = {east, -900.0f, south};
    memcpy(g_scene + 0x360, at, sizeof at);
}

/// Draws frames until all squares are there.
static void wait_for_all() {
    int frames = 0;
    do {
        wsmod_map_squares_update(nullptr, g_scene);
        rest(1);
        frames++;
    }
    while (!wsmod_map_squares_there().all && frames < 5000);
    CHECK(frames < 5000);
}

/// What each has is the same, and nothing else is left of what was read.
static void check_all() {
    int count = 0;
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        const Made* first = g_seen[0].there[i];
        const Made* second = g_seen[1].there[i];
        CHECK(!first == !second && (!first || first->number == second->number));
        if (first != nullptr) {
            count++;
        }
    }
    CHECK(count > 70 && count < 100); // some have no file
    rest(5);
    CHECK(atomic_load(&g_seen[0].made) == count && atomic_load(&g_seen[1].made) == count);
    CHECK(atomic_load(&g_open) == 0 && atomic_load(&g_most_open) > 1);
    CHECK(atomic_load(&g_most_open) <= WANTED_OPEN + THREADS);
}

/// Every square is read, its file opened once for both, also when the camera goes on and the map changes on the way.
static void test_squares() {
    static const uint16_t folder[] = u"Map\\Eastern";
    static const uint16_t name[] = u"Eastern";
    const void* class = &CLASS;
    const uint8_t* map = g_map;
    memcpy(g_map, &class, sizeof class);
    memcpy(g_map + 0x10, folder, sizeof folder);
    memcpy(g_map + 0x218, name, sizeof name);
    memcpy(g_scene + 0x20, &map, sizeof map);
    go_to(4000.0f, -4000.0f);
    wait_for_all();
    check_all();
    CHECK(atomic_load(&g_opened) <= 100);
    CHECK(atomic_load(&g_most_open) <= WANTED_OPEN + READERS); // no square has changed yet
    for (int i = 0; i < 40; i++) {
        // on before all is there
        go_to(4000.0f - 700.0f * (float)i, -4000.0f + 300.0f * (float)(i % 5));
        for (int frame = 0; frame < i % 7; frame++) {
            wsmod_map_squares_update(nullptr, g_scene);
            rest(1);
        }
    }
    for (int i = 0; i < 60; i++) {
        // another map, while the last one's are read
        g_map[0x218] ^= 1;
        atomic_fetch_add(&g_now_ms, 200);
        wsmod_map_squares_update(nullptr, g_scene);
        rest(1 + i % 3);
    }
    wait_for_all();
    check_all();
}

/// The camera is far away before the files are open that were being opened, by the readers themselves too: nobody waits
/// for one that is not wanted any more.
static void test_far_away() {
    for (int i = 0; i < 30; i++) {
        atomic_store(&g_held, true);
        go_to(i % 2 == 0 ? -4000.0f : 4000.0f, 300.0f * (float)i);
        for (int frame = 0; frame < 50 && atomic_load(&g_holding) < 2; frame++) {
            wsmod_map_squares_update(nullptr, g_scene);
            rest(1);
        }
        rest(1);
        go_to(i % 2 == 0 ? -1900.0f : 1900.0f, 300.0f * (float)i - 2600.0f);
        wsmod_map_squares_update(nullptr, g_scene);
        atomic_store(&g_held, false);
        wait_for_all();
    }
    check_all();
}

/// How many squares the second reader has.
static int count_second() {
    int count = 0;
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        if (g_seen[1].there[i] != nullptr) {
            count++;
        }
    }
    return count;
}

/// One reader reads all again: what it has stays until each is put, all count as there meanwhile, and the other is not
/// asked.
static void test_again(const WSModSquareReader* second) {
    const int before = count_second();
    Made* first[WSMOD_SQUARES];
    Made* old[WSMOD_SQUARES];
    memcpy(first, g_seen[0].there, sizeof first);
    memcpy(old, g_seen[1].there, sizeof old);
    g_again = true;
    for (int i = 0; i < 12; i++) {
        // also while it is at it
        wsmod_map_squares_read_again(second);
        wsmod_map_squares_update(nullptr, g_scene);
        CHECK(wsmod_map_squares_there().all && count_second() == before);
        rest(i % 4);
    }
    int still = before;
    for (int frame = 0; frame < 3000 && still > 0; frame++) {
        wsmod_map_squares_update(nullptr, g_scene);
        rest(1);
        still = 0;
        for (size_t i = 0; i < WSMOD_SQUARES; i++) {
            if (old[i] && g_seen[1].there[i] == old[i]) {
                still++;
            }
        }
        CHECK(count_second() == before);
    }
    rest(20);
    CHECK(memcmp(first, g_seen[0].there, sizeof first) == 0);
    check_all();
    atomic_store(&g_makes_nothing, true);
    wsmod_map_squares_read_again(second);
    for (int frame = 0; frame < 3000 && count_second() > 0; frame++) {
        wsmod_map_squares_update(nullptr, g_scene);
        rest(1);
    }
    CHECK(count_second() == 0 && wsmod_map_squares_there().all);
    atomic_store(&g_makes_nothing, false);
    g_again = false;
}

/// Counts the frames until all squares around another place are there, once all have been read.
static int frames_for_all(const float east) {
    go_to(east, 5000.0f);
    wsmod_map_squares_update(nullptr, g_scene);
    int still = 0;
    for (int before = -1; still < 100;) {
        // nothing was read for a tenth of a second
        const int now = atomic_load(&g_seen[0].made) + atomic_load(&g_seen[1].made);
        still = now == before ? still + 1 : 0;
        before = now;
        rest(1);
    }
    int frames = 0;
    do {
        wsmod_map_squares_update(nullptr, g_scene);
        frames++;
    }
    while (!wsmod_map_squares_there().all && frames < 1000);
    check_all();
    return frames;
}

/// A square a frame is handed out while the game is played, several while a loading screen is up.
static void test_hurried() {
    const int played = frames_for_all(-6000.0f);
    wsmod_map_squares_hurry();
    const int loading = frames_for_all(6000.0f);
    CHECK(played > 70 && played <= 101 && loading > 8 && loading <= 14);
}

/// Can always start.
static bool start([[maybe_unused]] ID3D11DeviceContext* context) {
    return true;
}

/// Takes a few milliseconds, and there is always more.
static bool read_more() {
    if (!atomic_load(&g_any_work)) {
        return false;
    }
    atomic_fetch_add(&g_at_it, 1);
    rest(5);
    atomic_fetch_sub(&g_at_it, 1);
    return true;
}

/// Counts the most threads that are at it at once within a tenth of a second.
static int most_at_it() {
    int most = 0;
    for (int i = 0; i < 100; i++) {
        const int now = atomic_load(&g_at_it);
        most = now > most ? now : most;
        rest(1);
    }
    return most;
}

/// A few threads help at any time, all only while a loading screen is up.
static void test_threads() {
    CHECK(most_at_it() == 0);
    atomic_store(&g_any_work, true);
    wsmod_map_squares_more();
    CHECK(most_at_it() == USUAL);
    wsmod_map_squares_hurry(); // wakes the others, though there is nothing new to do
    CHECK(most_at_it() == THREADS);
    atomic_fetch_add(&g_now_ms, 1500);
    wsmod_map_squares_hurry(); // the next frame of a loading screen
    atomic_fetch_add(&g_now_ms, 1500);
    rest(20); // those that would stop have
    CHECK(most_at_it() == THREADS);
    atomic_fetch_add(&g_now_ms, 1000); // the screen is gone
    rest(20);
    CHECK(most_at_it() == USUAL);
    wsmod_map_squares_hurry(); // and there is another
    CHECK(most_at_it() == THREADS);
    atomic_store(&g_any_work, false);
    rest(20);
    CHECK(most_at_it() == 0);
}

/// The game closes while files are opened, squares read, and other work goes on: a file that takes too long is not waited
/// for without end, and once it is told so nothing is at work any more, and nothing is begun.
static void test_closing() {
    atomic_store(&g_any_work, true);
    atomic_store(&g_held, true);
    go_to(-9000.0f, 9000.0f);
    for (int frame = 0; frame < 500 && atomic_load(&g_holding) < 2; frame++) {
        wsmod_map_squares_update(nullptr, g_scene);
        rest(1);
    }
    CHECK(atomic_load(&g_holding) >= 2);
    const unsigned long long before_ms = atomic_load(&g_now_ms);
    g_closing();
    CHECK(atomic_load(&g_now_ms) - before_ms > 1000 && atomic_load(&g_now_ms) - before_ms < 1100);
    atomic_store(&g_held, false);
    g_closing(); // the game says it twice
    CHECK(atomic_load(&g_holding) == 0 && atomic_load(&g_at_it) == 0);
    CHECK(atomic_load(&g_seen[0].at_once) == 0 && atomic_load(&g_seen[1].at_once) == 0);
    const int opened = atomic_load(&g_opened);
    for (int frame = 0; frame < 30; frame++) {
        wsmod_map_squares_update(nullptr, g_scene);
        wsmod_map_squares_hurry();
        wsmod_map_squares_more();
        rest(1);
        CHECK(atomic_load(&g_at_it) == 0);
    }
    CHECK(atomic_load(&g_opened) == opened);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    static const WSModSquareReader first = {
            .start = start, .read = read_first, .drop = drop_first, .put = put_first, .clear = clear_first,
            .read_more = read_more,
        };
    static const WSModSquareReader second = {
            .start = start, .read = read_second, .drop = drop_second, .put = put_second, .clear = clear_second,
        };
    CHECK(wsmod_map_squares_read_for(&first) && wsmod_map_squares_read_for(&second));
    wsmod_map_squares_threads(THREADS);
    wsmod_map_squares_hurry(); // before there are any
    test_squares();
    test_far_away();
    test_again(&second);
    test_hurried();
    atomic_fetch_add(&g_now_ms, 10000);
    test_threads();
    test_closing(); // last: nothing is read after it
    return check_report();
}
