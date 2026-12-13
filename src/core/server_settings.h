/* server_settings - applies the "WildStar Custom Server" setting (wsmod/server.ini) at startup. */
#ifndef WSMOD_SERVER_SETTINGS_H
#define WSMOD_SERVER_SETTINGS_H

/* Creates wsmod\server.ini with the defaults if it is missing, reads it, and hooks the game's
 * command line so the client starts against the configured server. A file that exists but cannot be
 * read or parsed, or says enabled = no, leaves the command line untouched. Always logs which. */
void wsmod_server_settings_apply(void);

#endif
