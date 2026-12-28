// game_addresses.c - see game_addresses.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "game_addresses.h"

#include "../../platform/clock.h"
#include "../../platform/dialog.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"
#include "../../platform/process.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/// FUN_14022e1c0: looks a row of the RealmDataCenter table up.
///
/// @param id  The row's id.
/// @return Where the row is; 0 if there is none.
typedef uint64_t RowById(uint64_t id);
static constexpr uint32_t ROW_BY_ID_RVA = 0x22e1c0;
#define ROW_BY_ID_START "40 53 48 83 EC 20 48 8B 05 ?? ?? ?? ?? 8B D9 48 85 C0 74 18"
static RowById row_by_id_detour;
static RowById* g_real_row_by_id;

/// FUN_140018e60 and FUN_140019180: ask for the token with which the account's page, or the offer of the Signature
/// membership, is opened once it has come (the store's scripts call them, as RedirectToAccountSettings and
/// RedirectToSignatureOffer).
typedef void AskForPage();
static constexpr uint32_t ASK_FOR_ACCOUNT_RVA = 0x18e60;
#define ASK_FOR_ACCOUNT_START "48 83 EC 28 48 8B 0D 15 E2 C4 00 48 85 C9 74 6A 48 83 3D D0 E3 C4 00 00 75 60"
static constexpr uint32_t ASK_FOR_OFFER_RVA = 0x19180;
#define ASK_FOR_OFFER_START "48 83 EC 28 48 8B 0D F5 DE C4 00 48 85 C9 74 6A 48 83 3D B0 E0 C4 00 00 75 60"
static AskForPage ask_for_page_detour;
static AskForPage* g_real_ask_for_account; ///< Neither is called: MinHook wants a place for them.
static AskForPage* g_real_ask_for_offer;

/// FUN_140195100: opens a page in the player's browser.
///
/// @param address  Its address.
/// @return An HRESULT.
typedef int32_t OpenPage(const uint16_t* address);
static constexpr uint32_t OPEN_PAGE_RVA = 0x195100;
#define OPEN_PAGE_START "40 53 48 83 EC 30 48 8B D9 48 85 C9 75 0B B8 57 00 07 80 48 83 C4 30 5B C3 33 C9 FF 15"
static OpenPage* g_open_page;
/// The store calls twice for one click. The game's own way took no notice of the second while the first waited for its
/// token; ours takes none so soon after the first.
static constexpr double ONE_CLICK_MS = 1000.0;
static int64_t g_opened_at; ///< When the page was last opened (wsmod_clock_ticks); 0: not yet.

/// The game adds the first to a text's place in the row, if that is not 0 and not over the second (0 and all ones, in
/// practice: a plain pointer).
static constexpr uint32_t TEXT_BASE_RVA = 0xc3fe68;
static constexpr uint32_t TEXT_LIMIT_RVA = 0xc3fe70;

/// In FUN_140192440, which sends a crash report: whether the place for another address is empty, and the choice. The
/// numbers in it say where that place and the program's own address are.
static constexpr uint32_t CHOICE_RVA = 0x192dc0;
static constexpr uint8_t CHOICE_BYTES[] = {
        0x66, 0x44, 0x39, 0x35, 0xf8, 0x58, 0xaf, 0x00, // cmp word ptr [0xc886c0], r14w
        0x48, 0x8d, 0x05, 0x51, 0xff, 0x8a, 0x00, // lea rax, [the program's]
        0x48, 0x8d, 0x15, 0xea, 0x58, 0xaf, 0x00, // lea rdx, [0xc886c0]
    };
/// That place: UTF-16. The next thing the game keeps is 0x800 bytes on.
static constexpr uint32_t CRASH_ADDRESS_RVA = 0xc886c0;

/// In the same function: the look at the flag for sending no reports, which is before that.
static constexpr uint32_t FLAG_TEST_RVA = 0x192b99;
static constexpr uint8_t FLAG_TEST_BYTES[] = {
        0x0f, 0xb6, 0x05, 0x84, 0x0b, 0xad, 0x00, // movzx eax, byte ptr [0xc63724]
        0x48, 0x8b, 0x5d, 0xa8, // mov rbx, [rbp - 0x58]
        0xf6, 0xd0, // not al
    };
/// The flags for crash reports, a byte of them. The game itself only ever adds the first (/fulldump).
static constexpr uint32_t CRASH_FLAGS_RVA = 0xc63724;
static constexpr uint8_t CRASH_FLAG_NOT_SENT = 2;

/// A text as the game has it.
typedef uint16_t GameText[WSMOD_SERVER_ADDRESS_SIZE];
static_assert(sizeof(GameText) <= 0x800, "it has to fit where the game looks for a crash report's address");

static GameText g_auth;
static GameText g_auth_nc;
static GameText g_banners;
static GameText g_website;
static GameText g_nothing; ///< Always empty.

/// What the row has where.
static const struct {
    size_t offset;
    const uint16_t* text;
    bool may_be_empty; ///< Else an empty text leaves the row's own.
} PLACES[] = {
        {.offset = 0x18, .text = g_auth},
        {.offset = 0x20, .text = g_auth_nc},
        {.offset = 0x28, .text = g_website, .may_be_empty = true}, // the account's page; the login's help
        {.offset = 0x30, .text = g_website, .may_be_empty = true}, // the offer of the Signature membership
        {.offset = 0x48, .text = g_nothing, .may_be_empty = true}, // the same two for Steam, which starts it no more
        {.offset = 0x50, .text = g_nothing, .may_be_empty = true},
        {.offset = 0x58, .text = g_banners, .may_be_empty = true},
    };

static uint64_t g_row_done; ///< The row that has them.

/// Writes a text as the game has it, and zeros behind it.
///
/// @param from  The text (ASCII).
/// @param to    Receives it.
static void widen(const char* from, GameText to) {
    memset(to, 0, sizeof(GameText));
    for (size_t i = 0; from[i] != '\0' && i < WSMOD_SERVER_ADDRESS_SIZE - 1; i++) {
        to[i] = (uint8_t)from[i];
    }
}

/// Reads one of the game's 64-bit globals.
///
/// @param rva    Where it is.
/// @param value  Receives it.
/// @return False if it cannot be read.
static bool read_global(const uint32_t rva, uint64_t* value) {
    const void* at = wsmod_game_image_rva_to_ptr(rva, sizeof *value);
    return at && wsmod_memory_read((uint64_t)(uintptr_t)at, value, sizeof *value);
}

/// Points a row's addresses at ours.
///
/// @param row  Where the row is.
/// @return False if one could not be: it stays as it was.
static bool point_row(const uint64_t row) {
    uint64_t base;
    uint64_t limit;
    if (!read_global(TEXT_BASE_RVA, &base) || !read_global(TEXT_LIMIT_RVA, &limit)) {
        return false;
    }
    bool done = true;
    for (size_t i = 0; i < sizeof PLACES / sizeof PLACES[0]; i++) {
        if (PLACES[i].text[0] == 0 && !PLACES[i].may_be_empty) {
            continue;
        }
        const uint64_t place = (uint64_t)(uintptr_t)PLACES[i].text - base;
        void* at = (void*)(uintptr_t)(row + PLACES[i].offset);
        const bool can_be_told = place != 0 && place <= limit;
        done = can_be_told && wsmod_memory_write_code(at, (const uint8_t*)&place, sizeof place) && done;
    }
    return done;
}

/// Tells the player that the game's table has no such row, and ends the game, before its own error.
///
/// @param id  The row's id.
static void tell_no_row(const uint64_t id) {
    char text[320];
    (void)snprintf(text, sizeof text,
                   "The game has no row %llu in its own table of servers, so it cannot start.\n\nSet "
                   "realm_data_center_id = 9 under [custom_server] in wsmod\\settings.ini. If you give the game a "
                   "/realmDataCenterId yourself, in custom_args or as you start it, put it right there.",
                   (unsigned long long)id);
    wsmod_dialog_show(text);
    wsmod_process_end();
}

/// Replacement for FUN_14022e1c0 (see RowById): the row has our addresses before the game sees it. Its one caller asks
/// for the row of /realmDataCenterId, and ends the game by itself if the line has none.
///
/// @param id  Passed on.
/// @return The row.
static uint64_t row_by_id_detour(const uint64_t id) {
    const uint64_t row = g_real_row_by_id(id);
    if (!row) {
        tell_no_row(id & UINT32_MAX);
    }
    if (row != g_row_done) {
        g_row_done = row;
        const bool done = point_row(row);
        wsmod_log("custom_server: %s of the server's addresses are in the game's table (row %llu)",
                  done ? "all" : "not all", (unsigned long long)id);
    }
    return row;
}

/// Replacement for FUN_140018e60 and FUN_140019180 (see AskForPage): opens the website, if there is one.
static void ask_for_page_detour() {
    const int64_t now = wsmod_clock_ticks();
    const bool same_click = g_opened_at != 0 && wsmod_clock_ms(now - g_opened_at) < ONE_CLICK_MS;
    if (g_website[0] != 0 && !same_click) {
        g_opened_at = now;
        const int32_t result = g_open_page(g_website);
        wsmod_log("custom_server: a button of the store opens the website (0x%x)", (unsigned)result);
    }
}

/// Has the store's two buttons open the website.
///
/// @return False if the game's code is not the build this knows: they ask for their token as before.
static bool open_pages_at_once() {
    g_open_page = (OpenPage*)wsmod_game_image_rva_to_ptr(OPEN_PAGE_RVA, 1);
    if (!g_open_page || !wsmod_game_image_matches_pattern(OPEN_PAGE_RVA, OPEN_PAGE_START) ||
        !wsmod_game_image_matches_pattern(ASK_FOR_ACCOUNT_RVA, ASK_FOR_ACCOUNT_START) ||
        !wsmod_game_image_matches_pattern(ASK_FOR_OFFER_RVA, ASK_FOR_OFFER_START)) {
        return false;
    }
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, ASK_FOR_ACCOUNT_RVA, (void*)ask_for_page_detour, (void**)&g_real_ask_for_account);
    wsmod_hook_list_add(&hooks, ASK_FOR_OFFER_RVA, (void*)ask_for_page_detour, (void**)&g_real_ask_for_offer);
    return wsmod_hook_list_install(&hooks, "custom_server");
}

/// Has the game send its crash reports to an address, or nowhere.
///
/// @param address  The address; empty for nowhere.
/// @return False if the game's code is not the build this knows: they go where they did.
static bool send_crash_reports_to(const char* address) {
    if (address[0] == '\0') {
        void* at = wsmod_game_image_rva_to_ptr(CRASH_FLAGS_RVA, 1);
        uint8_t flags;
        if (!at || !wsmod_game_image_matches(FLAG_TEST_RVA, FLAG_TEST_BYTES, sizeof FLAG_TEST_BYTES) ||
            !wsmod_memory_read((uint64_t)(uintptr_t)at, &flags, sizeof flags)) {
            return false;
        }
        flags |= CRASH_FLAG_NOT_SENT;
        return wsmod_memory_write_code(at, &flags, sizeof flags);
    }
    static GameText text;
    widen(address, text);
    void* at = wsmod_game_image_rva_to_ptr(CRASH_ADDRESS_RVA, sizeof text);
    return at && wsmod_game_image_matches(CHOICE_RVA, CHOICE_BYTES, sizeof CHOICE_BYTES) &&
        wsmod_memory_write_code(at, (const uint8_t*)text, sizeof text);
}

/// The crash reports, at once; the other addresses as the game looks its row up.
void wsmod_game_addresses_give(const WSModServerAddresses* addresses) {
    widen(addresses->auth, g_auth);
    widen(addresses->auth_nc, g_auth_nc);
    widen(addresses->banners, g_banners);
    widen(addresses->website, g_website);

    if (!send_crash_reports_to(addresses->crash_reports)) {
        wsmod_log("custom_server: the code that sends crash reports is not the build this knows, they go "
                  "where they did");
    }
    if (!wsmod_game_image_matches_pattern(ROW_BY_ID_RVA, ROW_BY_ID_START) ||
        !wsmod_hook_install(ROW_BY_ID_RVA, (void*)row_by_id_detour, (void**)&g_real_row_by_id)) {
        wsmod_log("custom_server: the code that looks the servers up is not the build this knows, the game keeps its "
                  "own addresses for banners and pages");
    }
    if (!open_pages_at_once()) {
        wsmod_log("custom_server: the code of the store's buttons is not the build this knows, they open nothing");
    }
}
