// options - the custom_server feature's settings: the [custom_server] section of wsmod/settings.ini (the
// "WildStar Custom Server" setting). Pure C (host-testable).
//
// It is the one place for all a server has to provide: what the game takes on its command line (auth, auth_nc, patcher,
// language, settings_folder, realm_data_center_id), and the web addresses it has of its own (banners, crash_reports,
// website; see addresses.h). `auth` alone is enough: what is left empty follows from it. The generated client arguments
// are the ones the Bezgelor Linux docs give:
//   /auth A /authNc N /lang L /patcher P /SettingsKey K /realmDataCenterId I
//
// Unset keys keep the defaults, so an empty section means "Bezgelor". (`enabled = no` is different: it switches the
// whole feature off, which every feature supports, and is handled before this code runs.)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_CUSTOM_SERVER_OPTIONS_H
#define WSMOD_CUSTOM_SERVER_OPTIONS_H

#include "../../utils/ini.h"

#include <stddef.h>

/// The server used when settings.ini does not name one.
#define WSMOD_CUSTOM_SERVER_DEFAULT_SERVER   "bezgelor.com"
/// The language used when settings.ini does not name one.
#define WSMOD_CUSTOM_SERVER_DEFAULT_LANGUAGE "en"
/// The realm data center used when settings.ini does not name one.
#define WSMOD_CUSTOM_SERVER_DEFAULT_REALM_DATA_CENTER_ID "9"
/// The settings folder used when settings.ini does not name one.
#define WSMOD_CUSTOM_SERVER_DEFAULT_SETTINGS_FOLDER "WildStar"
/// What an address is set to for none.
#define WSMOD_CUSTOM_SERVER_NONE "none"

/// Longest server name, including the terminator.
constexpr int WSMOD_CUSTOM_SERVER_MAX_SERVER = 254;
/// Longest language code, including the terminator.
constexpr int WSMOD_CUSTOM_SERVER_MAX_LANG = 9;
/// Longest settings folder, including the terminator.
constexpr int WSMOD_CUSTOM_SERVER_MAX_SETTINGS_FOLDER = 32;
/// Longest web address, including the terminator.
constexpr int WSMOD_CUSTOM_SERVER_MAX_ADDRESS = 256;
/// Longest data center id, including the terminator (4 digits, so 0 to 9999).
constexpr int WSMOD_CUSTOM_SERVER_MAX_DATA_CENTER_ID = 5;
/// Longest client argument string, including the terminator.
constexpr int WSMOD_CUSTOM_SERVER_MAX_ARGS = 1024;

/// The keys of the [custom_server] section, ending with a nullptr.
extern const char* const WSMOD_CUSTOM_SERVER_KEYS[];

/// The settings read from the [custom_server] section.
typedef struct {
    char auth[WSMOD_CUSTOM_SERVER_MAX_SERVER]; ///< The /auth host.
    char auth_nc[WSMOD_CUSTOM_SERVER_MAX_SERVER]; ///< The /authNc host; `auth` if it was left empty.
    char patcher[WSMOD_CUSTOM_SERVER_MAX_SERVER]; ///< The /patcher host; the same.
    char banners[WSMOD_CUSTOM_SERVER_MAX_ADDRESS]; ///< An address, WSMOD_CUSTOM_SERVER_NONE, or empty: on the server.
    char crash_reports[WSMOD_CUSTOM_SERVER_MAX_ADDRESS]; ///< The same.
    char website[WSMOD_CUSTOM_SERVER_MAX_ADDRESS]; ///< The same.
    char settings_folder[WSMOD_CUSTOM_SERVER_MAX_SETTINGS_FOLDER]; ///< The /SettingsKey value.
    char language[WSMOD_CUSTOM_SERVER_MAX_LANG]; ///< The client language code.
    char realm_data_center_id[WSMOD_CUSTOM_SERVER_MAX_DATA_CENTER_ID]; ///< The realm data center id.
    char custom_args[WSMOD_CUSTOM_SERVER_MAX_ARGS]; ///< Arguments that count before the fields above.
    bool debug_dump_errors; ///< Reports of errors the game goes on after have the dump of its memory too.
} WSModCustomServerOptions;

/// The comment written above the [custom_server] line in a new settings.ini.
#define WSMOD_CUSTOM_SERVER_DESCRIPTION \
    "# The server you play on. To join another one it is enough to change auth: what is empty follows from it.\n" \
    "# What you give the game yourself as you start it counts before this: with /auth host you join that server, and\n" \
    "# what that line lacks is still taken from here.\n"

/// The text of the [custom_server] section for a new settings.ini, without the [custom_server] line. It reads back
/// as the defaults above; a test checks that.
#define WSMOD_CUSTOM_SERVER_DEFAULT_SETTINGS \
    "# the login server: a name or an address, with :port if it needs one\n" \
    "auth = " WSMOD_CUSTOM_SERVER_DEFAULT_SERVER "\n" \
    "# the second login server (NCSoft's), if it is another one (empty: the same as auth)\n" \
    "auth_nc =\n" \
    "# the patch server, if it is another one (empty: the same as auth); the game only tests its connection\n" \
    "patcher =\n" \
    "# the store's banners, which the login screen asks for: the folder with data.json in it (empty:\n" \
    "# http://<auth>/banners/; none: the game asks for none). It has to start with http://\n" \
    "banners =\n" \
    "# where the game sends a report when it crashes or finds an error (empty: http://<auth>/errors.php; none:\n" \
    "# nowhere). A report holds your Windows user name, your computer's name, the command line (with a /password\n" \
    "# given there), a dump of the game's memory, and its log, and is not encrypted. It has to start with http://\n" \
    "crash_reports =\n" \
    "# the page that a few buttons in the store and at the login open in your browser (empty: http://<auth>/; none:\n" \
    "# they open nothing)\n" \
    "website =\n" \
    "# the language: en, de, or fr. If its files are not installed, the game starts in one whose files are\n" \
    "language = " WSMOD_CUSTOM_SERVER_DEFAULT_LANGUAGE "\n" \
    "# the folder for your own settings, key bindings, macros, and addons, in AppData\\Roaming\\NCSOFT. Another\n" \
    "# name, such as Test, gives you a second set of them (WildStar_Test), empty at first: for a second server\n" \
    "settings_folder = " WSMOD_CUSTOM_SERVER_DEFAULT_SETTINGS_FOLDER "\n" \
    "# which row of the game's own table of servers it starts from (you hardly ever need another)\n" \
    "realm_data_center_id = " WSMOD_CUSTOM_SERVER_DEFAULT_REALM_DATA_CENTER_ID "\n" \
    "\n" \
    "# for special cases: arguments for the game as you would type them, e.g. /NoSound. They count before the keys\n" \
    "# above, and what they lack is still taken from there: with /auth example.org you join that server\n" \
    "custom_args =\n"

/// The section of diagnostics.ini: the debugging key.
#define WSMOD_CUSTOM_SERVER_DIAGNOSTICS_SETTINGS \
    "# yes = the report of an error that the game goes on after has a dump of its memory, as a crash's always has. The\n" \
    "# game stands still for up to half a second as it writes one\n" \
    "debug_dump_errors = no\n"

/// Call with the feature's section to get the settings. Unset keys keep their defaults, so an empty section
/// means the default server; an unknown key or a bad value returns false with a one-line reason naming the line. Only a
/// bad debug_dump_errors does not: it stays off, and the reason is there though this returns true.
///
/// @param section   The [custom_server] section.
/// @param out       Receives the settings.
/// @param err       Receives a one-line message if there is a mistake, else an empty one.
/// @param err_size  Size of `err`, in bytes.
/// @return False if the section has a mistake, other than in debug_dump_errors.
[[nodiscard]] bool wsmod_custom_server_options_read(const WSModIniSection* section, WSModCustomServerOptions* out,
                                                    char* err, size_t err_size);

/// Call to get the argument string made from the settings, without `custom_args`. It fails only if the result does not
/// fit.
///
/// @param config    The settings.
/// @param out       Receives the argument string.
/// @param out_size  Size of `out`, in bytes.
/// @return False if it does not fit.
[[nodiscard]] bool wsmod_custom_server_args(const WSModCustomServerOptions* config, char* out, size_t out_size);

#endif
