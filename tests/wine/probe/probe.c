// probe - a stand-in for the game used by the Wine integration test.
// It imports VERSION.dll statically (like WildStar64.exe) so the proxy loads, and has
// a tiny function the test's example mod hooks by RVA.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include <stdio.h>
#include <windows.h>
#include <shellapi.h>

/// The target of the example mod's hook. The volatile local keeps the body longer than 5 bytes, which an inline hook
/// needs.
///
/// @param first   The first number.
/// @param second  The second number.
/// @return Their sum.
[[gnu::noinline, gnu::used]] static int probe_add(const int first, const int second) {
    volatile int sum = first;
    sum += second;
    return sum;
}

/// Calls GetFileVersionInfoSizeW, which goes through the proxy; calls probe_add through a volatile pointer (so the
/// compiler cannot fold the result away) and prints it; then prints the command line the way
/// the game reads it: argv[0] is its first word.
///
/// @return 0.
int main() {
    DWORD handle;
    GetFileVersionInfoSizeW(L"C:\\windows\\system32\\kernel32.dll", &handle); // goes through the proxy

    // call through volatile pointers so the compiler cannot fold the results
    int (*volatile add)(int, int) = probe_add;

    printf("add=%d\n", add(2, 3));

    // read the command line the way WildStar64.exe does: argv[0] is the first word, not a program name
    int argc = 0;
    const LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    printf("argv0=%ls\nargv1=%ls\n", argc > 0 ? argv[0] : L"", argc > 1 ? argv[1] : L"");
    printf("args=");
    for (int i = 0; i < argc; i++) {
        printf("%s%ls", i ? " " : "", argv[i]);
    }
    printf("\n");
    return 0;
}
