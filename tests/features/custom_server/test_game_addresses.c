// test_game_addresses.c - host unit test of `custom_server`'s `game_addresses`, on stand-ins for the game's table and
// program
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "features/custom_server/game_addresses.h"
#include "platform/clock.h"
#include "platform/dialog.h"
#include "platform/game/image.h"
#include "platform/hook.h"
#include "platform/log.h"
#include "platform/memory.h"
#include "platform/process.h"

#include <setjmp.h>
#include <stdarg.h>
#include <string.h>

typedef uint64_t RowById(uint64_t id);
typedef void AskForPage();

enum { ROW_WORDS = 12 };
static uint64_t g_rows[2][ROW_WORDS]; ///< Two rows, 9 and 6, as the game has them.
static uint16_t g_old[2] = {'o', 0}; ///< What each of their words points at.
static uint8_t g_crash_address[0x800]; ///< Where the game looks for another address for crash reports.
static uint8_t g_crash_flags; ///< The game's flags for them.
static char g_told[512]; ///< What the player was told.
static jmp_buf g_ended; ///< Where the test goes on when the game is ended.
static uint64_t g_base;
static uint64_t g_limit = UINT64_MAX;
static bool g_known_build = true;
static RowById* g_detour;
static AskForPage* g_buttons[2]; ///< What the store's two buttons do.
static char g_opened[128]; ///< The page the browser was sent to,
static constexpr char NO_PAGE[] = "(no page)"; ///< or this.
static int g_lines; ///< Logged.
static bool g_all_done; ///< The last line about a row says that it has all.

/// The game's.
static uint64_t row_by_id(const uint64_t id) {
    return id == 9 ? (uint64_t)(uintptr_t)g_rows[0] : id == 6 ? (uint64_t)(uintptr_t)g_rows[1] : 0;
}

static int64_t g_now_ms = 1;

/// The test's time, in milliseconds.
int64_t wsmod_clock_ticks() {
    return g_now_ms;
}

/// As they are.
double wsmod_clock_ms(const int64_t ticks) {
    return (double)ticks;
}

/// The game's: opens a page.
static int32_t open_page(const uint16_t* address) {
    size_t i = 0;
    for (; address[i] != 0 && i < sizeof g_opened - 1; i++) {
        g_opened[i] = (char)address[i];
    }
    g_opened[i] = '\0';
    return 0;
}

/// Notes it.
void wsmod_dialog_show(const char* text) {
    CHECK(strlen(text) < sizeof g_told);
    strcpy(g_told, text);
}

/// Back to the test.
void wsmod_process_end() {
    longjmp(g_ended, 1);
}

/// Notes it.
void wsmod_log(const char* format, ...) {
    g_lines++;
    if (strstr(format, "in the game's table")) {
        va_list arguments;
        va_start(arguments, format);
        g_all_done = strcmp(va_arg(arguments, const char*), "all") == 0;
        va_end(arguments);
    }
}

/// The two globals, and the place for crash reports.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, const size_t length) {
    switch (rva) {
    case 0xc3fe68:
        return &g_base;
    case 0xc3fe70:
        return &g_limit;
    case 0xc886c0:
        CHECK(length <= sizeof g_crash_address);
        return g_crash_address;
    case 0xc63724:
        CHECK(length == 1);
        return &g_crash_flags;
    case 0x195100:
        return (void*)open_page;
    default:
        CHECK(false);
        return nullptr;
    }
}

/// As the test says.
bool wsmod_game_image_matches(const uint32_t rva, [[maybe_unused]] const void* bytes, const size_t size) {
    CHECK((rva == 0x192dc0 && size == 22) || (rva == 0x192b99 && size == 13));
    return g_known_build;
}

/// As the test says.
bool wsmod_game_image_matches_pattern(const uint32_t rva, [[maybe_unused]] const char* pattern) {
    CHECK(rva == 0x22e1c0 || rva == 0x195100 || rva == 0x18e60 || rva == 0x19180);
    return g_known_build;
}

/// Hands out the stand-in.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    CHECK(rva == 0x22e1c0);
    g_detour = (RowById*)detour;
    *original = (void*)row_by_id;
    return true;
}

/// Adds to the list.
void wsmod_hook_list_add(WSModHookList* list, const uint32_t rva, void* detour, void** original) {
    const WSModHookTarget target = {.rva = rva, .detour = detour, .original = original};
    list->targets[list->count++] = target;
}

/// Hands out nothing: the buttons' own functions are not to be called.
bool wsmod_hook_list_install(const WSModHookList* list, [[maybe_unused]] const char* owner) {
    CHECK(list->count == 2 && list->targets[0].rva == 0x18e60 && list->targets[1].rva == 0x19180);
    for (size_t i = 0; i < 2; i++) {
        g_buttons[i] = (AskForPage*)list->targets[i].detour;
    }
    return true;
}

/// Reads.
bool wsmod_memory_read(const uint64_t address, void* out, const size_t size) {
    memcpy(out, (const void*)(uintptr_t)address, size);
    return true;
}

/// Writes.
bool wsmod_memory_write_code(void* destination, const uint8_t* source, const size_t length) {
    memcpy(destination, source, length);
    return true;
}

/// Whether the game finds a text at a place, as it reads one.
///
/// @param row     The row.
/// @param offset  Where in it.
/// @param text    The text.
/// @return True if so; false too for a pointer to nothing, which would crash the game.
static bool row_has(const uint64_t row[ROW_WORDS], const size_t offset, const char* text) {
    const uint64_t place = row[offset / 8];
    if (place == 0 || place > g_limit) {
        return false;
    }
    const uint16_t* at = (const uint16_t*)(uintptr_t)(g_base + place);
    size_t i = 0;
    while (text[i] != '\0' && at[i] == (uint8_t)text[i]) {
        i++;
    }
    return text[i] == '\0' && at[i] == 0;
}

/// Gives the addresses anew, to rows as the game has them.
///
/// @param addresses  The addresses.
static void give(const WSModServerAddresses* addresses) {
    for (size_t i = 0; i < ROW_WORDS; i++) {
        g_rows[0][i] = (uint64_t)(uintptr_t)g_old - g_base;
        g_rows[1][i] = g_rows[0][i];
    }
    memset(g_crash_address, 0, sizeof g_crash_address);
    g_crash_flags = 1; // as with /fulldump
    g_detour = nullptr;
    g_buttons[0] = nullptr;
    g_buttons[1] = nullptr;
    wsmod_game_addresses_give(addresses);
}

/// Presses both of the store's buttons.
///
/// @param page  The page each has to open; NO_PAGE for none.
/// @return True if they do.
static bool buttons_open(const char* page) {
    for (size_t i = 0; i < 2; i++) {
        g_now_ms += 1000;
        strcpy(g_opened, NO_PAGE);
        g_buttons[i]();
        if (strcmp(g_opened, page) != 0) {
            return false;
        }
    }
    return true;
}

/// Whether the place for crash reports has a text, and room behind it is left alone.
///
/// @param text  The text.
/// @return True if so.
static bool crash_reports_go_to(const char* text) {
    const size_t length = strlen(text);
    for (size_t i = 0; i < sizeof g_crash_address / 2; i++) {
        const uint16_t wanted = i < length ? (uint8_t)text[i] : 0;
        if (memcmp(g_crash_address + 2 * i, &wanted, sizeof wanted) != 0) {
            return false;
        }
    }
    return true;
}

/// Every address the game reads from its table is ours, whichever row it takes; nothing else in the row changes.
static void test_given() {
    static WSModServerAddresses addresses = {
            .auth = "a.example", .auth_nc = "b.example", .banners = "http://a.example/banners/",
            .crash_reports = "http://a-server-with-quite-a-long-name.example.org/some/folder/errors.php",
            .website = "https://a.example/",
        };
    give(&addresses);
    CHECK(crash_reports_go_to(addresses.crash_reports) && g_crash_flags == 1 && g_detour != nullptr);
    CHECK(g_detour(9) == (uint64_t)(uintptr_t)g_rows[0] && g_all_done);
    const uint64_t* row = g_rows[0];
    CHECK(row_has(row, 0x18, "a.example") && row_has(row, 0x20, "b.example"));
    CHECK(row_has(row, 0x28, "https://a.example/") && row_has(row, 0x30, "https://a.example/"));
    CHECK(row_has(row, 0x48, "") && row_has(row, 0x50, "")); // Steam's
    CHECK(row_has(row, 0x58, "http://a.example/banners/"));
    for (size_t offset = 0; offset < sizeof g_rows[0]; offset += 8) {
        if (offset < 0x18 || offset == 0x38 || offset == 0x40) {
            CHECK(row_has(row, offset, "o"));
        }
    }
    const int lines = g_lines;
    CHECK(g_detour(9) != 0 && g_lines == lines); // once for a row
    CHECK(g_detour(6) != 0 && row_has(g_rows[1], 0x58, "http://a.example/banners/"));
    CHECK(buttons_open("https://a.example/"));
    strcpy(g_opened, NO_PAGE);
    g_now_ms += 999;
    g_buttons[1](); // the same click, reported again
    CHECK(strcmp(g_opened, NO_PAGE) == 0);
}

/// None is an empty text, never a pointer to nothing; servers that are not known stay the row's own.
static void test_none() {
    static WSModServerAddresses addresses = {};
    give(&addresses);
    CHECK(g_detour(9) != 0 && g_all_done);
    CHECK(row_has(g_rows[0], 0x58, "") && row_has(g_rows[0], 0x28, "") && row_has(g_rows[0], 0x30, ""));
    CHECK(row_has(g_rows[0], 0x18, "o") && row_has(g_rows[0], 0x20, "o"));
    CHECK(crash_reports_go_to("") && g_crash_flags == 3 && buttons_open(NO_PAGE));
}

/// A row that is not there: the player is told which, and the game is ended before it sees that.
static void test_no_row() {
    static WSModServerAddresses addresses = {.auth = "a.example"};
    give(&addresses);
    g_told[0] = '\0';
    static volatile bool came_back;
    came_back = false;
    if (setjmp(g_ended) == 0) {
        (void)g_detour(0x700000005); // the game looks at 32 bits
        came_back = true;
    }
    CHECK(!came_back && strstr(g_told, "no row 5 ") && strstr(g_told, "realm_data_center_id"));
}

/// Were the game to count its texts' places from somewhere, ours would be counted from there too.
static void test_base() {
    static WSModServerAddresses addresses = {
            .auth = "a.example", .banners = "http://b/", .crash_reports = "http://c/", .website = "http://d/",
        };
    g_base = 0x1000;
    give(&addresses);
    const uint64_t* row = g_rows[1]; // not the one that was done last
    const uint64_t place = row[0x58 / 8];
    CHECK(g_detour(6) != 0 && g_all_done && row[0x58 / 8] != place);
    CHECK(row_has(row, 0x18, "a.example") && row_has(row, 0x58, "http://b/") && row_has(row, 0x28, "http://d/"));
    g_base = 0;
}

/// Where the game would not take ours for a text, the row stays as it was, and that is logged. Another build is left
/// alone.
static void test_not_possible() {
    static WSModServerAddresses addresses = {.auth = "a.example", .crash_reports = "http://a.example/errors.php"};
    g_limit = 0x10;
    give(&addresses);
    const uint64_t before = g_rows[0][0x58 / 8];
    CHECK(g_detour(9) != 0 && !g_all_done && g_rows[0][0x58 / 8] == before);
    g_limit = UINT64_MAX;
    g_known_build = false;
    give(&addresses);
    CHECK(!g_detour && !g_buttons[0] && !g_buttons[1] && crash_reports_go_to(""));
    static WSModServerAddresses none = {};
    give(&none);
    CHECK(g_crash_flags == 1);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_given();
    test_none();
    test_no_row();
    test_base();
    test_not_possible();
    return check_report();
}
