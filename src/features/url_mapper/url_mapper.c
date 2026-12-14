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

#include "../../platform/game_image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"
#include "../../utils/byte_pattern.h"

#include <windows.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

// RVAs from the decompilation of the 2018 client: the row lookup, and the two globals the game adds to a
// row's string value to get an address (a base, 0 in practice, and a limit)
constexpr uint32_t ROW_BY_ID_RVA = 0x22e1c0;
constexpr uint32_t STRING_BASE_RVA = 0xc3fe68;
constexpr uint32_t STRING_LIMIT_RVA = 0xc3fe70;
// how the function starts, so another build is never hooked by mistake
#define ROW_BY_ID_PROLOGUE "40 53 48 83 EC 20 48 8B 05 ?? ?? ?? ?? 8B D9 48 85 C0 74 18"

constexpr size_t ROW_BYTES = 0x60; // the row's size: the table's rows are 0x60 bytes apart
constexpr size_t MAX_STRING_CHARS = 200;

constexpr int MAX_RULES = 12;
constexpr size_t MAX_RULE_TEXT = 256; // the longest address in the game's table is 175 characters
static const char* const KEYS[] = {
        "replace", "replace_2", "replace_3", "replace_4", "replace_5", "replace_6", "replace_7", "replace_8",
        "replace_9", "replace_10", "replace_11", "replace_12", nullptr
    };

/// One replacement: the exact text to look for, and what to put there instead.
typedef struct {
    char from[MAX_RULE_TEXT];
    char to[MAX_RULE_TEXT];
} Rule;

static Rule g_rules[MAX_RULES];
static int g_rule_count;
static uint64_t (*g_real_row_by_id)(uint64_t);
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

/// Overwrites the string at `address` with `to`, keeping the old length by padding with NULs. The caller has
/// already checked that the text there equals `from` and that `to` is not longer.
///
/// @param address  Where the UTF-16 string starts.
/// @param from     The text that is there now.
/// @param to       The new text.
/// @return True if the memory was changed.
static bool overwrite_text(const uint64_t address, const char* from, const char* to) {
    const size_t old_length = strlen(from);
    uint16_t chars[MAX_RULE_TEXT];
    const size_t new_length = strlen(to);
    for (size_t i = 0; i < old_length; i++) {
        chars[i] = i < new_length ? (uint16_t)(unsigned char)to[i] : 0; // NULs pad the unused rest
    }
    return wsmod_memory_write_code((void*)(uintptr_t)address, (const uint8_t*)chars, old_length * sizeof chars[0]);
}

/// Overwrites the text at `address` in the game's image, whose pages may be read-only, with `to`, keeping the old
/// length by padding with NULs. Works for both UTF-16 and ASCII text.
///
/// @param address     Where the string starts.
/// @param old_length  The old text's length in characters.
/// @param to          The new text (ASCII), not longer than the old.
/// @param wide        True for UTF-16 text, false for ASCII.
/// @return True if the memory was changed.
static bool overwrite_image_text(uint8_t* address, const size_t old_length, const char* to, const bool wide) {
    const size_t new_length = strlen(to);
    uint8_t bytes[MAX_RULE_TEXT * 2];
    for (size_t i = 0; i < old_length; i++) {
        const uint8_t c = i < new_length ? (uint8_t)to[i] : 0;
        if (wide) {
            bytes[i * 2] = c;
            bytes[i * 2 + 1] = 0;
        }
        else {
            bytes[i] = c;
        }
    }
    return wsmod_memory_write_code(address, bytes, old_length * (wide ? 2 : 1));
}

/// Searches one section for the exact text, as a whole NUL-terminated string that is also preceded by a NUL, and
/// overwrites each match.
///
/// @param section  Start of the section.
/// @param size     Size of the section, in bytes.
/// @param rule     The rule to apply.
/// @param wide     True to look for UTF-16 text, false for ASCII.
/// @return How many strings were replaced.
static int replace_in_section(uint8_t* section, const size_t size, const Rule* rule, const bool wide) {
    const size_t length = strlen(rule->from);
    const size_t unit = wide ? 2 : 1;
    const size_t span = (length + 1) * unit; // the text and its terminator
    uint8_t pattern[(MAX_RULE_TEXT + 1) * 2] = {};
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
        if (preceded_by_nul && overwrite_image_text(section + at, length, rule->to, wide)) {
            replaced++;
        }
    }
    return replaced;
}

/// Applies every rule to the game's image: each section that is not code is searched for the rule's text.
static void replace_in_image() {
    const uint8_t* base = (const uint8_t*)wsmod_game_image_base();
    const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)(base + ((const IMAGE_DOS_HEADER*)base)->e_lfanew);
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (int r = 0; r < g_rule_count; r++) {
        int replaced = 0;
        for (WORD s = 0; s < nt->FileHeader.NumberOfSections; s++) {
            if (section[s].Characteristics & IMAGE_SCN_MEM_EXECUTE) {
                continue;
            }
            uint8_t* start = (uint8_t*)(base + section[s].VirtualAddress);
            const size_t size = section[s].Misc.VirtualSize;
            replaced += replace_in_section(start, size, &g_rules[r], true);
            replaced += replace_in_section(start, size, &g_rules[r], false);
        }
        if (replaced > 0) {
            wsmod_log("url_mapper: replaced \"%s\" with \"%s\" in the game's image (%d place%s)", g_rules[r].from,
                      g_rules[r].to, replaced, replaced == 1 ? "" : "s");
        }
    }
}

/// Applies the first rule whose `from` equals `text`.
///
/// @param address  Where the string starts.
/// @param text     The string's current text.
static void apply_rules(const uint64_t address, const char* text) {
    for (int r = 0; r < g_rule_count; r++) {
        if (!strcmp(text, g_rules[r].from)) {
            if (overwrite_text(address, g_rules[r].from, g_rules[r].to)) {
                wsmod_log("url_mapper: replaced \"%s\" with \"%s\" in the row", g_rules[r].from, g_rules[r].to);
            }
            else {
                wsmod_log("url_mapper: could not write the replacement for \"%s\"", g_rules[r].from);
            }
            return;
        }
    }
}

/// Logs the row's address and every string its words point at.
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

/// Reads the replace rules ("old text -> new text") from the settings.
///
/// @param settings  The [url_mapper] section.
/// @param error     Receives a one-line message on failure.
/// @param size      Size of `error`, in bytes.
/// @return False if a rule is malformed or its new text is longer than the old text.
static bool read_rules(const WSModIniSection* settings, char* error, const size_t size) {
    for (int r = 0; r < MAX_RULES; r++) {
        unsigned line = 0;
        const char* text = wsmod_ini_section_get(settings, KEYS[r], &line);
        if (!text) {
            continue;
        }
        const char* arrow = strstr(text, " -> ");
        const size_t from_length = arrow ? (size_t)(arrow - text) : 0;
        const char* to = arrow ? arrow + 4 : "";
        const size_t to_length = strlen(to);
        if (!arrow || from_length == 0 || to_length == 0 || from_length >= MAX_RULE_TEXT ||
            to_length >= MAX_RULE_TEXT) {
            snprintf(error, size, "line %u: %s: expected old text -> new text, each 1 to %u characters", line,
                     KEYS[r], (unsigned)(MAX_RULE_TEXT - 1));
            return false;
        }
        if (to_length > from_length) {
            snprintf(error, size, "line %u: %s: the new text is %u characters, longer than the old text (%u); "
                     "it has to fit in the same space", line, KEYS[r], (unsigned)to_length, (unsigned)from_length);
            return false;
        }
        memcpy(g_rules[g_rule_count].from, text, from_length);
        g_rules[g_rule_count].from[from_length] = '\0';
        memcpy(g_rules[g_rule_count].to, to, to_length + 1);
        g_rule_count++;
    }
    return true;
}

/// Reads the settings, checks the function's first bytes, then hooks it.
///
/// @param settings  The [url_mapper] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    char error[240];
    if (!read_rules(settings, error, sizeof error)) {
        wsmod_log("url_mapper: [url_mapper] rejected, nothing changed (%s)", error);
        return;
    }
    replace_in_image();
    WSModBytePattern expected;
    const void* actual = wsmod_game_image_rva_to_ptr(ROW_BY_ID_RVA, sizeof expected.bytes);
    if (!wsmod_byte_pattern_parse(ROW_BY_ID_PROLOGUE, &expected) || !actual ||
        !wsmod_byte_pattern_match(&expected, actual)) {
        wsmod_log("url_mapper: the row lookup is not where this build expects, nothing hooked");
        return;
    }
    if (!wsmod_hook_install(ROW_BY_ID_RVA, (void*)row_by_id_detour, (void**)&g_real_row_by_id)) {
        wsmod_log("url_mapper: hook failed, nothing changed");
        return;
    }
    wsmod_log("url_mapper: watching the realm data center row (%d replace rules)", g_rule_count);
}

const WSModFeature wsmod_url_mapper_feature = {
        .name = "url_mapper",
        .enabled_by_default = true,
        .description =
        "# The client takes its web addresses from its RealmDataCenter table and from its own image, and the\n"
        "# ones it ships with belong to a service that no longer exists. These rules point them at Bezgelor.\n"
        "# Up to twelve rules: replace, replace_2 ... replace_12, each \"old text -> new text\". The old text has to\n"
        "# match a whole string exactly, and the new text can be shorter but not longer.\n",
        .default_settings =
        "# the store banner host (the dead host that also made the game hang on exit)\n"
        "replace = http://static.wildstar-online.com/banners/ -> http://bezgelor.com/banners/\n"
        "# where crash reports are sent (a placeholder: the real address is still to be agreed with Bezgelor)\n"
        "replace_2 = http://crash.na.wildstar-online.com/errors.php -> http://bezgelor.com/errors.php\n"
        "# the login and gateway hosts in the realm data center table\n"
        "replace_3 = auth.na.wildstar-online.com -> bezgelor.com\n"
        "replace_4 = cligate.ncsoft.com -> bezgelor.com\n"
        "# the patcher host the game uses when it is not given /patcher\n"
        "replace_5 = wildstar.patcher.ncsoft.com -> bezgelor.com\n"
        "# the shop and sign-in links the game opens in a browser (placeholder pages, still to be agreed with Bezgelor)\n"
        "replace_6 = https://login.wildstar-online.com/game/sso?authn_token={AUTHNTOKEN}&return_url=https%3A%2F%2Fshop.wildstar-online.com%2Fproduct%2Fprotobucks -> https://bezgelor.com/shop/protobucks\n"
        "replace_7 = https://shop.wildstar-online.com/product/signatureMembership -> https://bezgelor.com/shop/membership\n"
        "replace_8 = https://login.wildstar-online.com/game/sso?authn_token={AUTHNTOKEN}&return_url=https%3A%2F%2Fpurchase.ncsoft.com%2Fsteam%2Fsubscription%3FsteamId%3D{STEAMID}%26game%3Dwildstar -> https://bezgelor.com/shop/subscription\n"
        "replace_9 = https://login.wildstar-online.com/game/sso?authn_token={AUTHNTOKEN}&return_url=https%3A%2F%2Fpurchase.ncsoft.com%2Fsteam%2Fprotobucks%3FsteamId%3D{STEAMID}%26game%3Dwildstar -> https://bezgelor.com/shop/protobucks\n",
        .keys = KEYS,
        .apply = apply,
    };
