// test_core.c - host unit tests
//
// Tests of the host-testable modules (byte_pattern, ini, manifest, every feature's options, cmdline_supply, strip_program_name, cmdline, text, event_format, message_patch, number_list, packed_world, frame_record, object_ids, lighting_shaders, rounds, shader_scan, shadow_zoom, blob_shadow, near_characters), built with AddressSanitizer
// and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../src/utils/byte_pattern.h"
#include "../src/utils/ini.h"
#include "../src/core/manifest.h"
#include "../src/features/custom_server/options.h"
#include "../src/utils/text.h"
#include "../src/features/custom_server/cmdline_supply.h"
#include "../src/features/args_fixer/strip_program_name.h"
#include "../src/features/event_tracer/event_format.h"
#include "../src/features/message_injector/message_patch.h"
#include "../src/features/packet_log/number_list.h"
#include "../src/features/packet_log/packed_world.h"
#include "../src/features/frame_probe/frame_record.h"
#include "../src/features/frame_probe/object_ids.h"
#include "../src/features/ssao/lighting_shaders.h"
#include "../src/features/ssao/rounds.h"
#include "../src/features/shadows/shader_scan.h"
#include "../src/features/shadows/shadow_zoom.h"
#include "../src/features/shadows/blob_shadow.h"
#include "../src/features/shadows/near_characters.h"
#include "../src/features/event_tracer/options.h"
#include "../src/features/frame_probe/options.h"
#include "../src/features/message_injector/options.h"
#include "../src/features/packet_log/options.h"
#include "../src/features/packet_probe/options.h"
#include "../src/features/sender_tracer/options.h"
#include "../src/features/shadows/options.h"
#include "../src/features/ssao/options.h"
#include "../src/features/url_mapper/options.h"
#include "../src/features/winhttp_timeout/options.h"
#include "../src/utils/cmdline.h"

#include <math.h>
#include <stdint.h>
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

// test_ini: sections and keys are found, comments and blank lines are ignored, and every kind of mistake rejects
// the whole document with a message that names the line.
static void test_ini() {
    WSModIni ini;
    char err[160];
    unsigned line = 0;

    const char* good =
        "# top comment\n\n[alpha]\nname = one  # trailing comment\nempty =\n\n[beta_2]\nname = two\r\nflag = Yes\n";
    CHECK(wsmod_ini_parse(good, &ini, err, sizeof err));
    WSModIniSection alpha = {&ini, "alpha"}, beta = {&ini, "beta_2"}, absent = {&ini, "nope"};
    CHECK(!strcmp(wsmod_ini_section_get(&alpha, "name", &line), "one") && line == 4);
    CHECK(!strcmp(wsmod_ini_section_get(&beta, "name", nullptr), "two")); // a CRLF file works too
    CHECK(!strcmp(wsmod_ini_section_get(&alpha, "empty", nullptr), "")); // set, but to nothing
    CHECK(!wsmod_ini_section_get(&alpha, "missing", nullptr) && !wsmod_ini_section_get(&absent, "name", nullptr));
    CHECK(wsmod_ini_section_usable(&alpha));

    // yes/no values: unset leaves the caller's default alone
    bool flag = false;
    CHECK(wsmod_ini_section_flag(&beta, "flag", &flag, err, sizeof err) && flag);
    flag = false;
    CHECK(wsmod_ini_section_flag(&beta, "missing", &flag, err, sizeof err) && !flag);
    flag = true;
    CHECK(wsmod_ini_section_flag(&alpha, "missing", &flag, err, sizeof err) && flag);
    CHECK(!wsmod_ini_section_flag(&alpha, "name", &flag, err, sizeof err) && strstr(err, "line 4") &&
        strstr(err, "expected yes or no"));

    // whole numbers: unset leaves the default; out-of-range, signs, spaces and trailing text are rejected
    WSModIni nums_ini;
    CHECK(wsmod_ini_parse(
        "[n]\nok = 2500\nlow = 5\nhigh = 700000\nneg = -3\ntext = 12ab\nblank =\nbig = 99999999999999999999\n",
        &nums_ini, err, sizeof err));
    WSModIniSection nums = {&nums_ini, "n"};
    uint32_t number = 7;
    CHECK(wsmod_ini_section_uint(&nums, "ok", 1000, 600000, &number, err, sizeof err) && number == 2500);
    number = 7;
    CHECK(wsmod_ini_section_uint(&nums, "missing", 1000, 600000, &number, err, sizeof err) && number == 7);
    CHECK(!wsmod_ini_section_uint(&nums, "low", 1000, 600000, &number, err, sizeof err) && strstr(err, "line 3") &&
        strstr(err, "expected a number from 1000 to 600000: 5") && number == 7);
    CHECK(!wsmod_ini_section_uint(&nums, "high", 1000, 600000, &number, err, sizeof err));
    CHECK(!wsmod_ini_section_uint(&nums, "neg", 1000, 600000, &number, err, sizeof err));
    CHECK(!wsmod_ini_section_uint(&nums, "text", 1000, 600000, &number, err, sizeof err));
    CHECK(!wsmod_ini_section_uint(&nums, "blank", 1000, 600000, &number, err, sizeof err));
    CHECK(!wsmod_ini_section_uint(&nums, "big", 1000, 600000, &number, err, sizeof err));
    wsmod_ini_free(&nums_ini);

    // typo detection: unknown keys and unknown sections, but `enabled` is always known
    const char* known[] = {"name", "empty", nullptr};
    CHECK(!wsmod_ini_section_unknown_key(&alpha, known, nullptr));
    CHECK(!strcmp(wsmod_ini_section_unknown_key(&beta, known, &line), "flag") && line == 9);
    const char* sections[] = {"alpha", nullptr};
    CHECK(!strcmp(wsmod_ini_unknown_section(&ini, sections, &line), "beta_2") && line == 8);
    const char* both[] = {"alpha", "beta_2", nullptr};
    CHECK(!wsmod_ini_unknown_section(&ini, both, nullptr));
    wsmod_ini_free(&ini);
    wsmod_ini_free(&ini); // freeing twice is harmless

    CHECK(wsmod_ini_parse("[a]\nenabled = no\nx = 1\n", &ini, err, sizeof err));
    WSModIniSection a = {&ini, "a"};
    const char* only_x[] = {"x", nullptr};
    CHECK(!wsmod_ini_section_unknown_key(&a, only_x, nullptr)); // `enabled` is not a typo
    CHECK(!strcmp(wsmod_ini_section_unknown_key(&a, nullptr, &line), "x") && line == 3); // no keys known: x is unknown
    wsmod_ini_free(&ini);

    // an empty document and one with only comments are fine
    CHECK(wsmod_ini_parse("", &ini, err, sizeof err) && ini.count == 0);
    wsmod_ini_free(&ini);
    CHECK(wsmod_ini_parse("# only a comment\n", &ini, err, sizeof err) && ini.count == 0);
    wsmod_ini_free(&ini);

    // a settings file that could not be used has no document: nothing is found, and it says so
    const WSModIniSection unusable = {nullptr, "alpha"};
    CHECK(!wsmod_ini_section_usable(&unusable) && !wsmod_ini_section_get(&unusable, "name", nullptr));
    CHECK(!wsmod_ini_section_unknown_key(&unusable, known, nullptr));

    const struct {
        const char* text;
        const char* message;
    } bad[] = {
            {"name = x\n", "line 1: setting outside any [section]"},
            {"[a]\nno equals sign\n", "line 2: expected key = value"},
            {"[a\nk = 1\n", "line 1: bad section header"},
            {"[a] junk\nk = 1\n", "line 1: bad section header"},
            {"[]\nk = 1\n", "line 1: bad section name"},
            {"[bad name]\nk = 1\n", "line 1: bad section name"},
            {"[a]\n = 1\n", "line 2: missing key"},
            {"[a]\nk = 1\nk = 2\n", "line 3: key given twice"},
            {"[a]\nk = 1\n[b]\nk = 2\n[a]\nk = 3\n", "line 6: key given twice"},
            // a section may be reopened, a key may not repeat
        };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        CHECK(!wsmod_ini_parse(bad[i].text, &ini, err, sizeof err));
        CHECK(strstr(err, bad[i].message) != nullptr);
        CHECK(ini.text == nullptr && ini.count == 0); // nothing is left to free
    }

    // the same key in two different sections is fine
    CHECK(wsmod_ini_parse("[a]\nk = 1\n[b]\nk = 2\n", &ini, err, sizeof err));
    WSModIniSection sa = {&ini, "a"}, sb = {&ini, "b"};
    CHECK(!strcmp(wsmod_ini_section_get(&sa, "k", nullptr), "1") && !strcmp(wsmod_ini_section_get(&sb, "k", nullptr),
        "2"));
    wsmod_ini_free(&ini);

    // capacity: one more than fits is refused, not silently dropped
    char big[8192] = "[a]\n";
    for (int i = 0; i <= WSMOD_INI_MAX_ENTRIES; i++) {
        char entry[32];
        snprintf(entry, sizeof entry, "k%d = 1\n", i);
        strcat(big, entry);
    }
    CHECK(!wsmod_ini_parse(big, &ini, err, sizeof err) && strstr(err, "too many settings"));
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


// read_section: parses `text` as a settings.ini and reads its [custom_server] section into `c`. Returns whether the
// section was accepted. An ini that does not even parse is a test failure here (use test_ini for that).
static bool read_section(const char* text, WSModCustomServerOptions* c, char* err, size_t err_size) {
    WSModIni ini;
    char ini_err[160];
    if (!wsmod_ini_parse(text, &ini, ini_err, sizeof ini_err)) {
        printf("FAIL ini did not parse: %s\n", ini_err);
        failures++;
        return false;
    }
    const WSModIniSection section = {&ini, "custom_server"};
    const bool ok = wsmod_custom_server_options_read(&section, c, err, err_size);
    wsmod_ini_free(&ini);
    return ok;
}

// test_custom_server_options: the default section text reads back as the Bezgelor defaults, overrides and
// `supply_arguments` work, and every bad value (including argument injection) is refused.
static void test_custom_server_options() {
    WSModCustomServerOptions c;
    char err[160];
    char args[WSMOD_CUSTOM_SERVER_MAX_ARGS];
    const char* bezgelor_args = "/auth bezgelor.com /authNc bezgelor.com /lang en /patcher bezgelor.com "
        "/SettingsKey WildStar /realmDataCenterId 9";

    // the section the loader creates: reads cleanly, means Bezgelor, and shows the three default lines
    const char* created = WSMOD_CUSTOM_SERVER_DEFAULT_SETTINGS;
    char file[2048];
    snprintf(file, sizeof file, "[custom_server]\n%s", created);
    CHECK(read_section(file, &c, err, sizeof err));
    CHECK(c.supply_arguments && !strcmp(c.auth, "bezgelor.com") && !strcmp(c.auth_nc, "bezgelor.com") &&
        !strcmp(c.patcher, "bezgelor.com") && !strcmp(c.language, "en") && !strcmp(c.settings_key, "WildStar") &&
        !strcmp(c.realm_data_center_id, "9"));
    CHECK(wsmod_custom_server_args(&c, args, sizeof args) && !strcmp(args, bezgelor_args));
    CHECK(strstr(created, "auth = bezgelor.com\n") && strstr(created, "auth_nc = bezgelor.com\n"));
    CHECK(strstr(created, "patcher = bezgelor.com\n") && strstr(created, "settings_key = WildStar\n"));
    CHECK(strstr(created, "language = en\n"));
    CHECK(strstr(created, "realm_data_center_id = 9\n"));
    CHECK(strstr(created, "\nsupply_arguments = yes\n") && strstr(created, "\nargs =\n")); // shown with their defaults
    CHECK(!strstr(created, "enabled")); // the core writes that line, not the feature

    // unset keys keep the defaults: an empty section, or no section at all, also means Bezgelor
    CHECK(read_section("[custom_server]\n", &c, err, sizeof err));
    CHECK(c.supply_arguments && wsmod_custom_server_args(&c, args, sizeof args) && !strcmp(args, bezgelor_args));
    CHECK(read_section("", &c, err, sizeof err) && !strcmp(c.auth, "bezgelor.com"));
    CHECK(read_section("[other]\nauth = elsewhere.example\n", &c, err, sizeof err) && !strcmp(c.auth, "bezgelor.com"));

    // overriding
    CHECK(read_section("[custom_server]\nauth=10.0.0.5:6600\nlanguage=de\nrealm_data_center_id=12\n", &c, err,
        sizeof err));
    CHECK(wsmod_custom_server_args(&c, args, sizeof args) && strstr(args, "/auth 10.0.0.5:6600 ") && strstr(args,
        "/lang de ") && strstr(args, "Id 12"));
    // the hosts are independent: a different login server than the NCSoft login and patcher servers
    CHECK(read_section("[custom_server]\nauth = a.example\nauth_nc = b.example\npatcher = c.example\n"
        "settings_key = Other_1\n", &c, err, sizeof err));
    CHECK(wsmod_custom_server_args(&c, args, sizeof args) && !strcmp(args,
        "/auth a.example /authNc b.example /lang en /patcher c.example /SettingsKey Other_1 /realmDataCenterId 9"));
    CHECK(read_section("[custom_server]\nargs = /auth x /authNc x\nauth = ignored.example\n", &c, err, sizeof err));
    CHECK(wsmod_custom_server_args(&c, args, sizeof args) && !strcmp(args, "/auth x /authNc x"));

    // another feature's settings do not interfere
    CHECK(read_section("[stack_dump]\nenabled = no\n[custom_server]\nauth = a.example\n", &c, err, sizeof err) &&
        !strcmp(c.auth, "a.example"));

    // supply_arguments, and the uniform `enabled` (which the core handles) is accepted but not a setting of ours
    CHECK(read_section("[custom_server]\nsupply_arguments = no\n", &c, err, sizeof err) && !c.supply_arguments);
    CHECK(read_section("[custom_server]\nsupply_arguments = yes\n", &c, err, sizeof err) && c.supply_arguments);
    CHECK(read_section("[custom_server]\nenabled = no\n", &c, err, sizeof err) && c.supply_arguments);

    // too small an output buffer
    CHECK(read_section("", &c, err, sizeof err) && !wsmod_custom_server_args(&c, args, 4));

    const char* bad[] = {
            "auth = bad host\n", "auth = x\" /evil\n", "auth = \n", "auth_nc = bad host\n", "patcher = x /evil\n",
            "settings_key = bad key\n", "settings_key = \n", "server = x\n", "language = e\n", "language = e1\n",
            "realm_data_center_id = abc\n", "realm_data_center_id = 99999\n",
            "realm_data_center_id = 000000000000009\n",
            "realm_data_center_id = +5\n", "realm_data_center_id = -1\n", "bogus = 1\n",
            "args = caf\xc3\xa9\n", "supply_arguments = maybe\n", "enabeld = no\n",
        };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        char text[256];
        snprintf(text, sizeof text, "[custom_server]\n%s", bad[i]);
        CHECK(!read_section(text, &c, err, sizeof err));
    }

    // the message names the line
    CHECK(!read_section("[custom_server]\nauth = a.example\nlanguage = e\n", &c, err, sizeof err) &&
        strstr(err, "line 3"));
}

// expect_stripped: removing the program name from `original` must give `expected`.
static void expect_stripped(const wchar_t* original, const wchar_t* expected) {
    wchar_t out[256];
    const bool ok = wsmod_strip_program_name(original, out, 256);
    if (!ok || wcscmp(out, expected) != 0) {
        printf("FAIL strip: '%ls' -> '%ls' (wanted '%ls', ok=%d)\n", original, ok ? out : L"(failed)", expected, ok);
        failures++;
    }
}

// expect_supplied: supplying "/auth S /lang en" to `in` must give `expected`.
static void expect_supplied(const wchar_t* in, const wchar_t* expected) {
    wchar_t out[256];
    const bool ok = wsmod_cmdline_supply(in, L"/auth S /lang en", out, 256);
    if (!ok || wcscmp(out, expected) != 0) {
        printf("FAIL supply: '%ls' -> '%ls' (wanted '%ls', ok=%d)\n", in, ok ? out : L"(failed)", expected, ok);
        failures++;
    }
}

// test_args_fixer: the program name is dropped, a line that starts with a switch is kept, and the too-small-buffer case.
static void test_args_fixer() {
    expect_stripped(L"/auth h /lang en", L"/auth h /lang en"); // retail form: unchanged
    expect_stripped(L"-AUTH h", L"-AUTH h");
    expect_stripped(L"/lang fr", L"/lang fr"); // a switch first is not a program name
    expect_stripped(L"WildStar64.exe", L"");
    expect_stripped(L"\"C:\\Program Files (x86)\\WildStar\\Client64\\WildStar64.exe\"", L"");
    expect_stripped(L"  \"C:\\a b\\x.exe\"   ", L"");
    expect_stripped(L"WildStar64.exe /auth other /authNc other", L"/auth other /authNc other");
    expect_stripped(L"WildStar64.exe   /auth other", L"/auth other");
    expect_stripped(L"\"C:\\a b\\x.exe\" /lang fr", L"/lang fr");
    expect_stripped(L"", L"");
    wchar_t small[8];
    CHECK(!wsmod_strip_program_name(L"x.exe /auth aaaaaaaaaaaa", small, 8));
}

// test_cmdline_supply: arguments are supplied only when the line has no /auth; extra arguments are kept.
static void test_cmdline_supply() {
    expect_supplied(L"/auth h /lang en", L"/auth h /lang en"); // the caller gave its own
    expect_supplied(L"-AUTH h", L"-AUTH h");
    expect_supplied(L"", L"/auth S /lang en");
    expect_supplied(L"   ", L"/auth S /lang en");
    expect_supplied(L"/foo bar", L"/auth S /lang en /foo bar");
    expect_supplied(L"/authNc x", L"/auth S /lang en /authNc x"); // only exactly /auth counts
    expect_supplied(L"/auth other /authNc other", L"/auth other /authNc other");
    wchar_t small[8];
    CHECK(!wsmod_cmdline_supply(L"", L"/auth S /lang en", small, 8));
    CHECK(!wsmod_cmdline_supply(L"/auth aaaaaaaaaaaa", L"/auth S", small, 8));
}

// test_cmdline_words: the first-word reader and the switch test.
static void test_cmdline_words() {
    const wchar_t* word;
    size_t length;
    const wchar_t* rest = wsmod_cmdline_first_word(L"  \"C:\\a b\\x.exe\" /lang", &word, &length);
    CHECK(length == 12 && !wcsncmp(word, L"C:\\a b\\x.exe", 12) && !wcscmp(rest, L" /lang"));
    rest = wsmod_cmdline_first_word(L"x.exe  /lang", &word, &length);
    CHECK(length == 5 && !wcscmp(rest, L"  /lang"));
    wsmod_cmdline_first_word(L"", &word, &length);
    CHECK(length == 0 && !wsmod_cmdline_is_switch(word, length));
    CHECK(wsmod_cmdline_is_switch(L"/a", 2) && wsmod_cmdline_is_switch(L"-a", 2) && wsmod_cmdline_is_switch(L"\x2013"
        L"a", 2));
    CHECK(!wsmod_cmdline_is_switch(L"a.exe", 5));
    CHECK(!wcscmp(wsmod_cmdline_skip_space(L" \t x"), L"x"));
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

// A fake game memory for test_event_format: a few blocks at made-up addresses, and a reader that only finds those.
typedef struct {
    uint64_t address;
    const void* bytes;
    size_t size;
} FakeBlock;

typedef struct {
    const FakeBlock* blocks;
    size_t count;
} FakeMemory;

// Copies from the fake block, like a mapped page would: the rest of the block's last page reads as zeros, and
// anything beyond that fails like an unmapped address.
static bool fake_read(const uint64_t address, void* out, const size_t size, void* context) {
    const FakeMemory* memory = context;
    for (size_t i = 0; i < memory->count; i++) {
        const FakeBlock* block = &memory->blocks[i];
        const uint64_t page_end = (block->address + block->size + 4095) & ~(uint64_t)4095;
        if (address >= block->address && address + size <= page_end) {
            memset(out, 0, size);
            for (size_t b = 0; b < size; b++) {
                if (address + b < block->address + block->size) {
                    ((uint8_t*)out)[b] = ((const uint8_t*)block->bytes)[address + b - block->address];
                }
            }
            return true;
        }
    }
    return false;
}

// Formats one event with the fake memory and returns the text in a static buffer.
static const char* format_event(const char* format, const uint64_t* slots, const size_t count,
                                const FakeMemory* memory) {
    static char text[256];
    (void)wsmod_event_format_args(format, slots, count, fake_read, (void*)memory, text, sizeof text);
    return text;
}

// test_event_format: each argument letter, both string layouts, unreadable pointers and the size limits.
static void test_event_format() {
    // a std::wstring with its text inline (capacity 7), another on the heap (capacity 15), and bare UTF-16
    const uint16_t inline_text[8] = {'H', 'i', 0};
    uint8_t inline_string[32] = {0};
    memcpy(inline_string, inline_text, sizeof inline_text);
    const uint64_t inline_size = 2, inline_capacity = 7;
    memcpy(inline_string + 16, &inline_size, 8);
    memcpy(inline_string + 24, &inline_capacity, 8);

    const uint16_t heap_text[16] = {'M', 'a', 'i', 'l', ' ', 'n', 'o', '.', '9', 0};
    const uint64_t heap_pointer = 0x5000, heap_size = 9, heap_capacity = 15;
    uint8_t heap_string[32] = {0};
    memcpy(heap_string, &heap_pointer, 8);
    memcpy(heap_string + 16, &heap_size, 8);
    memcpy(heap_string + 24, &heap_capacity, 8);

    const uint16_t bare[6] = {'a', '"', 0x263a, 'z', 0};
    const FakeBlock blocks[] = {
            {0x1000, inline_string, sizeof inline_string}, {0x2000, heap_string, sizeof heap_string},
            {0x5000, heap_text, sizeof heap_text}, {0x3000, bare, sizeof bare},
        };
    const FakeMemory memory = {blocks, sizeof blocks / sizeof blocks[0]};

    const uint64_t numbers[] = {0xfffffffb, 0x100000001, 0x7b};
    CHECK(!strcmp(format_event("ibU", numbers, 3, &memory), "i=-5 b=true U=0x7b"));
    const uint64_t zero_bool[] = {0x100};
    CHECK(!strcmp(format_event("b", zero_bool, 1, &memory), "b=false")); // only the low byte counts

    const double half = 0.5;
    uint64_t as_bits;
    memcpy(&as_bits, &half, sizeof as_bits);
    CHECK(!strcmp(format_event("f", &as_bits, 1, &memory), "f=0.5"));

    const uint64_t strings[] = {0x1000, 0x2000, 0x3000};
    CHECK(!strcmp(format_event("SSS", strings, 3, &memory), "S=\"Hi\" S=\"Mail no.9\" S=\"a\\u0022\\u263az\""));
    const uint64_t bad[] = {0xdead0000, 0};
    CHECK(!strcmp(format_event("SS", bad, 2, &memory), "S=0xdead0000 S=0x0")); // unreadable and null: raw value

    // letters without a slot are left out, and so are slots without a letter
    CHECK(!strcmp(format_event("iii", numbers, 2, &memory), "i=-5 i=1"));
    CHECK(!strcmp(format_event("i", numbers, 3, &memory), "i=-5"));
    CHECK(!strcmp(format_event("", numbers, 3, &memory), ""));

    // a buffer too small cuts the text but stays terminated, and a zero-size buffer is left alone
    char small[8];
    const size_t written = wsmod_event_format_args("iii", numbers, 3, fake_read, (void*)&memory, small, sizeof small);
    CHECK(written == strlen(small) && written < sizeof small && !strncmp(small, "i=-5 i=", 6));
    CHECK(wsmod_event_format_args("i", numbers, 1, fake_read, (void*)&memory, small, 0) == 0);

    // a long string is cut with "..."
    uint16_t long_text[80];
    for (int i = 0; i < 79; i++) {
        long_text[i] = 'x';
    }
    long_text[79] = 0;
    const FakeBlock long_block[] = {{0x4000, long_text, sizeof long_text}};
    const FakeMemory long_memory = {long_block, 1};
    const uint64_t long_pointer[] = {0x4000};
    const char* cut = format_event("S", long_pointer, 1, &long_memory);
    CHECK(strlen(cut) == strlen("S=\"") + 64 + strlen("...\"") && !strcmp(cut + strlen(cut) - 4, "...\""));
}

// main: runs every test and exits non-zero if any check failed.
// test_message_patch: parsing edits, whole-byte and size limits, and applying them without writing out of range.
static void test_message_patch() {
    WSModMessagePatch patch;
    char err[160];
    uint8_t buffer[64] = {0};
    CHECK(wsmod_message_patch_parse("", &patch, err, sizeof err) && patch.count == 0);
    CHECK(wsmod_message_patch_parse("  ", &patch, err, sizeof err) && patch.count == 0);
    CHECK(wsmod_message_patch_parse("0x10=2a000000, 0x20=01", &patch, err, sizeof err));
    CHECK(patch.count == 2 && patch.edits[0].offset == 0x10 && patch.edits[0].length == 4);
    CHECK(patch.edits[0].bytes[0] == 0x2a && patch.edits[1].offset == 0x20 && patch.edits[1].bytes[0] == 1);
    CHECK(wsmod_message_patch_apply(&patch, buffer, sizeof buffer));
    CHECK(buffer[0x10] == 0x2a && buffer[0x11] == 0 && buffer[0x20] == 1);
    CHECK(wsmod_message_patch_parse("8=Ff", &patch, err, sizeof err) && patch.edits[0].offset == 8 &&
        patch.edits[0].bytes[0] == 0xff);
    // mistakes are refused with a message
    CHECK(!wsmod_message_patch_parse("0x10", &patch, err, sizeof err) && err[0]);
    CHECK(!wsmod_message_patch_parse("0x10=", &patch, err, sizeof err));
    CHECK(!wsmod_message_patch_parse("0x10=abc", &patch, err, sizeof err)); // half a byte
    CHECK(!wsmod_message_patch_parse("0x10=zz", &patch, err, sizeof err));
    CHECK(!wsmod_message_patch_parse("=01", &patch, err, sizeof err));
    CHECK(!wsmod_message_patch_parse("-1=01", &patch, err, sizeof err));
    CHECK(!wsmod_message_patch_parse("0x10000=01", &patch, err, sizeof err));
    CHECK(!wsmod_message_patch_parse("1=01,,2=02", &patch, err, sizeof err));
    CHECK(!wsmod_message_patch_parse("1=0102030405060708090a0b0c0d0e0f1011", &patch, err, sizeof err)); // 17 bytes
    CHECK(!wsmod_message_patch_parse("1=01,2=01,3=01,4=01,5=01,6=01,7=01,8=01,9=01,10=01,11=01,12=01,13=01,14=01,"
        "15=01,16=01,17=01", &patch, err, sizeof err)); // 17 edits
    // an edit past the end changes nothing, not even the edits before it
    uint8_t small[8] = {0};
    CHECK(wsmod_message_patch_parse("0=01, 6=0203040506", &patch, err, sizeof err));
    CHECK(!wsmod_message_patch_apply(&patch, small, sizeof small) && small[0] == 0);
    CHECK(wsmod_message_patch_parse("6=0203", &patch, err, sizeof err) &&
        wsmod_message_patch_apply(&patch, small, sizeof small) && small[7] == 3);
}

// test_number_list: lists of message numbers, decimal and hex, and the mistakes refused.
static void test_number_list() {
    WSModNumberList list;
    char err[160];
    CHECK(wsmod_number_list_parse(nullptr, &list, err, sizeof err) && list.count == 0);
    CHECK(wsmod_number_list_parse("", &list, err, sizeof err) && list.count == 0);
    CHECK(wsmod_number_list_parse(" 0x111 , 0x98B,2 ", &list, err, sizeof err) && list.count == 3);
    CHECK(wsmod_number_list_contains(&list, 0x111) && wsmod_number_list_contains(&list, 0x98b) &&
        wsmod_number_list_contains(&list, 2) && !wsmod_number_list_contains(&list, 3));
    CHECK(wsmod_number_list_parse("0xffff", &list, err, sizeof err) && wsmod_number_list_contains(&list, 0xffff));
    CHECK(!wsmod_number_list_parse("0x10000", &list, err, sizeof err) && err[0]);
    CHECK(!wsmod_number_list_parse("-1", &list, err, sizeof err));
    CHECK(!wsmod_number_list_parse("abc", &list, err, sizeof err));
    CHECK(!wsmod_number_list_parse("1,,2", &list, err, sizeof err));
    CHECK(!wsmod_number_list_parse("1,", &list, err, sizeof err) || list.count == 1); // a trailing comma is harmless
    CHECK(!wsmod_number_list_parse("123456789012345678", &list, err, sizeof err));
    char many[400] = "";
    for (int i = 0; i < 65; i++) {
        char one[8];
        snprintf(one, sizeof one, "%d,", i);
        strcat(many, one);
    }
    CHECK(!wsmod_number_list_parse(many, &list, err, sizeof err));
}

// test_packed_world: the client's bundle frame, taken from a real capture, and frames that lie about their length.
static void test_packed_world() {
    const uint8_t real[] = {0x13, 0x08, 0x00, 0x00, 0x00, 0x2d, 0x08, 0x01, 0x00};
    uint16_t number = 0;
    const uint8_t* payload = nullptr;
    size_t size = 99;
    CHECK(wsmod_packed_world_unwrap(real, sizeof real, &number, &payload, &size));
    CHECK(number == 0x082d && payload == real + 7 && size == 2);
    // a message with no payload
    const uint8_t empty[] = {0x0b, 0x06, 0x00, 0x00, 0x00, 0xe0, 0x07};
    CHECK(wsmod_packed_world_unwrap(empty, sizeof empty, &number, &payload, &size) && number == 0x07e0 && size == 0);
    // longer packet than the length says: the extra bytes are ignored
    const uint8_t extra[] = {0x13, 0x06, 0x00, 0x00, 0x00, 0x01, 0x00, 0xaa, 0xbb};
    CHECK(wsmod_packed_world_unwrap(extra, sizeof extra, &number, &payload, &size) && size == 0);
    // too short, length too small, length larger than the bytes sent
    CHECK(!wsmod_packed_world_unwrap(real, 6, &number, &payload, &size));
    const uint8_t small[] = {0x13, 0x05, 0x00, 0x00, 0x00, 0x2d, 0x08};
    CHECK(!wsmod_packed_world_unwrap(small, sizeof small, &number, &payload, &size));
    const uint8_t big[] = {0x13, 0x09, 0x00, 0x00, 0x00, 0x2d, 0x08, 0x01, 0x00};
    CHECK(!wsmod_packed_world_unwrap(big, sizeof big, &number, &payload, &size));
    const uint8_t huge[] = {0x13, 0xff, 0xff, 0xff, 0xff, 0x2d, 0x08, 0x01, 0x00};
    CHECK(!wsmod_packed_world_unwrap(huge, sizeof huge, &number, &payload, &size));
}

// test_object_ids: numbers in creation order, lookups, an address reused by a new object, NULL, a full table.
static void test_object_ids() {
    static WSModObjectIds table; // large: static, and so already zeroed
    int a, b, c;
    CHECK(wsmod_object_ids_add(&table, &a) == 1);
    CHECK(wsmod_object_ids_add(&table, &b) == 2);
    CHECK(wsmod_object_ids_find(&table, &a) == 1);
    CHECK(wsmod_object_ids_find(&table, &b) == 2);
    CHECK(wsmod_object_ids_find(&table, &c) == 0);
    CHECK(wsmod_object_ids_find(&table, nullptr) == 0);
    CHECK(wsmod_object_ids_add(&table, nullptr) == 0);
    CHECK(wsmod_object_ids_add(&table, &a) == 3); // the address was reused: it gets a new number
    CHECK(wsmod_object_ids_find(&table, &a) == 3);
    CHECK(table.count == 2);

    // fill to the limit (three quarters), then a new address is refused and old ones are still found
    static char many[WSMOD_OBJECT_IDS_CAPACITY];
    uint32_t added = 0;
    for (uint32_t i = 0; i < WSMOD_OBJECT_IDS_CAPACITY; i++) {
        added += wsmod_object_ids_add(&table, &many[i]) != 0;
    }
    CHECK(table.count == WSMOD_OBJECT_IDS_CAPACITY / 4 * 3);
    CHECK(added == WSMOD_OBJECT_IDS_CAPACITY / 4 * 3 - 2);
    CHECK(wsmod_object_ids_find(&table, &b) == 2);
    CHECK(wsmod_object_ids_find(&table, &many[0]) != 0);
    CHECK(wsmod_object_ids_find(&table, &many[WSMOD_OBJECT_IDS_CAPACITY - 1]) == 0);
}

// test_frame_record: draws of one pass merge, the line names every part, empty slots are left off.
static void test_frame_record() {
    WSModFrameDraw a = {
            .call = "DrawIndexed", .count = 36, .instances = 1, .vs = 3, .ps = 45, .ds = 2,
            .viewport_width = 3440, .viewport_height = 1440, .depth_test = true, .depth_write = true
        };
    a.rt[0] = 7;
    a.srv[0] = 7;
    a.srv[1] = WSMOD_FRAME_UNTRACKED;
    a.srv[3] = 12;
    WSModFrameDraw b = a;
    b.count = 900;
    CHECK(wsmod_frame_draw_same_pass(&a, &b));
    b.srv[3] = 13;
    CHECK(!wsmod_frame_draw_same_pass(&a, &b));
    b = a;
    b.call = "Draw";
    CHECK(!wsmod_frame_draw_same_pass(&a, &b));
    b = a;
    b.blend = true;
    CHECK(!wsmod_frame_draw_same_pass(&a, &b));

    char line[256];
    wsmod_frame_draw_format(&a, 12, 4320, line, sizeof line);
    CHECK(strcmp(line, "draw x12 DrawIndexed 4320 | vs 3 ps 45 | rt 7 ds 2 | t 7 x - 12 | vp 3440x1440 | "
        "depth test+write") == 0);

    WSModFrameDraw fullscreen = {
            .call = "DrawInstanced", .count = 4, .instances = 2, .vs = 1, .ps = 9,
            .viewport_width = 52, .viewport_height = 52, .blend = true
        };
    fullscreen.rt[0] = WSMOD_FRAME_UNTRACKED;
    wsmod_frame_draw_format(&fullscreen, 1, 4, line, sizeof line);
    CHECK(strcmp(line, "draw x1 DrawInstanced 4 (2 instances) | vs 1 ps 9 | rt x | | vp 52x52 | blend") == 0);

    char tiny[8];
    wsmod_frame_draw_format(&a, 1, 36, tiny, sizeof tiny);
    CHECK(strlen(tiny) == sizeof tiny - 1); // cut off, still terminated

    CHECK(strcmp(wsmod_dxgi_format_name(10), "R16G16B16A16_FLOAT") == 0);
    CHECK(strcmp(wsmod_dxgi_format_name(45), "D24_UNORM_S8_UINT") == 0);
    CHECK(wsmod_dxgi_format_name(999) == nullptr);
}

// A DXBC blob with one SHDR chunk: a dcl_sampler in the given mode (0 default, 1 comparison), then ret. `length` is
// the dcl_sampler's own length in tokens (3 in real bytecode; 0 makes it malformed). Returns its size.
static size_t make_dxbc(unsigned char* out, const uint32_t mode, const uint32_t length) {
    const uint32_t program[] = {
            0x00000040, 6, 0x5a | (mode << 11) | (length << 24), 0x00106000, 0, 0x0100003e,
        };
    const uint32_t chunk_size = sizeof program;
    const uint32_t total = 32 + 4 + 8 + chunk_size;
    memset(out, 0, total);
    memcpy(out, "DXBC", 4);
    memcpy(out + 24, &total, 4);
    const uint32_t chunks = 1;
    const uint32_t offset = 36;
    memcpy(out + 28, &chunks, 4);
    memcpy(out + 32, &offset, 4);
    memcpy(out + 36, "SHDR", 4);
    memcpy(out + 40, &chunk_size, 4);
    memcpy(out + 44, program, sizeof program);
    return total;
}

// test_shader_scan: a comparison sampler is found in the SHDR chunk; a default one, a malformed program, a blob cut
// short and anything that is not DXBC are not.
static void test_shader_scan() {
    unsigned char blob[128];
    size_t size = make_dxbc(blob, 1, 3);
    CHECK(wsmod_shader_scan_compares(blob, size));
    CHECK(!wsmod_shader_scan_compares(blob, size - 8)); // shorter than its own size field says
    size = make_dxbc(blob, 0, 3);
    CHECK(!wsmod_shader_scan_compares(blob, size));
    size = make_dxbc(blob, 0, 0); // an instruction of length 0 would never advance
    CHECK(!wsmod_shader_scan_compares(blob, size));
    CHECK(!wsmod_shader_scan_compares(nullptr, 0));
    CHECK(!wsmod_shader_scan_compares("not a shader at all, but long enough", 36));
}

// A DXBC blob with one ISGN chunk of `count` elements, named `names` with semantic indices `indices`. Returns its size.
static size_t make_isgn(unsigned char* out, const char* const* names, const uint32_t* indices, const uint32_t count) {
    unsigned char chunk[512] = {0};
    memcpy(chunk, &count, 4);
    const uint32_t eight = 8;
    memcpy(chunk + 4, &eight, 4);
    uint32_t text = 8 + count * 24; // the names follow the elements
    for (uint32_t e = 0; e < count; e++) {
        memcpy(chunk + 8 + e * 24, &text, 4);
        memcpy(chunk + 8 + e * 24 + 4, &indices[e], 4);
        const size_t length = strlen(names[e]) + 1;
        memcpy(chunk + text, names[e], length);
        text += (uint32_t)length;
    }
    const uint32_t chunk_size = (text + 3) & ~3u;
    const uint32_t total = 32 + 4 + 8 + chunk_size;
    memset(out, 0, total);
    memcpy(out, "DXBC", 4);
    memcpy(out + 24, &total, 4);
    const uint32_t chunks = 1;
    const uint32_t offset = 36;
    memcpy(out + 28, &chunks, 4);
    memcpy(out + 32, &offset, 4);
    memcpy(out + 36, "ISGN", 4);
    memcpy(out + 40, &chunk_size, 4);
    memcpy(out + 44, chunk, chunk_size);
    return total;
}

// test_shader_scan_character: ModelVS's three inputs (2026-12-16): bone indices without a second texture coordinate
// is a character's; with one, the environment's; without bones, a static model's. Not DXBC, or cut short: no.
static void test_shader_scan_character() {
    unsigned char blob[512];
    const char* const character[] = {
            "POSITION", "COLOR", "BLENDINDICES", "BLENDWEIGHT", "COLOR", "COLOR", "TEXCOORD", "POSITION",
        };
    const uint32_t character_indices[] = {0, 2, 0, 0, 0, 1, 0, 1};
    size_t size = make_isgn(blob, character, character_indices, 8);
    CHECK(wsmod_shader_scan_character_vertex(blob, size));
    CHECK(!wsmod_shader_scan_character_vertex(blob, size - 8)); // shorter than its own size field says
    CHECK(!wsmod_shader_scan_compares(blob, size)); // no program at all
    const char* const environment[] = {
            "POSITION", "COLOR", "COLOR", "COLOR", "BLENDINDICES", "BLENDWEIGHT", "COLOR", "COLOR", "TEXCOORD",
            "TEXCOORD", "POSITION",
        };
    const uint32_t environment_indices[] = {0, 2, 3, 4, 0, 0, 0, 1, 0, 1, 1};
    size = make_isgn(blob, environment, environment_indices, 11);
    CHECK(!wsmod_shader_scan_character_vertex(blob, size));
    const char* const fixed[] = {"POSITION", "COLOR", "TEXCOORD", "POSITION"};
    const uint32_t fixed_indices[] = {0, 2, 0, 1};
    size = make_isgn(blob, fixed, fixed_indices, 4);
    CHECK(!wsmod_shader_scan_character_vertex(blob, size));
    size = make_dxbc(blob, 1, 3); // a program, no signature
    CHECK(!wsmod_shader_scan_character_vertex(blob, size));
    CHECK(!wsmod_shader_scan_character_vertex(nullptr, 0));
    CHECK(!wsmod_shader_scan_character_vertex("not a shader at all, but long enough", 36));
}

// The lighting's cb1 rows 11-14 as the game had them (debug_log_shadow, 2026-12-16): the map's u and v rows, its
// depth row, and the reach and tap offsets (row 14: taps -1, 0, +1 texel of 4096; w = 1 / 45.25 m squared).
static const float GAME_ROWS[4][4] = {
        {0.0022472f, 0.000689629f, 0.0050865f, 0.66312f},
        {-0.00398523f, 0.00159381f, 0.00360218f, 0.615502f},
        {-9.17712e-12f, -0.000742836f, -0.0004525f, 0.961756f},
        {-0.000244141f, 0.0f, 0.000244141f, 0.000488281f},
    };

static bool near(const float a, const float b, const float tolerance) {
    return a - b < tolerance && b - a < tolerance;
}

// test_shadow_zoom: the zoom fits the shadows' reach (and never reaches further than the game), stops at 4 times,
// gives up on rows that say nothing; and the zoomed viewport puts every point of the map where the changed lookup
// looks for it.
// test_blob_shadow: the hash is FNV-1a over the rows, whatever their pitch; only a 128x128 texture whose pixels hash
// to the blob's is taken for it. (The game's own texture is checked against the hash outside the tests: it is not
// ours to keep in the repository.)
static void test_blob_shadow() {
    CHECK(wsmod_blob_shadow_hash("a", 1, 1, 1) == 0xe40c292cu); // the reference value of FNV-1a 32
    CHECK(wsmod_blob_shadow_hash("", 0, 0, 0) == 0x811c9dc5u);
    static unsigned char tight[128 * 512];
    static unsigned char padded[128 * 600];
    for (size_t y = 0; y < 128; y++) {
        for (size_t x = 0; x < 512; x++) {
            tight[y * 512 + x] = (unsigned char)(x * 7 + y * 13);
            padded[y * 600 + x] = (unsigned char)(x * 7 + y * 13);
        }
        padded[y * 600 + 512] = 0xaa; // padding is not hashed
    }
    CHECK(wsmod_blob_shadow_hash(tight, 512, 128, 512) == wsmod_blob_shadow_hash(padded, 512, 128, 600));
    CHECK(!wsmod_blob_shadow_is(128, 128, tight, 512)); // other pixels
    CHECK(!wsmod_blob_shadow_is(128, 128, tight, 256)); // a pitch shorter than a row
    CHECK(!wsmod_blob_shadow_is(64, 128, tight, 512));
    CHECK(!wsmod_blob_shadow_is(128, 128, nullptr, 512));
}

static void test_shadow_zoom() {
    WSModShadowZoom zoom;
    float reach = 0;
    float game_reach = 0;
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 0, 4, &zoom, &reach, &game_reach));
    CHECK(near(game_reach, 45.25f, 0.05f) && near(reach, game_reach, 0.001f));
    CHECK(near(zoom.scale, 1.69f, 0.01f) && zoom.fade == 0);
    CHECK(near(zoom.offset_u, 0.5f - zoom.scale * GAME_ROWS[0][3], 1e-6f));

    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 30, 4, &zoom, &reach, nullptr));
    CHECK(reach == 30 && near(zoom.scale, 2.48f, 0.01f) && near(zoom.fade, 1.0f / 900, 1e-7f));

    // further than the game: as far as its map's area goes, 90% of the way to its nearest edge (the camera at v
    // 0.6155: 0.3845 x 178.5 m = 68.6 m; at u 0.663: 0.337 x 178.5 = 60.2 m), in 2 m steps
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 100, 4, &zoom, &reach, nullptr));
    CHECK(reach == 54 && near(zoom.fade, 1.0f / (54 * 54), 1e-8f) && zoom.scale > 1.05f && zoom.scale < 1.69f);
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 50, 4, &zoom, &reach, nullptr));
    CHECK(reach == 50 && near(zoom.fade, 1.0f / 2500, 1e-8f));
    // a camera near an edge of the map's area: the game's own reach, never less
    float edge_rows[4][4];
    memcpy(edge_rows, GAME_ROWS, sizeof edge_rows);
    edge_rows[0][3] = 0.95f;
    CHECK(wsmod_shadow_zoom_make(edge_rows, 100, 4, &zoom, &reach, nullptr));
    CHECK(near(reach, 45.25f, 0.05f) && zoom.fade == 0);

    // close: no more than 4 times
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 5, 4, &zoom, nullptr, nullptr));
    CHECK(zoom.scale == 4.0f);
    // an 8192 map: a viewport of at most 16384 zooms it twice at most; the game's reach still fits it (1.69 < 2)
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 5, WSMOD_SHADOW_MAX_VIEWPORT / 8192, &zoom, nullptr, nullptr));
    CHECK(zoom.scale == 2.0f);
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 0, WSMOD_SHADOW_MAX_VIEWPORT / 8192, &zoom, nullptr, nullptr));
    CHECK(near(zoom.scale, 1.69f, 0.01f));
    // a 16384 map: no zoom at all, only the fade, and the game's placement kept (no offset)
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 30, WSMOD_SHADOW_MAX_VIEWPORT / 16384, &zoom, nullptr, nullptr));
    CHECK(zoom.scale == 1.0f && zoom.fade > 0 && zoom.offset_u == 0 && zoom.offset_v == 0);
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 100, WSMOD_SHADOW_MAX_VIEWPORT / 16384, &zoom, &reach, nullptr));
    CHECK(zoom.scale == 1.0f && reach == 54 && zoom.offset_u == 0);
    CHECK(!wsmod_shadow_zoom_make(GAME_ROWS, 0, WSMOD_SHADOW_MAX_VIEWPORT / 16384, &zoom, nullptr, nullptr));

    // nothing usable read back
    const float none[4][4] = {{0}};
    CHECK(!wsmod_shadow_zoom_make(none, 0, 4, &zoom, nullptr, nullptr));
    float no_reach[4][4];
    memcpy(no_reach, GAME_ROWS, sizeof no_reach);
    no_reach[3][3] = 0;
    CHECK(!wsmod_shadow_zoom_make(no_reach, 30, 4, &zoom, nullptr, nullptr));

    // the map and its lookup agree: a point the game would draw at pixel p (clip x through its viewport) is drawn
    // through the zoomed viewport where the changed lookup reads it, uv' * size + the game's half-texel offset
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, 30, 4, &zoom, nullptr, nullptr));
    const float size = 4096;
    const WSModShadowViewport game = {.x = 0.5f, .y = 0.5f, .width = 4096, .height = 4096};
    const WSModShadowViewport zoomed = wsmod_shadow_zoom_viewport(&zoom, size, game);
    CHECK(zoomed.width == 4096 * zoom.scale && zoomed.width <= 16384);
    const float points[][2] = {{0.66312f, 0.615502f}, {0.5f, 0.5f}, {0.9f, 0.2f}, {0.61f, 0.7f}};
    for (size_t i = 0; i < sizeof points / sizeof points[0]; i++) {
        const float u = points[i][0];
        const float v = points[i][1];
        // the game: pixel = uv * size + its top-left; clip from that pixel through its viewport
        const float clip_x = (u * size) / game.width * 2 - 1;
        const float clip_y = (v * size) / game.height * 2 - 1; // the same mapping down the map
        const float drawn_x = zoomed.x + (clip_x + 1) / 2 * zoomed.width;
        const float drawn_y = zoomed.y + (clip_y + 1) / 2 * zoomed.height;
        const float looked_x = (zoom.scale * u + zoom.offset_u) * size + game.x;
        const float looked_y = (zoom.scale * v + zoom.offset_v) * size + game.y;
        CHECK(near(drawn_x, looked_x, 0.01f) && near(drawn_y, looked_y, 0.01f));
    }
    // the camera lands in the middle of the zoomed map
    CHECK(near((zoom.scale * GAME_ROWS[0][3] + zoom.offset_u), 0.5f, 1e-6f));

    // the ground span: the depth row points up, so the ground is wider than the rows' own length says (218.6 m in game)
    const float span_u = wsmod_shadow_zoom_ground_span(GAME_ROWS[0], GAME_ROWS[2]);
    const float span_v = wsmod_shadow_zoom_ground_span(GAME_ROWS[1], GAME_ROWS[2]);
    CHECK(near(span_u, 218.6f, 1.5f) && near(span_v, 218.6f, 1.5f));
    const float no_up[4] = {};
    CHECK(near(wsmod_shadow_zoom_ground_span(GAME_ROWS[0], no_up), 1.0f / sqrtf(0.0022472f * 0.0022472f +
        0.000689629f * 0.000689629f + 0.0050865f * 0.0050865f), 0.01f));
    // the camera's distance: the nearest of the probe's points, sky (-1) left out
    const float probe[] = {-1, 41.5f, 33.2f, -1, 35.0f};
    CHECK(wsmod_shadow_zoom_nearest(probe, 5) == 33.2f);
    const float sky[] = {-1, -1};
    CHECK(wsmod_shadow_zoom_nearest(sky, 2) == 0);
    // the reach: the setting close up, further when zoomed out (in 2 m steps); the game's own (0) stays the game's
    CHECK(wsmod_shadow_zoom_reach(30, 8, 0) == 30);
    CHECK(wsmod_shadow_zoom_reach(30, 0, 0) == 30);
    CHECK(wsmod_shadow_zoom_reach(30, 32, 0) == 46); // 1.4 x 32 = 44.8, stepped up
    CHECK(wsmod_shadow_zoom_reach(0, 32, 46) == 0);
    CHECK(wsmod_shadow_zoom_reach(30, 31.5f, 46) == 46); // 44.1 is within a step: kept
    CHECK(wsmod_shadow_zoom_reach(30, 33, 46) == 48); // 46.2: grows at once
    CHECK(wsmod_shadow_zoom_reach(30, 30, 46) == 42); // 42 is a step less: shrinks
    CHECK(wsmod_shadow_zoom_reach(30, 30, 42) == 42); // and holds there
    CHECK(wsmod_shadow_zoom_reach(30, 8, 32) == 30); // back to the setting
    // zoomed far out, the reach for the camera may pass the game's while its map's area allows: 1.4 x 40 = 56 m
    // asked, 54 m where the area ends
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, wsmod_shadow_zoom_reach(30, 40, 0), 4, &zoom, &reach, nullptr));
    CHECK(reach == 54 && near(zoom.fade, 1.0f / (54 * 54), 1e-8f));
    CHECK(wsmod_shadow_zoom_make(GAME_ROWS, wsmod_shadow_zoom_reach(30, 32, 0), 4, &zoom, &reach, nullptr));
    CHECK(reach == 46 && near(zoom.fade, 1.0f / (46 * 46), 1e-8f));
    // depth bias: smaller with the texels, never below 2
    CHECK(wsmod_shadow_zoom_depth_bias(8, 2.48f) == 3);
    CHECK(wsmod_shadow_zoom_depth_bias(8, 1.69f) == 5);
    CHECK(wsmod_shadow_zoom_depth_bias(8, 4) == 2);
    CHECK(wsmod_shadow_zoom_depth_bias(8, 1) == 8);
    CHECK(wsmod_shadow_zoom_depth_bias(2, 3) == 2);
    CHECK(wsmod_shadow_zoom_depth_bias(-1, 2) == -1);
}

// test_lighting_shaders: the game's lighting shaders are found by checksum (bytes 4-19), with LightSunSkyPS's
// variant; anything else is not one. #49, FillPS and LightPS are ones the game loaded in a frame_probe capture.
static void test_lighting_shaders() {
    const struct {
        const char* checksum;
        WSModLightingRole role;
        int variant;
    } known[] = {
            {"\x0b\x2d\x13\x1b\x24\xb9\xfb\x4b\x97\xd8\xfa\x3f\x9a\x60\x45\xda", WSMOD_LIGHTING_SUN_DEPTH, 49},
            {"\x02\x48\xe0\xf7\x1d\x0d\xaf\x48\x25\xad\x32\x83\x5b\x2e\x1c\xdc", WSMOD_LIGHTING_SUN_DEPTH, 48},
            {"\xdc\x56\xc0\x5d\xf6\x39\xb1\x44\xa3\x05\x4a\x65\xf0\xfd\x89\xa5", WSMOD_LIGHTING_FILL, -1},
            {"\x0a\x24\x62\xc6\x9d\x3e\xd1\x53\xd1\xea\x50\x8d\x23\x6c\xd7\x42", WSMOD_LIGHTING_POINT, -1},
            {"\x00\x83\x8f\x34\xfd\xf3\xde\x36\x84\x88\x5e\x6a\xce\x84\xcc\xbd", WSMOD_LIGHTING_SUN, 44}, // first
            {"\xfa\x60\x18\x07\x72\x20\xfb\xc0\xc4\xbd\xed\x04\x43\x74\xab\x49", WSMOD_LIGHTING_SUN_DEPTH, 64}, // last
        };
    unsigned char code[32] = {'D', 'X', 'B', 'C'};
    for (size_t i = 0; i < sizeof known / sizeof known[0]; i++) {
        memcpy(code + 4, known[i].checksum, 16);
        const WSModLightingShader found = wsmod_lighting_shader(code, sizeof code);
        CHECK(found.role == known[i].role);
        CHECK(found.variant == known[i].variant);
        CHECK(wsmod_lighting_shader(code, 19).role == WSMOD_LIGHTING_NONE); // too short to hold the checksum
        code[0] = 'X';
        CHECK(wsmod_lighting_shader(code, sizeof code).role == WSMOD_LIGHTING_NONE); // not DXBC
        code[0] = 'D';
    }
    memset(code + 4, 0, 16);
    CHECK(wsmod_lighting_shader(code, sizeof code).role == WSMOD_LIGHTING_NONE); // some other shader
    CHECK(wsmod_lighting_shader(code, sizeof code).variant == -1);
    code[4] = 0xfb; // past the last row
    CHECK(wsmod_lighting_shader(code, sizeof code).role == WSMOD_LIGHTING_NONE);
    CHECK(wsmod_lighting_shader(nullptr, 32).role == WSMOD_LIGHTING_NONE);
}


// The draws the rounds tests replay, as the game makes them (from frame_probe captures and ssao's logs), at 3440x1440.
enum { SCENE_A = 0x1000, SCENE_B = 0x2000, PORTRAIT_TARGET = 0x3000 };

static WSModRoundDraw not_lighting() {
    return (WSModRoundDraw)
    {
        .shader = {.role = WSMOD_LIGHTING_NONE, .variant = -1}
    };
}

/// A lighting draw on a full-size target, through the game's half-pixel-offset viewport, reading the depth buffer.
static WSModRoundDraw lighting(const WSModLightingRole role, const int variant, const uintptr_t target) {
    return (WSModRoundDraw)
    {
        .shader = {.role = role, .variant = variant}, .target = target, .target_width = 3440,
        .target_height = 1440, .viewport_x = 0.5f, .viewport_y = 0.5f, .viewport_width = 3440,
        .viewport_height = 1440, .depth_bound = true, .depth_is_buffer = true,
    };
}

/// wsmod_round_step on a draw made here.
static WSModRoundSteps step(WSModRound* round, const WSModRoundDraw draw) {
    return wsmod_round_step(round, &draw);
}

/// The FillPS draw a round opens with: no textures bound.
static WSModRoundDraw empty_fill(const uintptr_t target) {
    WSModRoundDraw draw = lighting(WSMOD_LIGHTING_FILL, -1, target);
    draw.depth_bound = false;
    draw.depth_is_buffer = false;
    return draw;
}

/// The character portrait: LightSunSkyPS#49 on the scene's own target through a small viewport.
static WSModRoundDraw portrait(const uintptr_t target, const float size) {
    WSModRoundDraw draw = lighting(WSMOD_LIGHTING_SUN_DEPTH, 49, target);
    draw.viewport_width = size;
    draw.viewport_height = size;
    return draw;
}

// test_rounds_scene: a scene round opens with FillPS and LightPS draws (undecided), is decided at its first
// LightSunSkyPS, takes the camera at its first hardware-depth LightSunSkyPS only, and ends at the first other draw.
static void test_rounds_scene() {
    WSModRound round = {0};
    WSModRoundSteps steps = step(&round, empty_fill(SCENE_A));
    CHECK(round.open && !round.decided && !steps.decide && !steps.end && !steps.take_camera);
    steps = step(&round, lighting(WSMOD_LIGHTING_FILL, -1, SCENE_A));
    CHECK(!round.decided && !steps.decide);
    steps = step(&round, lighting(WSMOD_LIGHTING_POINT, -1, SCENE_A));
    CHECK(!round.decided && !steps.decide);

    steps = step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 52, SCENE_A));
    CHECK(steps.decide && steps.scene && round.decided && round.scene && steps.take_camera && !steps.end);
    wsmod_round_applied(&round);
    steps = step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 54, SCENE_A));
    CHECK(!steps.decide && !steps.take_camera);
    steps = step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 49, SCENE_A));
    CHECK(!steps.take_camera); // once per round
    steps = step(&round, lighting(WSMOD_LIGHTING_POINT, -1, SCENE_A));
    CHECK(!steps.end && round.open);

    steps = step(&round, not_lighting());
    CHECK(steps.end && steps.ended.applied && steps.ended.scene && steps.ended.target == SCENE_A && !round.open);
    steps = step(&round, not_lighting());
    CHECK(!steps.end); // no round to end
}

// test_rounds_split: a draw in the middle splits the scene's round in two, and each half is decided again; a draw on
// the clutter round's target ends a round straight into the next.
static void test_rounds_split() {
    WSModRound round = {0};
    WSModRoundSteps steps = step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 52, SCENE_A));
    CHECK(steps.decide && steps.scene && steps.take_camera);
    wsmod_round_applied(&round);
    steps = step(&round, not_lighting());
    CHECK(steps.end && steps.ended.applied);
    steps = step(&round, empty_fill(SCENE_A));
    CHECK(round.open && !round.decided && !round.applied);
    steps = step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 54, SCENE_A));
    CHECK(steps.decide && steps.scene && steps.take_camera);

    steps = step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 52, SCENE_B));
    CHECK(steps.end && steps.ended.target == SCENE_A && steps.decide && steps.scene && round.target == SCENE_B);
}

// test_rounds_portrait: the portrait is lit through a 52x52 viewport on the scene's own target straight before the
// scene, with no other draw between: it is a round of its own that is not the scene and gives no camera, and the
// change of viewport starts the scene's round. The 64x64 portrait through an unoffset viewport is not the scene
// either.
static void test_rounds_portrait() {
    WSModRound round = {0};
    WSModRoundSteps steps = step(&round, portrait(SCENE_A, 52));
    CHECK(steps.decide && !steps.scene && !steps.take_camera);
    CHECK(!wsmod_round_swaps(&round, (WSModLightingShader){WSMOD_LIGHTING_SUN_DEPTH, 48}));

    steps = step(&round, empty_fill(SCENE_A));
    CHECK(steps.end && !steps.ended.scene && round.open && !round.decided);
    steps = step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 52, SCENE_A));
    CHECK(steps.decide && steps.scene && steps.take_camera);

    round = (WSModRound)
    {
        0
    };
    WSModRoundDraw draw = portrait(SCENE_A, 64);
    draw.viewport_x = 0;
    draw.viewport_y = 0;
    steps = wsmod_round_step(&round, &draw);
    CHECK(steps.decide && !steps.scene && !steps.take_camera);

    // a 64x64 target of its own is never the scene, even through a viewport that covers it
    round = (WSModRound)
    {
        0
    };
    draw = portrait(PORTRAIT_TARGET, 64);
    draw.target_width = 64;
    draw.target_height = 64;
    steps = wsmod_round_step(&round, &draw);
    CHECK(steps.decide && !steps.scene);
}

// test_rounds_viewport: the game's viewports are offset by half a pixel; within a pixel is still the whole target,
// more than a pixel off is not.
static void test_rounds_viewport() {
    const struct {
        float x, y, width, height;
        bool scene;
    } cases[] = {
            {0, 0, 3440, 1440, true},
            {0.5f, 0.5f, 3440, 1440, true},
            {1, 1, 3439, 1439, true},
            {2, 0.5f, 3440, 1440, false},
            {0.5f, 0.5f, 3438, 1440, false},
            {0.5f, 0.5f, 1720, 720, false},
        };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        WSModRound round = {0};
        WSModRoundDraw draw = lighting(WSMOD_LIGHTING_SUN_DEPTH, 49, SCENE_A);
        draw.viewport_x = cases[i].x;
        draw.viewport_y = cases[i].y;
        draw.viewport_width = cases[i].width;
        draw.viewport_height = cases[i].height;
        const WSModRoundSteps steps = wsmod_round_step(&round, &draw);
        CHECK(steps.decide && steps.scene == cases[i].scene);
    }
}

// test_rounds_leftovers: in some views (water on screen) the scene's round opens with FillPS draws that still have the
// water's linear depth and normals bound from an earlier pass. Deciding there called the whole scene round the
// water's, and the occlusion went missing; it is decided at its LightSunSkyPS, which binds the real ones.
static void test_rounds_leftovers() {
    WSModRound round = {0};
    WSModRoundDraw leftover = lighting(WSMOD_LIGHTING_FILL, -1, SCENE_A);
    leftover.depth_is_buffer = false;
    leftover.normals = 0x9000;
    WSModRoundSteps steps = wsmod_round_step(&round, &leftover);
    CHECK(!steps.decide && !round.decided);
    leftover.shader = (WSModLightingShader)
    {
        WSMOD_LIGHTING_POINT, -1
    };
    steps = wsmod_round_step(&round, &leftover);
    CHECK(!steps.decide && !round.decided);
    steps = step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 48, SCENE_A));
    CHECK(steps.decide && steps.scene && steps.take_camera);
    wsmod_round_applied(&round);
    CHECK(wsmod_round_swaps(&round, (WSModLightingShader){WSMOD_LIGHTING_SUN_DEPTH, 48}));

    // a round of FillPS and LightPS alone is never decided, and gets nothing
    round = (WSModRound)
    {
        0
    };
    (void)step(&round, lighting(WSMOD_LIGHTING_FILL, -1, SCENE_A));
    (void)step(&round, lighting(WSMOD_LIGHTING_POINT, -1, SCENE_A));
    steps = step(&round, not_lighting());
    CHECK(steps.end && !steps.ended.decided && !steps.ended.applied);
}

// test_rounds_water: the water is lit (LightSunSkyPS#14) from a linear depth of its own, not a depth buffer; a round
// whose deciding draw binds no depth at all is not the scene either.
static void test_rounds_water() {
    WSModRound round = {0};
    WSModRoundDraw water = lighting(WSMOD_LIGHTING_SUN, 14, SCENE_B);
    water.depth_is_buffer = false;
    WSModRoundSteps steps = wsmod_round_step(&round, &water);
    CHECK(steps.decide && !steps.scene && !steps.take_camera);

    round = (WSModRound)
    {
        0
    };
    WSModRoundDraw bare = lighting(WSMOD_LIGHTING_SUN_DEPTH, 49, SCENE_A);
    bare.depth_bound = false;
    bare.depth_is_buffer = false;
    steps = wsmod_round_step(&round, &bare);
    CHECK(steps.decide && !steps.scene);
}

// test_rounds_swaps: only even LightSunSkyPS variants are swapped for their partner, and only while the round's
// occlusion is in the alpha.
static void test_rounds_swaps() {
    WSModRound round = {0};
    (void)step(&round, lighting(WSMOD_LIGHTING_SUN_DEPTH, 49, SCENE_A));
    CHECK(!wsmod_round_swaps(&round, (WSModLightingShader){WSMOD_LIGHTING_SUN_DEPTH, 48})); // not applied yet
    wsmod_round_applied(&round);
    CHECK(wsmod_round_swaps(&round, (WSModLightingShader){WSMOD_LIGHTING_SUN_DEPTH, 48}));
    CHECK(wsmod_round_swaps(&round, (WSModLightingShader){WSMOD_LIGHTING_SUN_DEPTH, 52}));
    CHECK(wsmod_round_swaps(&round, (WSModLightingShader){WSMOD_LIGHTING_SUN, 14}));
    CHECK(wsmod_round_swaps(&round, (WSModLightingShader){WSMOD_LIGHTING_SUN, 0}));
    CHECK(!wsmod_round_swaps(&round, (WSModLightingShader){WSMOD_LIGHTING_SUN_DEPTH, 49}));
    CHECK(!wsmod_round_swaps(&round, (WSModLightingShader){WSMOD_LIGHTING_SUN_DEPTH, 95}));
    CHECK(!wsmod_round_swaps(&round, (WSModLightingShader){WSMOD_LIGHTING_SUN_DEPTH, 96})); // out of range
    CHECK(!wsmod_round_swaps(&round, (WSModLightingShader){WSMOD_LIGHTING_POINT, -1}));
    CHECK(!wsmod_round_swaps(&round, (WSModLightingShader){WSMOD_LIGHTING_FILL, -1}));
    (void)step(&round, not_lighting());
    CHECK(!wsmod_round_swaps(&round, (WSModLightingShader){WSMOD_LIGHTING_SUN_DEPTH, 48})); // round over
}

// test_near_characters: a character's first bone, taken through a light matrix made from the lighting's rows, comes
// back at its view-space place; the player is the nearest body on the screen's middle line, not one off to the side or
// behind the camera; the radius is inclusive.
static void test_near_characters() {
    // a light matrix to clip space that agrees with GAME_ROWS for a camera at the world's origin (view = world)
    float light[4][4] = {{0}};
    for (int i = 0; i < 3; i++) {
        light[0][i] = 2 * GAME_ROWS[0][i];
        light[1][i] = -2 * GAME_ROWS[1][i];
        light[2][i] = GAME_ROWS[2][i];
    }
    light[0][3] = 2 * GAME_ROWS[0][3] - 1;
    light[1][3] = 1 - 2 * GAME_ROWS[1][3];
    light[2][3] = GAME_ROWS[2][3];
    light[3][3] = 1;
    const float bone[3][4] = {{0.2f, 0, 0, 1.5f}, {0, 1, 0, -1.2f}, {0, 0, 1, -9.0f}}; // rotation is ignored
    float view[3];
    CHECK(wsmod_near_characters_view(light, bone, GAME_ROWS, view));
    CHECK(near(view[0], 1.5f, 0.01f) && near(view[1], -1.2f, 0.01f) && near(view[2], -9.0f, 0.01f));
    // a w of 2 throughout is the same point
    float doubled[4][4];
    for (int r = 0; r < 4; r++) {
        for (int i = 0; i < 4; i++) {
            doubled[r][i] = 2 * light[r][i];
        }
    }
    CHECK(wsmod_near_characters_view(doubled, bone, GAME_ROWS, view) && near(view[2], -9.0f, 0.01f));
    const float flat[4][4] = {{0}};
    CHECK(!wsmod_near_characters_view(flat, bone, GAME_ROWS, view)); // w of 0
    CHECK(!wsmod_near_characters_view(light, bone, flat, view)); // rows that cannot be inverted

    const float bodies[][3] = {
            {4.0f, -1, -3}, // off to the side
            {0.3f, -1.5f, 2.0f}, // behind the camera
            {-0.4f, -1.4f, -8.0f}, // the player
            {0.2f, -1.0f, -20.0f}, // further along the same line
            {0.06f, -6.57f, -7.43f}, // low on the screen, nearer the camera (seen in game, 2026-12-16)
            {-1.3f, -9.07f, -3.6f}, // the same
        };
    CHECK(wsmod_near_characters_player(bodies, 6) == 2);
    CHECK(wsmod_near_characters_player(bodies, 2) == -1);
    CHECK(wsmod_near_characters_player(bodies, 0) == -1);
    const float centre[3] = {0, 0, -8};
    const float edge[3] = {0, 6, -8};
    const float past[3] = {0, 6.01f, -8};
    CHECK(wsmod_near_characters_within(edge, centre, 6) && !wsmod_near_characters_within(past, centre, 6));
}

// ---------------------------------------------------------------------------------------------------------------
// every feature's options: the same checks for each, then each feature's own rules

typedef bool (*OptionsRead)(const WSModIniSection* section, void* out, char* err, size_t err_size);

#define OPTIONS_READER(name, type, read) \
    static bool name(const WSModIniSection* section, void* out, char* err, size_t err_size) { \
        return read(section, (type*)out, err, err_size); \
    }
OPTIONS_READER(read_ssao, WSModSsaoOptions, wsmod_ssao_options_read)
OPTIONS_READER(read_shadows, WSModShadowsOptions, wsmod_shadows_options_read)
OPTIONS_READER(read_event_tracer, WSModEventTracerOptions, wsmod_event_tracer_options_read)
OPTIONS_READER(read_sender_tracer, WSModSenderTracerOptions, wsmod_sender_tracer_options_read)
OPTIONS_READER(read_frame_probe, WSModFrameProbeOptions, wsmod_frame_probe_options_read)
OPTIONS_READER(read_winhttp_timeout, WSModWinhttpTimeoutOptions, wsmod_winhttp_timeout_options_read)
OPTIONS_READER(read_packet_probe, WSModPacketProbeOptions, wsmod_packet_probe_options_read)
OPTIONS_READER(read_packet_log, WSModPacketLogOptions, wsmod_packet_log_options_read)
OPTIONS_READER(read_message_injector, WSModMessageInjectorOptions, wsmod_message_injector_options_read)
OPTIONS_READER(read_url_mapper, WSModUrlMapperOptions, wsmod_url_mapper_options_read)
OPTIONS_READER(read_custom_server, WSModCustomServerOptions, wsmod_custom_server_options_read)

// room for any feature's options
static alignas(16) unsigned char g_options_a[16384];
static alignas(16) unsigned char g_options_b[16384];

// read_options: parses "[name]\n" + `body` and reads the section with `read` into `out`. Returns whether the section
// was accepted; a document that does not parse is a test failure.
static bool read_options(const char* name, const char* body, const OptionsRead read, void* out, char* err,
                         const size_t err_size) {
    static char file[16384];
    snprintf(file, sizeof file, "[%s]\n%s", name, body);
    WSModIni ini;
    char ini_err[160];
    if (!wsmod_ini_parse(file, &ini, ini_err, sizeof ini_err)) {
        printf("FAIL %s: ini did not parse: %s\n", name, ini_err);
        failures++;
        return false;
    }
    const WSModIniSection section = {&ini, name};
    const bool ok = read(&section, out, err, err_size);
    wsmod_ini_free(&ini);
    return ok;
}

// is_key: whether the `length` characters at `text` are one of `keys`
static bool is_key(const char* const* keys, const char* text, const size_t length) {
    for (; *keys; keys++) {
        if (strlen(*keys) == length && !strncmp(*keys, text, length)) {
            return true;
        }
    }
    return false;
}

// key_line: if `line` is "key = ..." or "# key = ...", the key's length and where it starts; else 0
static size_t key_line(const char* line, const char** key) {
    const char* at = !strncmp(line, "# ", 2) ? line + 2 : line;
    size_t n = 0;
    while ((at[n] >= 'a' && at[n] <= 'z') || (at[n] >= '0' && at[n] <= '9') || at[n] == '_') {
        n++;
    }
    if (n == 0 || strncmp(at + n, " =", 2) != 0) {
        return 0;
    }
    if ((n == 3 && !strncmp(at, "yes", 3)) || (n == 2 && !strncmp(at, "no", 2))) {
        return 0; // help text such as "# yes = log ...", not a key
    }
    *key = at;
    return n;
}

// check_options: the checks every feature's options get.
// - Each key is shown in the default text (unless `text_sets_values`: url_mapper's rules), each "key =" line there
//   is a key, and none is commented out: a new settings.ini shows every setting with its value.
// - The default text reads back as the defaults (what an empty section gives), unless `text_sets_values` (the text
//   is meant to set values: url_mapper's rules).
static void check_options(const char* name, const char* const* keys, const char* text, const OptionsRead read,
                          const size_t size, const bool text_sets_values) {
    char err[256];
    for (const char* const* key = keys; *key && !text_sets_values; key++) {
        bool shown = false;
        for (const char* line = text; *line; line = strchr(line, '\n') + 1) {
            const char* found = nullptr;
            const size_t n = key_line(line, &found);
            shown |= n == strlen(*key) && !strncmp(found, *key, n);
        }
        if (!shown) {
            printf("FAIL %s: key %s is not shown in the default text\n", name, *key);
            failures++;
        }
    }
    for (const char* line = text; *line; line = strchr(line, '\n') + 1) {
        const char* found = nullptr;
        const size_t n = key_line(line, &found);
        if (n && !is_key(keys, found, n)) {
            printf("FAIL %s: the default text shows \"%.*s\", which is not a key\n", name, (int)n, found);
            failures++;
        }
        if (n && line[0] == '#') {
            printf("FAIL %s: the default text has %.*s commented out\n", name, (int)n, found);
            failures++;
        }
    }

    CHECK(size <= sizeof g_options_a);
    if (!read_options(name, "", read, g_options_a, err, sizeof err)) {
        printf("FAIL %s: an empty section was rejected: %s\n", name, err);
        failures++;
    }
    memset(g_options_b, 0xa5, size);
    if (!read_options(name, text, read, g_options_b, err, sizeof err)) {
        printf("FAIL %s: the default text was rejected: %s\n", name, err);
        failures++;
    }
    else if (!text_sets_values && memcmp(g_options_a, g_options_b, size)) {
        printf("FAIL %s: the default text does not read back as the defaults\n", name);
        failures++;
    }
}

// rejects: `body` in [name] is refused with a message that contains `reason`
static bool rejects(const char* name, const OptionsRead read, const char* body, const char* reason) {
    char err[256] = "";
    if (read_options(name, body, read, g_options_b, err, sizeof err)) {
        printf("FAIL %s: accepted %s", name, body);
        failures++;
        return false;
    }
    if (!strstr(err, reason)) {
        printf("FAIL %s: rejected %s with \"%s\", expected \"%s\"\n", name, body, err, reason);
        failures++;
        return false;
    }
    return true;
}

static void test_options() {
    char err[256];
    check_options("ssao", WSMOD_SSAO_KEYS, WSMOD_SSAO_DEFAULT_SETTINGS, read_ssao, sizeof(WSModSsaoOptions), false);
    check_options("shadows", WSMOD_SHADOWS_KEYS, WSMOD_SHADOWS_DEFAULT_SETTINGS, read_shadows,
                  sizeof(WSModShadowsOptions), false);
    check_options("event_tracer", WSMOD_EVENT_TRACER_KEYS, WSMOD_EVENT_TRACER_DEFAULT_SETTINGS, read_event_tracer,
                  sizeof(WSModEventTracerOptions), false);
    check_options("sender_tracer", WSMOD_SENDER_TRACER_KEYS, WSMOD_SENDER_TRACER_DEFAULT_SETTINGS, read_sender_tracer,
                  sizeof(WSModSenderTracerOptions), false);
    check_options("frame_probe", WSMOD_FRAME_PROBE_KEYS, WSMOD_FRAME_PROBE_DEFAULT_SETTINGS, read_frame_probe,
                  sizeof(WSModFrameProbeOptions), false);
    check_options("winhttp_timeout", WSMOD_WINHTTP_TIMEOUT_KEYS, WSMOD_WINHTTP_TIMEOUT_DEFAULT_SETTINGS,
                  read_winhttp_timeout, sizeof(WSModWinhttpTimeoutOptions), false);
    check_options("packet_probe", WSMOD_PACKET_PROBE_KEYS, WSMOD_PACKET_PROBE_DEFAULT_SETTINGS, read_packet_probe,
                  sizeof(WSModPacketProbeOptions), false);
    check_options("packet_log", WSMOD_PACKET_LOG_KEYS, WSMOD_PACKET_LOG_DEFAULT_SETTINGS, read_packet_log,
                  sizeof(WSModPacketLogOptions), false);
    check_options("message_injector", WSMOD_MESSAGE_INJECTOR_KEYS, WSMOD_MESSAGE_INJECTOR_DEFAULT_SETTINGS,
                  read_message_injector, sizeof(WSModMessageInjectorOptions), false);
    check_options("url_mapper", WSMOD_URL_MAPPER_KEYS, WSMOD_URL_MAPPER_DEFAULT_SETTINGS, read_url_mapper,
                  sizeof(WSModUrlMapperOptions), true);
    check_options("custom_server", WSMOD_CUSTOM_SERVER_KEYS, WSMOD_CUSTOM_SERVER_DEFAULT_SETTINGS, read_custom_server,
                  sizeof(WSModCustomServerOptions), false);

    // ssao: the defaults, values out of range, the detail pass off
    WSModSsaoOptions ssao;
    CHECK(read_options("ssao", "", read_ssao, &ssao, err, sizeof err) && ssao.strength == 250 &&
        ssao.radius_cm == 350 && ssao.direct_light_percent == 50 && ssao.enable_detail_pass && ssao.detail_strength == 250 &&
        ssao.detail_radius_cm == 50 && ssao.fade_distance_m == 300 && ssao.detail_fade_distance_m == 100 &&
        !ssao.half_resolution && !ssao.debug_show_ao && !ssao.debug_log_cost &&
        !ssao.debug_ao_trace);
    CHECK(rejects("ssao", read_ssao, "strength = 401\n", "line 2: strength: expected a number from 0 to 400"));
    CHECK(rejects("ssao", read_ssao, "radius_cm = 9\n", "line 2: radius_cm"));
    CHECK(rejects("ssao", read_ssao, "detail_radius_cm = 201\n", "line 2: detail_radius_cm"));
    CHECK(rejects("ssao", read_ssao, "fade_distance_m = 9\n", "line 2: fade_distance_m"));
    CHECK(rejects("ssao", read_ssao, "detail_fade_distance_m = 301\n", "line 2: detail_fade_distance_m"));
    CHECK(rejects("ssao", read_ssao, "direct_light_percent = 101\n", "line 2: direct_light_percent"));
    CHECK(read_options("ssao", "enable_detail_pass = no\nhalf_resolution = yes\n", read_ssao, &ssao, err,
        sizeof err) && !ssao.enable_detail_pass && ssao.half_resolution);

    // shadows: the sizes offered are kept, another size in range is not an error but the game's size is used
    WSModShadowsOptions shadows;
    CHECK(read_options("shadows", "", read_shadows, &shadows, err, sizeof err) && shadows.map_size == 8192 &&
        shadows.shadow_darkness_percent == 30 && !shadows.map_size_ignored);
    CHECK(read_options("shadows", "map_size = 16384\n", read_shadows, &shadows, err, sizeof err) &&
        shadows.map_size == 16384 && !shadows.map_size_ignored);
    CHECK(read_options("shadows", "map_size = 0\n", read_shadows, &shadows, err, sizeof err) &&
        shadows.map_size == 0 && !shadows.map_size_ignored);
    CHECK(read_options("shadows", "map_size = 5000\n", read_shadows, &shadows, err, sizeof err) &&
        shadows.map_size == 0 && shadows.map_size_ignored == 5000);
    CHECK(rejects("shadows", read_shadows, "map_size = 16385\n", "line 2: map_size"));
    CHECK(rejects("shadows", read_shadows, "shadow_darkness_percent = 101\n", "line 2: shadow_darkness_percent"));

    // the small ones: their defaults and ranges
    WSModFrameProbeOptions frame_probe;
    CHECK(read_options("frame_probe", "", read_frame_probe, &frame_probe, err, sizeof err) && frame_probe.frames == 1);
    CHECK(rejects("frame_probe", read_frame_probe, "frames = 0\n", "expected a number from 1 to 8"));
    WSModWinhttpTimeoutOptions winhttp;
    CHECK(read_options("winhttp_timeout", "", read_winhttp_timeout, &winhttp, err, sizeof err) &&
        winhttp.timeout_ms == 10000 && !winhttp.log_requests);
    CHECK(rejects("winhttp_timeout", read_winhttp_timeout, "timeout_ms = 999\n", "from 1000 to 600000"));
    WSModPacketProbeOptions packet_probe;
    CHECK(read_options("packet_probe", "", read_packet_probe, &packet_probe, err, sizeof err) &&
        packet_probe.dump_first == 12 && !packet_probe.log_ids);
    CHECK(rejects("event_tracer", read_event_tracer, "messages_only = maybe\n", "line 2: messages_only"));
    CHECK(rejects("sender_tracer", read_sender_tracer, "stack = 2\n", "line 2: stack"));

    // packet_log: on by default, its lists, and a bad list named with its line
    static WSModPacketLogOptions packet_log;
    CHECK(read_options("packet_log", "", read_packet_log, &packet_log, err, sizeof err) && packet_log.incoming &&
        packet_log.outgoing && packet_log.log_keys && packet_log.unwrap && packet_log.dump_bytes == 32 &&
        packet_log.limit == 500 && packet_log.full.count == 0 && packet_log.skip.count == 0);
    CHECK(read_options("packet_log", "full = 0x0111, 0x098b\n", read_packet_log, &packet_log, err, sizeof err) &&
        packet_log.full.count == 2 && wsmod_number_list_contains(&packet_log.full, 0x098b));
    CHECK(rejects("packet_log", read_packet_log, "skip = 0x10000\n", "line 2: skip: not a message number"));
    CHECK(rejects("packet_log", read_packet_log, "limit = 0\n", "line 2: limit"));

    // message_injector: no id, or 0, means none (the feature then does nothing); a bad id or patch is named with its line
    static WSModMessageInjectorOptions injector;
    CHECK(read_options("message_injector", "", read_message_injector, &injector, err, sizeof err) &&
        injector.id == 0 && injector.size == 256 && !injector.deliver && injector.delay_seconds == 5 &&
        injector.count == 1 && injector.patch.count == 0);
    CHECK(read_options("message_injector", "id = 0x00c7\npatch = 0x10=2a000000, 0x20=01\n", read_message_injector,
        &injector, err, sizeof err) && injector.id == 0xc7 && injector.patch.count == 2);
    CHECK(read_options("message_injector", "id = 199\n", read_message_injector, &injector, err, sizeof err) &&
        injector.id == 199);
    CHECK(read_options("message_injector", "id = 0\n", read_message_injector, &injector, err, sizeof err) &&
        injector.id == 0);
    CHECK(rejects("message_injector", read_message_injector, "id = -1\n", "line 2: id: expected a message number"));
    CHECK(rejects("message_injector", read_message_injector, "id = 0x100000\n", "line 2: id"));
    CHECK(rejects("message_injector", read_message_injector, "id = 0xc7x\n", "line 2: id"));
    CHECK(rejects("message_injector", read_message_injector, "patch = 0x10=zz\n", "line 2: patch: bytes must be"));
    CHECK(rejects("message_injector", read_message_injector, "size = 15\n", "line 2: size"));

    // url_mapper: the default text is the Bezgelor rules; an empty section or an empty rule has none; malformed rules are refused
    static WSModUrlMapperOptions urls;
    CHECK(read_options("url_mapper", WSMOD_URL_MAPPER_DEFAULT_SETTINGS, read_url_mapper, &urls, err, sizeof err) &&
        urls.rule_count == 9 && !strcmp(urls.rules[0].from, "http://static.wildstar-online.com/banners/") &&
        !strcmp(urls.rules[0].to, "http://bezgelor.com/banners/") &&
        !strcmp(urls.rules[4].from, "wildstar.patcher.ncsoft.com") && !strcmp(urls.rules[4].to, "bezgelor.com"));
    CHECK(read_options("url_mapper", "", read_url_mapper, &urls, err, sizeof err) && urls.rule_count == 0);
    CHECK(read_options("url_mapper", "replace =\nreplace_2 = ab -> x\n", read_url_mapper, &urls, err, sizeof err) &&
        urls.rule_count == 1 && !strcmp(urls.rules[0].from, "ab"));
    CHECK(read_options("url_mapper", "replace_12 = abc -> xy\n", read_url_mapper, &urls, err, sizeof err) &&
        urls.rule_count == 1 && !strcmp(urls.rules[0].from, "abc") && !strcmp(urls.rules[0].to, "xy"));
    CHECK(rejects("url_mapper", read_url_mapper, "replace = ab -> xyz\n", "line 2: replace: the new text is 3"));
    CHECK(rejects("url_mapper", read_url_mapper, "replace_3 = no arrow\n", "line 2: replace_3: expected old text"));
    CHECK(rejects("url_mapper", read_url_mapper, "replace = -> x\n", "expected old text -> new text"));
}

int main() {
    test_byte_pattern();
    test_ini();
    test_manifest_ok();
    test_manifest_errors();
    test_custom_server_options();
    test_options();
    test_args_fixer();
    test_cmdline_supply();
    test_cmdline_words();
    test_text();
    test_event_format();
    test_message_patch();
    test_number_list();
    test_packed_world();
    test_object_ids();
    test_frame_record();
    test_lighting_shaders();
    test_shader_scan();
    test_shader_scan_character();
    test_blob_shadow();
    test_shadow_zoom();
    test_near_characters();
    test_rounds_scene();
    test_rounds_split();
    test_rounds_portrait();
    test_rounds_viewport();
    test_rounds_leftovers();
    test_rounds_water();
    test_rounds_swaps();
    puts(failures ? "FAILED" : "all tests passed");
    return failures != 0;
}
