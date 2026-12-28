// url_mapper.c - replacing web addresses in the game's data and image
//
// Two places hold the addresses the client contacts. The first is the RealmDataCenter table row: the feature
// hooks FUN_14022e1c0 (the function the game calls to fetch a row by id), reads the row it returns, logs every
// 8-byte word in it that points at readable UTF-16 text, and applies the replace rules from settings.ini to
// those strings. The second is the game's own image: at startup every read-only and data section is searched
// for the exact "from" text of each rule, as UTF-16 and as ASCII, and matches are overwritten. A rule's "to" text
// is written in place, padded with NULs, so it cannot be longer than the "from" text.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "url_mapper.h"

#include "options.h"

#include "../../core/command_line.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

// RVAs from the decompilation of the 2018 client: the row lookup, and the two globals the game adds to a
// row's string value to get an address (a base, 0 in practice, and a limit)
static constexpr uint32_t ROW_BY_ID_RVA = 0x22e1c0;
static constexpr uint32_t STRING_BASE_RVA = 0xc3fe68;
static constexpr uint32_t STRING_LIMIT_RVA = 0xc3fe70;
// how the function starts, so another build is never hooked by mistake
#define ROW_BY_ID_PROLOGUE "40 53 48 83 EC 20 48 8B 05 ?? ?? ?? ?? 8B D9 48 85 C0 74 18"

static constexpr size_t ROW_BYTES = 0x60; // the row's size: the table's rows are 0x60 bytes apart
static constexpr size_t MAX_STRING_CHARS = 200;
static constexpr size_t MAX_SECTIONS = 32; // the game's image has a handful
static constexpr size_t MAX_COMMAND_LINE = 2048; // as the steps of core/command_line

static WSModUrlMapperOptions g_options; // the rules

/// The game's RealmDataCenter row lookup: returns the address of the row with this id, or 0 if there is none.
typedef uint64_t RowById(uint64_t id);

// declared through the type, so the compiler checks that the detour matches the game's function
static RowById row_by_id_detour;

static RowById* g_real_row_by_id;
static bool g_logged;

/// Reads a NUL-terminated UTF-16 string made only of printable ASCII, for logging.
///
/// @param address  Where the string starts.
/// @param out      Receives it as plain ASCII, NUL-terminated.
/// @param size     Size of `out`, in bytes (at most MAX_STRING_CHARS + 1 is used).
/// @return True if it is at least 4 characters long and made of printable ASCII.
static bool read_text(const uint64_t address, char* out, const size_t size) {
    uint16_t chars[MAX_STRING_CHARS + 1];
    size_t count = MAX_STRING_CHARS;
    // a string near the end of readable memory: retry with less until a read works
    while (count >= 4 && !wsmod_memory_read(address, chars, count * sizeof chars[0])) {
        count /= 2;
    }
    if (count < 4) {
        return false;
    }
    size_t length = 0;
    while (length < count && chars[length] != 0 && length + 1 < size) {
        if (chars[length] < 0x20 || chars[length] > 0x7e) {
            return false;
        }
        out[length] = (char)chars[length];
        length++;
    }
    out[length] = '\0';
    return length >= 4;
}

/// Overwrites the text at `address` with `to`, keeping the old length by padding with NULs. The page may be read-only.
///
/// @param address     Where the text starts.
/// @param old_length  Its length in characters.
/// @param to          The new text (ASCII), not longer than the old.
/// @param wide        True for UTF-16 text, false for ASCII.
/// @return True if the memory was changed.
static bool overwrite_text(void* address, const size_t old_length, const char* to, const bool wide) {
    const size_t unit = wide ? 2 : 1;
    uint8_t bytes[WSMOD_URL_MAPPER_MAX_RULE_TEXT * 2] = {};
    for (size_t i = 0; to[i] != '\0' && i < old_length; i++) {
        bytes[i * unit] = (uint8_t)to[i];
    }
    return wsmod_memory_write_code(address, bytes, old_length * unit);
}

/// Searches one section for the exact text, as a whole NUL-terminated string that is also preceded by a NUL, and
/// overwrites each match.
///
/// @param section  Start of the section.
/// @param size     Size of the section, in bytes.
/// @param rule     The rule to apply.
/// @param wide     True to look for UTF-16 text, false for ASCII.
/// @return How many strings were replaced.
static int replace_in_section(uint8_t* section, const size_t size, const WSModUrlMapperRule* rule, const bool wide) {
    const size_t length = strlen(rule->from);
    const size_t unit = wide ? 2 : 1;
    const size_t span = (length + 1) * unit; // the text and its terminator
    uint8_t pattern[(WSMOD_URL_MAPPER_MAX_RULE_TEXT + 1) * 2] = {};
    for (size_t i = 0; i < length; i++) {
        pattern[i * unit] = (uint8_t)rule->from[i];
    }
    int replaced = 0;
    for (size_t at = unit; at + span <= size; at++) {
        if (section[at] != pattern[0] || memcmp(section + at, pattern, span) != 0) {
            continue;
        }
        bool preceded_by_nul = true;
        for (size_t k = 1; k <= unit; k++) {
            preceded_by_nul = preceded_by_nul && section[at - k] == 0;
        }
        if (preceded_by_nul && overwrite_text(section + at, length, rule->to, wide)) {
            replaced++;
        }
    }
    return replaced;
}

/// Applies every rule to the game's image: each section that is not code is searched for the rule's text.
static void replace_in_image() {
    WSModImageSection sections[MAX_SECTIONS];
    size_t count = wsmod_game_image_sections(sections, MAX_SECTIONS);
    if (count > MAX_SECTIONS) {
        wsmod_log("url_mapper: the game's image has %zu sections; only the first %zu are searched", count,
                  MAX_SECTIONS);
        count = MAX_SECTIONS;
    }
    for (int r = 0; r < g_options.rule_count; r++) {
        int replaced = 0;
        for (size_t i = 0; i < count; i++) {
            if (sections[i].executable) {
                continue;
            }
            replaced += replace_in_section(sections[i].start, sections[i].size, &g_options.rules[r], true);
            replaced += replace_in_section(sections[i].start, sections[i].size, &g_options.rules[r], false);
        }
        if (replaced > 0) {
            wsmod_log("url_mapper: replaced \"%s\" with \"%s\" in the game's image (%d place%s)",
                      g_options.rules[r].from,
                      g_options.rules[r].to, replaced, replaced == 1 ? "" : "s");
        }
    }
}

/// Applies the first rule whose `from` equals `text`.
///
/// @param address  Where the string starts.
/// @param text     The string's current text.
static void apply_rules(const uint64_t address, const char* text) {
    for (int r = 0; r < g_options.rule_count; r++) {
        if (!strcmp(text, g_options.rules[r].from)) {
            if (overwrite_text((void*)(uintptr_t)address, strlen(text), g_options.rules[r].to, true)) {
                wsmod_log("url_mapper: replaced \"%s\" with \"%s\" in the row", g_options.rules[r].from,
                          g_options.rules[r].to);
            }
            else {
                wsmod_log("url_mapper: could not write the replacement for \"%s\"", g_options.rules[r].from);
            }
            return;
        }
    }
}

/// Logs the row's address and every string its words point at, and applies the replace rules to those strings.
///
/// @param id   The row id that was asked for.
/// @param row  The row the game got back.
static void log_row(const uint64_t id, const uint64_t row) {
    uint64_t base = 0;
    uint64_t limit = 0;
    const void* base_at = wsmod_game_image_rva_to_ptr(STRING_BASE_RVA, sizeof base);
    const void* limit_at = wsmod_game_image_rva_to_ptr(STRING_LIMIT_RVA, sizeof limit);
    if (base_at && limit_at && wsmod_memory_read((uint64_t)(uintptr_t)base_at, &base, sizeof base) &&
        wsmod_memory_read((uint64_t)(uintptr_t)limit_at, &limit, sizeof limit)) {
        wsmod_log("url_mapper: row %llu at 0x%llx, string base 0x%llx, limit 0x%llx", (unsigned long long)id,
                  (unsigned long long)row, (unsigned long long)base, (unsigned long long)limit);
    }
    else {
        wsmod_log("url_mapper: row %llu at 0x%llx (string base and limit unreadable)", (unsigned long long)id,
                  (unsigned long long)row);
    }

    uint64_t words[ROW_BYTES / 8];
    size_t bytes = ROW_BYTES;
    while (bytes >= 8 && !wsmod_memory_read(row, words, bytes)) {
        bytes /= 2;
    }
    int found = 0;
    for (size_t i = 0; i < bytes / 8; i++) {
        char text[MAX_STRING_CHARS + 1];
        if (words[i] && read_text(base + words[i], text, sizeof text)) {
            wsmod_log("url_mapper: row+0x%zx -> 0x%llx \"%s\"", i * 8, (unsigned long long)(base + words[i]),
                      text);
            apply_rules(base + words[i], text);
            found++;
        }
    }
    wsmod_log("url_mapper: %d strings found in the first %zu bytes of the row", found, bytes);
}

/// Replacement for the game's row lookup. Returns what the game would have got; the first time a row comes back it
/// is logged.
///
/// @param id  The row id.
/// @return The row, or 0 if there is none (the real function's result).
static uint64_t row_by_id_detour(const uint64_t id) {
    const uint64_t row = g_real_row_by_id(id);
    if (row && !g_logged) {
        g_logged = true;
        log_row(id, row);
    }
    return row;
}

/// Puts the server the game is started with into the rules, and logs which one that is.
static void find_server() {
    static wchar_t line[MAX_COMMAND_LINE];
    char server[WSMOD_URL_MAPPER_MAX_RULE_TEXT];
    const bool found = wsmod_command_line_so_far(line, MAX_COMMAND_LINE) &&
        wsmod_url_mapper_server(line, server, sizeof server);
    const int nowhere = wsmod_url_mapper_fill(&g_options, found ? server : "");
    if (!found) {
        wsmod_log("url_mapper: the command line names no server that " WSMOD_URL_MAPPER_SERVER " could stand for");
    }
    if (nowhere > 0) {
        wsmod_log("url_mapper: %d rules lead to " WSMOD_URL_MAPPER_NOWHERE ": %s", nowhere,
                  found ? "the server's name does not fit there" : "there is no server for them");
    }
    if (found) {
        wsmod_log("url_mapper: " WSMOD_URL_MAPPER_SERVER " is %s", server);
    }
}

/// Reads the settings, finds the server, checks the function's first bytes, then hooks it.
///
/// @param settings  The [url_mapper] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    char error[240];
    if (!wsmod_url_mapper_options_read(settings, &g_options, error, sizeof error)) {
        wsmod_log("url_mapper: [url_mapper] rejected, nothing changed (%s)", error);
        return;
    }
    find_server();
    replace_in_image();
    if (!wsmod_game_image_matches_pattern(ROW_BY_ID_RVA, ROW_BY_ID_PROLOGUE)) {
        wsmod_log("url_mapper: the row lookup is not where this build expects, nothing hooked");
        return;
    }
    if (!wsmod_hook_install(ROW_BY_ID_RVA, (void*)row_by_id_detour, (void**)&g_real_row_by_id)) {
        wsmod_log("url_mapper: hook failed, nothing changed");
        return;
    }
    wsmod_log("url_mapper: watching the realm data center row (%d replace rules)", g_options.rule_count);
}

/// The defaults it changed: before 0.3.3 every rule named bezgelor.com, whatever server the game was started with.
static const WSModDefaultChange CHANGED_DEFAULTS[] = {
        {
            .version = "0.3.3", .key = "replace",
            .value = "http://static.wildstar-online.com/banners/ -> http://bezgelor.com/banners/",
        },
        {
            .version = "0.3.3", .key = "replace_2",
            .value = "http://crash.na.wildstar-online.com/errors.php -> http://bezgelor.com/errors.php",
        },
        {
            .version = "0.3.3", .key = "replace_3",
            .value = "auth.na.wildstar-online.com -> bezgelor.com",
        },
        {
            .version = "0.3.3", .key = "replace_4",
            .value = "cligate.ncsoft.com -> bezgelor.com",
        },
        {
            .version = "0.3.3", .key = "replace_5",
            .value = "wildstar.patcher.ncsoft.com -> bezgelor.com",
        },
        {
            .version = "0.3.3", .key = "replace_6",
            .value = "https://login.wildstar-online.com/game/sso?authn_token={AUTHNTOKEN}&return_url=https%3A%2F%2"
            "Fshop.wildstar-online.com%2Fproduct%2Fprotobucks -> https://bezgelor.com/shop/protobucks",
        },
        {
            .version = "0.3.3", .key = "replace_7",
            .value = "https://shop.wildstar-online.com/product/signatureMembership -> https://bezgelor.com/shop/me"
            "mbership",
        },
        {
            .version = "0.3.3", .key = "replace_8",
            .value = "https://login.wildstar-online.com/game/sso?authn_token={AUTHNTOKEN}&return_url=https%3A%2F%2"
            "Fpurchase.ncsoft.com%2Fsteam%2Fsubscription%3FsteamId%3D{STEAMID}%26game%3Dwildstar -> https"
            "://bezgelor.com/shop/subscription",
        },
        {
            .version = "0.3.3", .key = "replace_9",
            .value = "https://login.wildstar-online.com/game/sso?authn_token={AUTHNTOKEN}&return_url=https%3A%2F%2"
            "Fpurchase.ncsoft.com%2Fsteam%2Fprotobucks%3FsteamId%3D{STEAMID}%26game%3Dwildstar -> https:/"
            "/bezgelor.com/shop/protobucks",
        },
        {},
    };

const WSModFeature wsmod_url_mapper_feature = {
        .name = "url_mapper",
        .enabled_by_default = true,
        .description = WSMOD_URL_MAPPER_DESCRIPTION,
        .default_settings = WSMOD_URL_MAPPER_DEFAULT_SETTINGS,
        .keys = WSMOD_URL_MAPPER_KEYS,
        .changed_defaults = CHANGED_DEFAULTS,
        .apply = apply,
    };
