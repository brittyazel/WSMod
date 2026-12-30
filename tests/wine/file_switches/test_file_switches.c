// test_file_switches.c - the files that switch things on while the game runs (src/platform/files.c)
//
// A Windows program, run under Wine by run_wine_test.sh, which gives it a folder to work in.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "platform/files.h"
#include "platform/game/image.h"
#include "platform/log.h"

#include <windows.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static char g_folder[MAX_PATH]; ///< Stands for the game's.

/// It.
bool wsmod_game_image_directory(char* out, const size_t size) {
    return snprintf(out, size, "%s", g_folder) < (int)size;
}

static char g_said[128]; ///< The last line for the log,
static int g_lines; ///< and how many there were.

/// Keeps the line.
void wsmod_log(const char* format, ...) {
    va_list args;
    va_start(args, format);
    vsnprintf(g_said, sizeof g_said, format, args);
    va_end(args);
    g_lines++;
}

/// Puts a file into the folder `wsmod`, or takes it away.
///
/// @param name  The file.
/// @param text  What is in it; nullptr: it is taken away.
static void put(const char* name, const char* text) {
    char path[MAX_PATH + 64];
    snprintf(path, sizeof path, "%s\\wsmod\\%s", g_folder, name);
    DeleteFileA(path);
    CHECK(!text || wsmod_files_create_text(path, text));
}

/// Waits for a switch that a thread follows.
///
/// @param file_switch  The switch.
/// @param on           How it is to be.
/// @return False if it is not, after ten seconds.
static bool becomes(const WSModFileSwitch* file_switch, const bool on) {
    for (int tries = 0; tries < 1000 && file_switch->on != on; tries++) {
        Sleep(10);
    }
    Sleep(10); // its line for the log comes after
    return file_switch->on == on;
}

/// One followed says each change once, in its own words; one that has a thread of its own needs nobody to look.
///
/// @param now_ms  A time after all others in this test.
static void test_followed(const uint64_t now_ms) {
    WSModFileSwitch followed;
    put("followed_off", nullptr);
    CHECK(wsmod_file_switch_init(&followed, "wsmod\\followed_off"));
    g_lines = 0;
    CHECK(!wsmod_file_switch_follow(&followed, now_ms, "it is off", "it is on") && g_lines == 0);
    put("followed_off", "");
    CHECK(wsmod_file_switch_follow(&followed, now_ms + 1000, "it is off", "it is on"));
    CHECK(followed.on && g_lines == 1 && strcmp(g_said, "it is off") == 0);
    CHECK(!wsmod_file_switch_follow(&followed, now_ms + 2000, "it is off", "it is on") && g_lines == 1);
    put("followed_off", nullptr);
    CHECK(wsmod_file_switch_follow(&followed, now_ms + 3000, "it is off", "it is on"));
    CHECK(!followed.on && g_lines == 2 && strcmp(g_said, "it is on") == 0);

    static WSModFileSwitch alone; // its thread runs as long as the process
    put("alone_off", "");
    CHECK(GetTickCount64() > now_ms + 3000 + WSMOD_FILE_LOOK_INTERVAL_MS); // the times above are long past
    CHECK(wsmod_file_switch_follow_alone(&alone, "wsmod\\alone_off", "alone: off", "alone: on"));
    CHECK(alone.on && g_lines == 2); // how it is at first is not said
    put("alone_off", nullptr);
    CHECK(becomes(&alone, false) && g_lines == 3 && strcmp(g_said, "alone: on") == 0);
    put("alone_off", "");
    CHECK(becomes(&alone, true) && g_lines == 4 && strcmp(g_said, "alone: off") == 0);
}

/// Runs the test.
///
/// @param argc  2.
/// @param argv  The folder.
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main(const int argc, char** argv) {
    CHECK(argc == 2 && snprintf(g_folder, sizeof g_folder, "%s", argv[1]) < (int)sizeof g_folder);
    CreateDirectoryA(g_folder, nullptr);
    put("one_off", "");
    put("two_off", nullptr);
    put("ask", nullptr);
    put("tune.txt", nullptr);
    WSModFileSwitch one;
    WSModFileSwitch two;
    WSModFileSwitch ask;
    WSModFileText tune;
    CHECK(wsmod_file_switch_init(&one, "wsmod\\one_off") && wsmod_file_switch_init(&two, "wsmod\\Two_Off"));
    CHECK(wsmod_file_switch_init(&ask, "wsmod\\ask") && wsmod_file_text_init(&tune, "wsmod\\tune.txt"));

    // the first look says how it is; until the interval has passed nothing is looked for
    CHECK(wsmod_file_switch_changed(&one, 1000) && one.on && !wsmod_file_switch_changed(&two, 1000) && !two.on);
    put("one_off", nullptr);
    put("two_off", "");
    put("ask", "");
    put("tune.txt", "some = 1\n");
    constexpr uint64_t almost = 1000 + WSMOD_FILE_LOOK_INTERVAL_MS - 1;
    CHECK(!wsmod_file_switch_changed(&one, almost) && one.on && !wsmod_file_switch_changed(&two, almost));

    // one look finds all that changed, each told once, whatever the capitals
    constexpr uint64_t then = almost + 1;
    CHECK(wsmod_file_switch_changed(&one, then) && !one.on && wsmod_file_switch_changed(&two, then) && two.on);
    CHECK(!wsmod_file_switch_changed(&one, then) && !wsmod_file_switch_changed(&two, then + 1));
    CHECK(wsmod_file_switch_triggered(&ask, then) && !wsmod_files_exists(ask.path));
    CHECK(!wsmod_file_switch_triggered(&ask, then + 1)); // it is still in that listing
    CHECK(wsmod_file_text_changed(&tune, then) && strcmp(tune.text, "some = 1\n") == 0);

    // the text again when it is another, and when the file goes
    put("tune.txt", "some = 2\n");
    CHECK(wsmod_file_text_changed(&tune, then + 1000) && strcmp(tune.text, "some = 2\n") == 0);
    CHECK(!wsmod_file_switch_triggered(&ask, then + 1000));
    CHECK(!wsmod_file_text_changed(&tune, then + 2000));
    put("tune.txt", nullptr);
    CHECK(wsmod_file_text_changed(&tune, then + 3000) && tune.text[0] == '\0');

    // one that is set up later learns how it is at once
    WSModFileSwitch late;
    CHECK(wsmod_file_switch_init(&late, "wsmod\\two_off") && wsmod_file_switch_changed(&late, then + 3001) && late.on);

    // a folder with more files than are listed
    char name[32];
    for (int i = 0; i < 300; i++) {
        snprintf(name, sizeof name, "a%03d", i);
        put(name, "");
    }
    put("two_off", nullptr);
    put("zz_off", "");
    WSModFileSwitch last;
    CHECK(wsmod_file_switch_init(&last, "wsmod\\zz_off") && wsmod_file_switch_changed(&last, then + 9000) && last.on);
    CHECK(wsmod_file_switch_changed(&two, then + 9000) && !two.on);
    test_followed(then + 10000);
    return check_report();
}
