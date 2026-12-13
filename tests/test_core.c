// test_core.c - host unit tests
//
// Tests of the host-testable modules (byte_pattern, manifest, server_config, cmdline_rewrite, text), built with AddressSanitizer
// and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../src/utils/byte_pattern.h"
#include "../src/features/manifest.h"
#include "../src/features/server_config.h"
#include "../src/utils/text.h"
#include "../src/features/cmdline_rewrite.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

static int failures;

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

// test_byte_pattern: byte-pattern parsing and matching, including wildcards and malformed input.
static void test_byte_pattern() {
    WSModBytePattern b;
    CHECK(wsmod_byte_pattern_parse("48 89 5c ?? 57", &b));
    CHECK(b.len == 5 && b.bytes[0] == 0x48 && b.bytes[2] == 0x5c && b.mask[3] == 0 && b.mask[4] == 0xFF);
    CHECK(!wsmod_byte_pattern_is_concrete(&b));

    const uint8_t hit[] = {0x48, 0x89, 0x5c, 0x99, 0x57};
    const uint8_t miss[] = {0x48, 0x89, 0x5d, 0x99, 0x57};
    CHECK(wsmod_byte_pattern_match(&b, hit));
    CHECK(!wsmod_byte_pattern_match(&b, miss));

    CHECK(!wsmod_byte_pattern_parse("", &b));
    CHECK(!wsmod_byte_pattern_parse("   ", &b));
    CHECK(!wsmod_byte_pattern_parse("4", &b));
    CHECK(!wsmod_byte_pattern_parse("489", &b));
    CHECK(!wsmod_byte_pattern_parse("zz", &b));
    CHECK(!wsmod_byte_pattern_parse("?1", &b));

    char big[3 * (WSMOD_MAX_PATTERN_BYTES + 1) + 1] = "";
    for (int i = 0; i <= WSMOD_MAX_PATTERN_BYTES; i++) {
        strcat(big, "90 ");
    }
    CHECK(!wsmod_byte_pattern_parse(big, &b));
}

// test_manifest_ok: a valid patch manifest (CRLF line endings, comments, va and rva, enabled flag).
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

// expect_error: the manifest `text` must be rejected, with `needle` in the error message.
static void expect_error(const char* text, const char* needle) {
    static WSModManifest m;
    char err[160];
    bool ok = wsmod_manifest_parse(text, &m, err, sizeof err);
    if (ok || !strstr(err, needle)) {
        printf("FAIL manifest should reject (%s): ok=%d err='%s'\n", needle, ok, err);
        failures++;
    }
}

// test_manifest_errors: every way a manifest can be wrong must be rejected with a clear message.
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


// test_server_config: the created server.ini parses back to the Bezgelor defaults, overrides and
// `enabled` work, and every bad value (including argument injection) is refused.
static void test_server_config() {
    WSModServerConfig c;
    char err[160];
    char args[WSMOD_MAX_ARGS];
    const char* bezgelor_args = "/auth bezgelor.com /authNc bezgelor.com /lang en /patcher bezgelor.com "
        "/SettingsKey WildStar /realmDataCenterId 9";

    // the file the loader creates: parses cleanly, means Bezgelor, and shows the three default lines
    const char* created = wsmod_server_config_default_text();
    CHECK(wsmod_server_config_parse(created, &c, err, sizeof err));
    CHECK(c.enabled && !strcmp(c.server, "bezgelor.com") && !strcmp(c.language, "en") &&
        !strcmp(c.realm_data_center_id, "9"));
    CHECK(wsmod_server_config_args(&c, args, sizeof args) && !strcmp(args, bezgelor_args));
    CHECK(strstr(created, "server = bezgelor.com\n"));
    CHECK(strstr(created, "language = en\n"));
    CHECK(strstr(created, "realm_data_center_id = 9\n"));
    CHECK(strstr(created, "# enabled = no\n")); // shown as a commented-out option, so it changes nothing

    // unset keys keep the defaults: an empty file also means Bezgelor
    CHECK(wsmod_server_config_parse("", &c, err, sizeof err));
    CHECK(c.enabled && wsmod_server_config_args(&c, args, sizeof args) && !strcmp(args, bezgelor_args));
    CHECK(wsmod_server_config_parse("# only a comment\n", &c, err, sizeof err) && !strcmp(c.server, "bezgelor.com"));

    // overriding
    CHECK(wsmod_server_config_parse("server=10.0.0.5:6600\nlanguage=de\nrealm_data_center_id=12\n", &c, err, sizeof err
    ));
    CHECK(wsmod_server_config_args(&c, args, sizeof args) && strstr(args, "/auth 10.0.0.5:6600 ") && strstr(args,
        "/lang de ") && strstr(args, "Id 12"));
    CHECK(wsmod_server_config_parse("args = /auth x /authNc x\nserver = ignored.example\n", &c, err, sizeof err));
    CHECK(wsmod_server_config_args(&c, args, sizeof args) && !strcmp(args, "/auth x /authNc x"));

    // enabled
    CHECK(wsmod_server_config_parse("enabled = no\n", &c, err, sizeof err) && !c.enabled);
    CHECK(wsmod_server_config_parse("enabled = yes\n", &c, err, sizeof err) && c.enabled);

    // too small an output buffer
    CHECK(wsmod_server_config_parse("", &c, err, sizeof err) && !wsmod_server_config_args(&c, args, 4));

    const char* bad[] = {
            "server = bad host\n", "server = x\" /evil\n", "server = \n", "language = e\n", "language = e1\n",
            "realm_data_center_id = abc\n", "realm_data_center_id = 99999\n",
            "realm_data_center_id = 000000000000009\n",
            "realm_data_center_id = +5\n", "realm_data_center_id = -1\n", "bogus = 1\n", "server\n",
            "args = caf\xc3\xa9\n", "enabled = maybe\n",
        };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        CHECK(!wsmod_server_config_parse(bad[i], &c, err, sizeof err));
    }
}

// expect_cmdline: rewriting `original` with the wanted arguments "/auth S /lang en" must give `expected`.
static void expect_cmdline(const wchar_t* original, const wchar_t* expected) {
    wchar_t out[256];
    bool ok = wsmod_cmdline_rewrite(original, L"/auth S /lang en", out, 256);
    if (!ok || wcscmp(out, expected) != 0) {
        printf("FAIL cmdline: '%ls' -> '%ls' (wanted '%ls', ok=%d)\n", original, ok ? out : L"(failed)", expected, ok);
        failures++;
    }
}

// test_cmdline: the command-line rewrite rules (retail form kept, program name dropped, explicit
// /auth wins, extra arguments kept, wanted == NULL supplements nothing) and the too-small-buffer cases.
static void test_cmdline() {
    expect_cmdline(L"/auth h /lang en", L"/auth h /lang en"); // retail form: unchanged
    expect_cmdline(L"-AUTH h", L"-AUTH h"); // dash, any case
    expect_cmdline(L"WildStar64.exe", L"/auth S /lang en");
    expect_cmdline(L"\"C:\\Program Files (x86)\\WildStar\\Client64\\WildStar64.exe\"", L"/auth S /lang en");
    expect_cmdline(L"  \"C:\\a b\\x.exe\"   ", L"/auth S /lang en");
    expect_cmdline(L"WildStar64.exe /auth other /authNc other", L"/auth other /authNc other");
    expect_cmdline(L"WildStar64.exe   /auth other", L"/auth other");
    expect_cmdline(L"WildStar64.exe /foo bar", L"/auth S /lang en /foo bar");
    expect_cmdline(L"WildStar64.exe /authNc x", L"/auth S /lang en /authNc x"); // only exactly /auth counts
    expect_cmdline(L"", L"/auth S /lang en");

    // wanted == NULL: normal arguments still work, nothing is supplemented
    wchar_t out[256];
    CHECK(wsmod_cmdline_rewrite(L"WildStar64.exe /auth x /authNc x", nullptr, out, 256) && !wcscmp(out,
        L"/auth x /authNc x"));
    CHECK(wsmod_cmdline_rewrite(L"/auth x", nullptr, out, 256) && !wcscmp(out, L"/auth x"));
    CHECK(wsmod_cmdline_rewrite(L"WildStar64.exe", nullptr, out, 256) && !wcscmp(out, L"WildStar64.exe"));
    CHECK(wsmod_cmdline_rewrite(L"WildStar64.exe /lang fr", nullptr, out, 256) && !wcscmp(out,
        L"WildStar64.exe /lang fr"
    ));

    wchar_t small[8];
    CHECK(!wsmod_cmdline_rewrite(L"x.exe", L"/auth S /lang en", small, 8));
    CHECK(!wsmod_cmdline_rewrite(L"/auth aaaaaaaaaaaa", L"/auth S", small, 8));
}

// test_text: case-insensitive comparison used for file and executable names.
static void test_text() {
    CHECK(wsmod_text_compare_nocase("WildStar64.exe", "wildstar64.EXE") == 0);
    CHECK(wsmod_text_compare_nocase("a.dll", "B.dll") < 0);
    CHECK(wsmod_text_compare_nocase("b.dll", "A.dll") > 0);
    CHECK(wsmod_text_compare_nocase("mod", "mod2") < 0);
    CHECK(wsmod_text_compare_nocase("", "") == 0);
    CHECK(wsmod_text_compare_nocase("probe.exe", "WildStar64.exe") != 0);
}

// main: runs every test and exits non-zero if any check failed.
int main() {
    test_byte_pattern();
    test_manifest_ok();
    test_manifest_errors();
    test_server_config();
    test_cmdline();
    test_text();
    puts(failures ? "FAILED" : "all tests passed");
    return failures != 0;
}
