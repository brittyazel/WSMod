/*
 * server_settings.h - the Custom Server setting at startup
 *
 * Applies the "WildStar Custom Server" setting: normal command-line arguments always work, and
 * wsmod/server.ini (Bezgelor by default) supplies them when none were given.
 *
 * SPDX-License-Identifier: MIT
 * Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.
 */

#ifndef WSMOD_SERVER_SETTINGS_H
#define WSMOD_SERVER_SETTINGS_H

/* Makes the client start against a server. Two parts: normal command-line arguments always work
 * (a program name in front of /auth is dropped), and when none were given, wsmod\server.ini (created
 * with the Bezgelor defaults if missing) supplies them. An unreadable or invalid file, or
 * enabled = no, only switches off the supplying. Always logs what it did. */
void wsmod_server_settings_apply(void);

#endif
