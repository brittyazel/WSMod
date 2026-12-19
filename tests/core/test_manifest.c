// test_manifest.c - host unit tests of `src/core/manifest`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "core/manifest.h"
#include <stdio.h>
#include <string.h>

/// A valid patch manifest (CRLF line endings, comments, va and rva, enabled flag).
static void test_manifest_ok() {
    static WSModManifest m;
    char err[160];
    const char* text =
        "# header comment\r\n"
        "[patch first]\r\n"
        "va = 0x140001000      ; trailing comment\r\n"
        "expect = B8 29 ?? ?? ?? C3\r\n"
        "write  = B8 2A 00 00 00 C3\r\n"
        "\r\n"
        "[patch second]\n"
        "rva = 4096\n"
        "expect = 90\n"
        "write = CC\n"
        "enabled = no\n";

    CHECK(wsmod_manifest_parse(text, &m, err, sizeof err));
    CHECK(m.count == 2);
    CHECK(!strcmp(m.patches[0].name, "first") && m.patches[0].rva == 0x1000 && m.patches[0].enabled);
    CHECK(m.patches[0].expect.len == 6 && m.patches[0].write.len == 6);
    CHECK(!strcmp(m.patches[1].name, "second") && m.patches[1].rva == 4096 && !m.patches[1].enabled);
    CHECK(wsmod_manifest_parse("", &m, err, sizeof err) && m.count == 0);
}

/// Checks that the manifest `text` is rejected with `needle` in the error message; if not, a test failure (printed
/// and counted).
///
/// @param text    The manifest.
/// @param needle  Text the error message must contain.
static void expect_error(const char* text, const char* needle) {
    static WSModManifest m;
    char err[160];
    bool ok = wsmod_manifest_parse(text, &m, err, sizeof err);
    if (ok || !strstr(err, needle)) {
        printf("FAIL manifest should reject (%s): ok=%d err='%s'\n", needle, ok, err);
        failures++;
    }
}

/// Every way a manifest can be wrong must be rejected with a clear message.
static void test_manifest_errors() {
    expect_error("va = 1\n", "outside");
    expect_error("[hook x]\n", "unknown section");
    expect_error("[patch]\n", "needs a name");
    expect_error("[patch a\n", "malformed");
    expect_error("[patch a]\nrva = 1\nexpect = 90\n", "needs 'write'");
    expect_error("[patch a]\nexpect = 90\nwrite = 90\n", "needs 'va'");
    expect_error("[patch a]\nrva = 1\nexpect = 90\nwrite = 90 90\n", "same length");
    expect_error("[patch a]\nrva = 1\nexpect = 90\nwrite = ??\n", "must not contain");
    expect_error("[patch a]\nva = 0x1000\nexpect = 90\nwrite = 90\n", "below the image base");
    expect_error("[patch a]\nrva = 1\nva = 0x140000001\n", "only one");
    expect_error("[patch a]\nrva = 1\nbogus = 2\n", "unknown key");
    expect_error("[patch a]\nrva = zz\n", "bad number");
    expect_error("[patch a]\nenabled = maybe\n", "yes/no");
    expect_error("[patch a]\nrva = 1\nexpect = 9\n", "bad byte pattern");
}

/// Runs test_manifest_ok and test_manifest_errors.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_manifest_ok();
    test_manifest_errors();
    return check_report();
}
