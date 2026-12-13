/*
 * probe - a stand-in for the game used by the Wine integration test.
 * It imports VERSION.dll statically (like WildStar64.exe) so the proxy loads, and has
 * three tiny functions the test patches / hooks by RVA.
 *
 * SPDX-License-Identifier: MIT
 * Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.
 */

#include <stdio.h>
#include <windows.h>
#include <shellapi.h>

/* probe_value: returns 41. The test patches its bytes so that it returns 42. */
__attribute__((noinline, used)) int probe_value(void)           { return 41; }
/* probe_value_untouched: returns 7. A deliberately wrong patch targets it and must be refused. */
__attribute__((noinline, used)) int probe_value_untouched(void) { return 7; }
/* probe_add: the target of the example mod's hook. The volatile local keeps the body longer than 5
 * bytes, which an inline hook needs. */
__attribute__((noinline, used)) int probe_add(int a, int b)
{
    volatile int sum = a;
    sum += b;
    return sum;
}

/* main: calls the three functions through volatile pointers (so the compiler cannot fold the
 * results away), then prints the command line the way the game reads it: argv[0] is its first word. */
int main(void)
{
    DWORD handle;
    GetFileVersionInfoSizeW(L"C:\\windows\\system32\\kernel32.dll", &handle); /* goes through the proxy */

    /* call through volatile pointers so the compiler cannot fold the results */
    int (*volatile value)(void)     = probe_value;
    int (*volatile untouched)(void) = probe_value_untouched;
    int (*volatile add)(int, int)   = probe_add;

    printf("value=%d\nuntouched=%d\nadd=%d\n", value(), untouched(), add(2, 3));

    /* read the command line the way WildStar64.exe does: argv[0] is the first word, not a program name */
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    printf("argv0=%ls\nargv1=%ls\n", argc > 0 ? argv[0] : L"", argc > 1 ? argv[1] : L"");
    printf("args=");
    for (int i = 0; i < argc; i++) printf("%s%ls", i ? " " : "", argv[i]);
    printf("\n");
    return 0;
}
