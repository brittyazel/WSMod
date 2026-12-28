// addresses.c - see addresses.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "addresses.h"

#include "../../utils/cmdline.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/// Where crash reports go when there is no place for them: the player's own computer. The game has no way to be told
/// not to send them, and takes its old address for an empty one.
#define NO_CRASH_REPORTS "http://127.0.0.1/errors.php"

/// The server a switch of the command line names, without its port. An IPv6 address has more colons than one and cannot
/// stand in a web address as it is: it is taken for none.
///
/// @param line  The command line.
/// @param name  The switch's name in lower case.
/// @param out   Receives the server's name; empty for none. WSMOD_SERVER_ADDRESS_SIZE bytes.
static void server_after(const wchar_t* line, const wchar_t* name, char* out) {
    out[0] = '\0';
    const wchar_t* word;
    size_t length;
    if (!wsmod_cmdline_find_switch(line, name, &word, &length) || length >= WSMOD_CUSTOM_SERVER_MAX_SERVER) {
        return;
    }
    size_t used = 0;
    while (used < length && word[used] != L':') {
        const wchar_t c = word[used];
        if (c > 0x7e || (!isalnum((int)c) && c != L'.' && c != L'-' && c != L'_')) {
            out[0] = '\0';
            return;
        }
        out[used] = (char)c;
        used++;
    }
    out[used] = '\0';
    for (size_t i = used + 1; i < length; i++) {
        if (word[i] < L'0' || word[i] > L'9') { // not a port
            out[0] = '\0';
            return;
        }
    }
}

/// One address: the one that is set, none, or one on the server.
///
/// @param set     The setting: an address, WSMOD_CUSTOM_SERVER_NONE, or empty.
/// @param server  The server's name; empty for none.
/// @param path    What follows it.
/// @param none    What to give for none.
/// @param out     Receives the address. WSMOD_SERVER_ADDRESS_SIZE bytes.
static void choose(const char* set, const char* server, const char* path, const char* none, char* out) {
    if (strcmp(set, WSMOD_CUSTOM_SERVER_NONE) == 0 || (set[0] == '\0' && server[0] == '\0')) {
        (void)snprintf(out, WSMOD_SERVER_ADDRESS_SIZE, "%s", none);
    }
    else if (set[0] != '\0') {
        (void)snprintf(out, WSMOD_SERVER_ADDRESS_SIZE, "%s", set);
    }
    else {
        (void)snprintf(out, WSMOD_SERVER_ADDRESS_SIZE, "http://%s%s", server, path);
    }
}

/// The servers first, then what is on them. The game puts "data.json" right behind the banners' address.
void wsmod_server_addresses(const WSModCustomServerOptions* options, const wchar_t* line, WSModServerAddresses* out) {
    server_after(line, L"auth", out->auth);
    server_after(line, L"authnc", out->auth_nc);
    if (out->auth_nc[0] == '\0') {
        memcpy(out->auth_nc, out->auth, sizeof out->auth_nc);
    }
    choose(options->banners, out->auth, "/banners/", "", out->banners);
    const size_t length = strlen(out->banners);
    if (length > 0 && out->banners[length - 1] != '/' && length + 1 < sizeof out->banners) {
        out->banners[length] = '/';
        out->banners[length + 1] = '\0';
    }
    choose(options->crash_reports, out->auth, "/errors.php", NO_CRASH_REPORTS, out->crash_reports);
    choose(options->website, out->auth, "/", "", out->website);
}
