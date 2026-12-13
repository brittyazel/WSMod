#include "server_settings.h"

#include "commandline_hook.h"
#include "files.h"
#include "log.h"
#include "server_config.h"

#include <stdlib.h>
#include <string.h>
#include <windows.h>

#define CONFIG_RELATIVE_PATH "wsmod\\server.ini"

/* The file's text: what is on disk, or (creating the file first) the defaults. NULL = do nothing. */
static char *load_or_create(const char *path)
{
    char *text = wsmod_files_read_text(path);
    if (text) return text;

    if (wsmod_files_exists(path)) {
        wsmod_log("server: cannot read %s, command line left as is", CONFIG_RELATIVE_PATH);
        return NULL;
    }

    const char *defaults = wsmod_server_config_default_text();
    if (wsmod_files_create_text(path, defaults))
        wsmod_log("server: created %s with the default server (%s)", CONFIG_RELATIVE_PATH, WSMOD_DEFAULT_SERVER);
    else
        wsmod_log("server: could not create %s, using the built-in defaults", CONFIG_RELATIVE_PATH);

    char *copy = malloc(strlen(defaults) + 1);
    if (copy) strcpy(copy, defaults);
    return copy;
}

/* wsmod_server_settings_apply: the whole Custom Server feature at startup. Gets the file's text
 * (creating the file with the defaults if missing), parses it, and unless it is disabled or
 * invalid, hooks the command line so the client starts against the configured server. */
void wsmod_server_settings_apply(void)
{
    char path[MAX_PATH], error[256], args[WSMOD_MAX_ARGS];
    wchar_t wide_args[WSMOD_MAX_ARGS];
    static WsmodServerConfig config; /* keep off the stack */

    if (!wsmod_files_install_path(CONFIG_RELATIVE_PATH, path, sizeof path)) return;

    /* 1. get the file's text (creating the file on first start) */
    char *text = load_or_create(path);
    if (!text) return;

    bool parsed = wsmod_server_config_parse(text, &config, error, sizeof error);
    free(text);
    if (!parsed) { wsmod_log("server: %s rejected, command line left as is (%s)", CONFIG_RELATIVE_PATH, error); return; }

    /* 2. the user can turn the feature off without deleting the file (it would be recreated) */
    if (!config.enabled) { wsmod_log("server: disabled by enabled = no, command line left as is"); return; }

    /* 3. build the argument string and hand it to the command-line hook (which wants UTF-16) */
    if (!wsmod_server_config_args(&config, args, sizeof args)) {
        wsmod_log("server: arguments too long, command line left as is");
        return;
    }
    if (MultiByteToWideChar(CP_UTF8, 0, args, -1, wide_args, WSMOD_MAX_ARGS) == 0) {
        wsmod_log("server: could not convert the arguments, command line left as is");
        return;
    }
    wsmod_commandline_hook_install(wide_args);
}
