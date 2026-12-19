// probe - a stand-in for the game used by the Wine integration test.
// It imports VERSION.dll statically (like WildStar64.exe) so the proxy loads, and has
// three tiny functions the test patches / hooks by RVA.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include <stdio.h>
#include <windows.h>
#include <shellapi.h>

/// Returns 41. The Wine test's patches.ini patches its bytes so that it returns 42.
///
/// @return 41, or 42 once patched.
[[gnu::noinline, gnu::used]] static int probe_value() {
    return 41;
}

/// Returns 7. The Wine test's patches.ini targets it with deliberately wrong `expect` bytes, which must be refused.
///
/// @return 7.
[[gnu::noinline, gnu::used]] static int probe_value_untouched() {
    return 7;
}

/// The target of the example mod's hook. The volatile local keeps the body longer than 5 bytes, which an inline hook
/// needs.
///
/// @param a  The first number.
/// @param b  The second number.
/// @return Their sum.
[[gnu::noinline, gnu::used]] static int probe_add(const int a, const int b) {
    volatile int sum = a;
    sum += b;
    return sum;
}

/// Calls GetFileVersionInfoSizeW, which goes through the proxy; calls the three functions through volatile pointers
/// (so the compiler cannot fold the results away) and prints their results; then prints the command line the way
/// the game reads it: argv[0] is its first word.
///
/// @return 0.
int main() {
    DWORD handle;
    GetFileVersionInfoSizeW(L"C:\\windows\\system32\\kernel32.dll", &handle); // goes through the proxy

    // call through volatile pointers so the compiler cannot fold the results
    int (*volatile value)() = probe_value;
    int (*volatile untouched)() = probe_value_untouched;
    int (*volatile add)(int, int) = probe_add;

    printf("value=%d\nuntouched=%d\nadd=%d\n", value(), untouched(), add(2, 3));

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
