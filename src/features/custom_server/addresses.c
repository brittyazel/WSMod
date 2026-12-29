// addresses.c - see addresses.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "addresses.h"

#include "../../utils/cmdline.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/// The server a command line names, without its port. An IPv6 address has more colons than one and cannot
/// stand in a web address as it is: it is taken for none.
///
/// @param line  The command line.
/// @param out   Receives the server's name; empty for none. WSMOD_SERVER_ADDRESS_SIZE bytes.
static void server_of(const wchar_t* line, char* out) {
    out[0] = '\0';
    const wchar_t* word;
    size_t length;
    if (!wsmod_cmdline_find_switch(line, L"auth", &word, &length) || length >= WSMOD_CUSTOM_SERVER_MAX_SERVER) {
        return;
    }
    size_t used = 0;
    while (used < length && word[used] != L':') {
        const wchar_t letter = word[used];
        const bool in_ascii = letter <= 0x7e; // isalnum is for no others
        const bool in_names = letter == L'.' || letter == L'-' || letter == L'_';
        if (!in_ascii || (!isalnum((int)letter) && !in_names)) {
            out[0] = '\0';
            return;
        }
        out[used] = (char)letter;
        used++;
    }
    out[used] = '\0';
    for (size_t i = used + 1; i < length; i++) {
        if (word[i] < L'0' || word[i] > L'9') {
            // not a port
            out[0] = '\0';
            return;
        }
    }
}

/// One address: the one that is set, one on the server, or an empty text for none.
///
/// @param set     The setting: an address, WSMOD_CUSTOM_SERVER_NONE, or empty.
/// @param server  The server's name; empty for none.
/// @param path    What follows it.
/// @param out     Receives the address. WSMOD_SERVER_ADDRESS_SIZE bytes.
static void choose(const char* set, const char* server, const char* path, char* out) {
    if (strcmp(set, WSMOD_CUSTOM_SERVER_NONE) == 0 || (set[0] == '\0' && server[0] == '\0')) {
        out[0] = '\0';
    }
    else if (set[0] != '\0') {
        (void)snprintf(out, WSMOD_SERVER_ADDRESS_SIZE, "%s", set);
    }
    else {
        (void)snprintf(out, WSMOD_SERVER_ADDRESS_SIZE, "http://%s%s", server, path);
    }
}

/// The server first, then what is on it. The game puts "data.json" right behind the banners' address.
void wsmod_server_addresses(const WSModCustomServerOptions* options, const wchar_t* line, WSModServerAddresses* out) {
    server_of(line, out->auth);
    choose(options->banners, out->auth, "/banners/", out->banners);
    const size_t length = strlen(out->banners);
    if (length > 0 && out->banners[length - 1] != '/' && length + 1 < sizeof out->banners) {
        out->banners[length] = '/';
        out->banners[length + 1] = '\0';
    }
    choose(options->crash_reports, out->auth, "/errors.php", out->crash_reports);
    choose(options->website, out->auth, "/", out->website);
}
