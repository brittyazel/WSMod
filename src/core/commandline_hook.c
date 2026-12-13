#include "commandline_hook.h"

#include "cmdline.h"
#include "hook.h"
#include "image.h"
#include "log.h"

#include <windows.h>

#define MAX_COMMAND_LINE 2048 /* Windows' own limit is 32767; the game's arguments are far shorter */

static LPWSTR (WINAPI *g_real_get_command_line)(void);
static wchar_t g_rewritten[MAX_COMMAND_LINE]; /* built once, so the pointer we return stays valid */

/* get_command_line_detour: replacement for kernel32!GetCommandLineW. The game gets the rewritten
 * line, every other caller (Windows, other DLLs) still gets the real one. */
static LPWSTR WINAPI get_command_line_detour(void)
{
    /* The return address tells us who is asking. Only the game itself gets the rewritten line. */
    return wsmod_image_contains(__builtin_return_address(0)) ? g_rewritten : g_real_get_command_line();
}

/* wsmod_commandline_hook_install: builds the rewritten line from the process's real command line,
 * then hooks GetCommandLineW. Returns false, leaving the command line untouched, if the result
 * does not fit or the hook cannot be installed. */
bool wsmod_commandline_hook_install(const wchar_t *wanted_args)
{
    /* build the new line now, from the real one, before the hook exists */
    if (!wsmod_cmdline_rewrite(GetCommandLineW(), wanted_args, g_rewritten, MAX_COMMAND_LINE)) {
        wsmod_log("server: command line too long, left unchanged");
        return false;
    }
    if (!wsmod_hook_install_api(L"kernel32.dll", "GetCommandLineW",
                                (void *)get_command_line_detour, (void **)&g_real_get_command_line))
        return false;

    wsmod_log("server: the game will see command line: %ls", g_rewritten);
    return true;
}
