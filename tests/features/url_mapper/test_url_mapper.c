// test_url_mapper.c - host unit test of `url_mapper` as a whole, on stand-ins for the game's image and its table
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "core/command_line.h"
#include "core/settings_update.h"
#include "features/url_mapper/options.h"
#include "features/url_mapper/url_mapper.h"
#include "platform/game/image.h"
#include "platform/hook.h"
#include "platform/log.h"
#include "platform/memory.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef uint64_t RowById(uint64_t id);

static uint8_t g_data[1024]; ///< A section of the image: not code.
static uint8_t g_code[1024]; ///< And one that is.
/// What the row's last word points at: a text that ends where the memory that can be read does.
alignas(4096) static uint16_t g_page[2048];
static constexpr char BANNERS[] = "http://static.wildstar-online.com/banners/";
static uint16_t* const g_banner = g_page + 2048 - sizeof BANNERS;
static uint64_t g_row[12];
static uint64_t g_string_base;
static const wchar_t* g_line; ///< The command line; nullptr: it does not fit.
static bool g_known_build;
static RowById* g_detour;
static char g_log[8192];

/// The game's.
static uint64_t row_by_id(const uint64_t id) {
    return id == 9 ? (uint64_t)(uintptr_t)g_row : 0;
}

/// Keeps the line.
void wsmod_log(const char* format, ...) {
    const size_t used = strlen(g_log);
    va_list arguments;
    va_start(arguments, format);
    (void)vsnprintf(g_log + used, sizeof g_log - used, format, arguments);
    va_end(arguments);
}

/// As the test says.
bool wsmod_command_line_so_far(wchar_t* out, const size_t out_count) {
    if (!g_line || wcslen(g_line) + 1 > out_count) {
        return false;
    }
    wcscpy(out, g_line);
    return true;
}

/// The two.
size_t wsmod_game_image_sections(WSModImageSection* out, const size_t max) {
    CHECK(max >= 2);
    const WSModImageSection data = {.start = g_data, .size = sizeof g_data, .executable = false};
    const WSModImageSection code = {.start = g_code, .size = sizeof g_code, .executable = true};
    out[0] = data;
    out[1] = code;
    return 2;
}

/// The string base.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, [[maybe_unused]] const size_t length) {
    CHECK(rva == 0xc3fe68);
    return &g_string_base;
}

/// As the test says.
bool wsmod_game_image_matches_pattern([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const char* pattern) {
    return g_known_build;
}

/// Hands out the stand-in.
bool wsmod_hook_install(const uint32_t rva, void* detour, void** original) {
    CHECK(rva == 0x22e1c0);
    g_detour = (RowById*)detour;
    *original = (void*)row_by_id;
    return true;
}

/// Whether some bytes lie in a stand-in, and are not cut off by its end.
///
/// @param address  Where.
/// @param size     How many.
/// @param object   The stand-in.
/// @param length   Its size.
/// @return True if so.
static bool in(const uint64_t address, const size_t size, const void* object, const size_t length) {
    const uint64_t start = (uint64_t)(uintptr_t)object;
    return address >= start && address + size <= start + length;
}

/// Reads the stand-ins, and nothing else.
bool wsmod_memory_read(const uint64_t address, void* out, const size_t size) {
    if (!in(address, size, g_row, sizeof g_row) && !in(address, size, g_page, sizeof g_page) &&
        !in(address, size, &g_string_base, sizeof g_string_base)) {
        return false;
    }
    memcpy(out, (const void*)(uintptr_t)address, size);
    return true;
}

/// Writes.
bool wsmod_memory_write_code(void* destination, const uint8_t* source, const size_t length) {
    memcpy(destination, source, length);
    return true;
}

/// Puts a text somewhere, in one byte or two for each character, with an end.
///
/// @param at    Where.
/// @param text  The text.
/// @param wide  Two.
static void put(uint8_t* at, const char* text, const bool wide) {
    const size_t unit = wide ? 2 : 1;
    for (size_t i = 0; i <= strlen(text); i++) {
        at[i * unit] = (uint8_t)text[i];
        if (wide) {
            at[i * unit + 1] = 0;
        }
    }
}

/// Whether a text is somewhere, with nothing but zeros after it for as long as another one was.
///
/// @param at    Where.
/// @param text  The text.
/// @param old   The one that was there.
/// @param wide  Two bytes for each character.
/// @return True if so.
static bool has(const uint8_t* at, const char* text, const char* old, const bool wide) {
    uint8_t wanted[256] = {};
    put(wanted, text, wide);
    return memcmp(at, wanted, (strlen(old) + 1) * (wide ? 2 : 1)) == 0;
}

static constexpr char CRASH[] = "http://crash.na.wildstar-online.com/errors.php";
static constexpr char PATCHER[] = "wildstar.patcher.ncsoft.com";
/// Where they are in the section: the crash address twice, once with something before it.
enum { CRASH_AT = 101, PATCHER_AT = 300, PART_AT = 400 };

/// Applies the feature with its default settings to a new image and row.
///
/// @param line  The command line; nullptr for one that does not fit.
static void apply(const wchar_t* line) {
    memset(g_data, 0, sizeof g_data);
    memset(g_code, 0, sizeof g_code);
    memset(g_row, 0, sizeof g_row);
    put(g_data + CRASH_AT, CRASH, true);
    put(g_data + PATCHER_AT, PATCHER, false);
    put(g_data + PART_AT, "x", true);
    put(g_data + PART_AT + 2, CRASH, true); // the end of a longer text
    put(g_code + 2, PATCHER, false);
    put((uint8_t*)g_banner, BANNERS, true);
    g_row[11] = (uint64_t)(uintptr_t)g_banner;
    g_line = line;
    g_detour = nullptr;
    g_log[0] = '\0';
    char text[4096];
    static WSModIni ini;
    char error[256];
    (void)snprintf(text, sizeof text, "[url_mapper]\n%s", WSMOD_URL_MAPPER_DEFAULT_SETTINGS);
    CHECK(wsmod_ini_parse(text, &ini, error, sizeof error));
    const WSModIniSection section = {.ini = &ini, .name = "url_mapper"};
    wsmod_url_mapper_feature.apply(&section);
    wsmod_ini_free(&ini);
}

/// Everything leads to the player's server, whole texts only, and nothing in code is changed.
static void test_server() {
    apply(L"/auth my.example:6600 /authNc other.example");
    CHECK(has(g_data + CRASH_AT, "http://my.example/errors.php", CRASH, true));
    CHECK(has(g_data + PATCHER_AT, "my.example", PATCHER, false));
    CHECK(has(g_data + PART_AT + 2, CRASH, CRASH, true) && has(g_code + 2, PATCHER, PATCHER, false));
    CHECK(strstr(g_log, "{server} is my.example") && !strstr(g_log, "bezgelor"));
    CHECK(!g_detour); // another build: the image alone
}

/// The table's row, the first time the game asks for one that is there.
static void test_row() {
    g_known_build = true;
    apply(L"/auth my.example");
    CHECK(g_detour != nullptr);
    CHECK(g_detour(1) == 0 && has((const uint8_t*)g_banner, BANNERS, BANNERS, true));
    CHECK(g_detour(9) == (uint64_t)(uintptr_t)g_row);
    CHECK(has((const uint8_t*)g_banner, "http://my.example/banners/", BANNERS, true));
    CHECK(strstr(g_log, "in the game's image: 2") && strstr(g_log, "in row 9 of the realm data center table: 1"));
    // a rule whose text is nowhere is named, and only such a one
    CHECK(strstr(g_log, "a rule found nothing to replace: \"cligate.ncsoft.com\""));
    CHECK(!strstr(g_log, "a rule found nothing to replace: \"http://static") &&
          !strstr(g_log, "a rule found nothing to replace: \"wildstar.patcher"));
    g_log[0] = '\0';
    CHECK(g_detour(9) != 0 && g_log[0] == '\0'); // once is enough
}

/// A name that does not fit, or none, sends the crash reports nowhere: not to where they were sent before.
static void test_nowhere() {
    apply(L"/auth a-server-with-quite-a-long-name.example.org");
    CHECK(has(g_data + CRASH_AT, "http://127.0.0.1/errors.php", CRASH, true) && strstr(g_log, "does not fit"));
    apply(L"/lang en");
    CHECK(has(g_data + CRASH_AT, "http://127.0.0.1/errors.php", CRASH, true) && strstr(g_log, "names no server"));
    apply(nullptr);
    CHECK(has(g_data + CRASH_AT, "http://127.0.0.1/errors.php", CRASH, true));
}

/// An older settings file's rules, which name bezgelor.com, give way to these; a player's own stay.
static void test_update() {
    static constexpr char OLD[] = "http://crash.na.wildstar-online.com/errors.php -> http://bezgelor.com/errors.php";
    CHECK(!wsmod_settings_update_keeps(&wsmod_url_mapper_feature, "replace_2", OLD, "0.3.2"));
    CHECK(wsmod_settings_update_keeps(&wsmod_url_mapper_feature, "replace_2", OLD, "0.3.3"));
    CHECK(wsmod_settings_update_keeps(&wsmod_url_mapper_feature, "replace_2", "a -> b", "0.3.2"));
    // each default that named it is on the list, whole
    static WSModIni ini;
    char text[4096];
    char error[256];
    (void)snprintf(text, sizeof text, "[url_mapper]\n%s", WSMOD_URL_MAPPER_DEFAULT_SETTINGS);
    CHECK(wsmod_ini_parse(text, &ini, error, sizeof error));
    const WSModIniSection section = {.ini = &ini, .name = "url_mapper"};
    int count = 0;
    for (size_t i = 0; WSMOD_URL_MAPPER_KEYS[i]; i++) {
        const char* now = wsmod_ini_section_get(&section, WSMOD_URL_MAPPER_KEYS[i], nullptr);
        const char* mark = now ? strstr(now, "{server}") : nullptr;
        if (!mark) {
            continue;
        }
        char old[512];
        (void)snprintf(old, sizeof old, "%.*sbezgelor.com%s", (int)(mark - now), now, mark + strlen("{server}"));
        CHECK(!wsmod_settings_update_keeps(&wsmod_url_mapper_feature, WSMOD_URL_MAPPER_KEYS[i], old, "0.3.2"));
        count++;
    }
    CHECK(count == 9);
    wsmod_ini_free(&ini);
}

/// Runs the tests.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_server();
    test_row();
    test_nowhere();
    test_update();
    return check_report();
}
