// packet_log.c - hooks the game's packet decryption and encryption and logs what passes through
//
// Both detours work in place on the buffer the game gives them, as the game's own cipher does. The decrypt detour
// logs after the game has decrypted; the encrypt detour logs before the game encrypts. Everything passes straight
// through to the game. Each function is hooked only if its first bytes are the ones this build is known to have.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "packet_log.h"

#include "../../platform/game_image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"
#include "../../utils/byte_pattern.h"

#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// RVAs from the decompilation of the 2018 client (build 16042), each with the bytes expected at its start. Both take
// (cipher object, buffer, length in bytes) and work on the buffer in place. The cipher object holds a 128-byte key at
// +0x28 and the 8-byte running state at +0xa8.
constexpr uint32_t DECRYPT_RVA = 0xc2de0;
#define DECRYPT_PROLOGUE "48 89 6C 24 18 48 89 74 24 20 57 4C 8B 91 A8 00"
constexpr uint32_t ENCRYPT_RVA = 0xc2d10;
#define ENCRYPT_PROLOGUE "48 89 5C 24 10 48 89 74 24 18 48 89 7C 24 20 4C"

constexpr uint64_t CIPHER_KEY_OFFSET = 0x28;
constexpr size_t CIPHER_KEY_BYTES = 128;
constexpr size_t TRACKED_CIPHERS = 8; // cipher objects whose key has been written
constexpr uint32_t DEFAULT_DUMP_BYTES = 32;
constexpr uint32_t MAX_DUMP_BYTES = 256;
constexpr uint32_t DEFAULT_LIMIT = 500;
constexpr uint32_t MAX_LIMIT = 1000000;

static const char* const KEYS[] = {"incoming", "outgoing", "dump_bytes", "limit", "log_keys", nullptr};

static void (*g_real_decrypt)(void*, uint8_t*, uint32_t);
static void (*g_real_encrypt)(void*, uint8_t*, uint32_t);
static bool g_log_keys;
static uint32_t g_dump_bytes;
static uint32_t g_limit;
static _Atomic uint32_t g_logged; // packets written so far, both directions

static struct {
    uint64_t cipher; // the cipher object's address
    uint64_t key_hash; // a hash of the key last written for it
} g_tracked[TRACKED_CIPHERS];

static size_t g_tracked_count;

/// A hash of some bytes, to tell whether a cipher's key has changed since it was written.
///
/// @param bytes  The bytes.
/// @param size   How many.
/// @return The 64-bit FNV-1a hash.
static uint64_t hash_bytes(const uint8_t* bytes, const size_t size) {
    uint64_t hash = 14695981039346656037ull;
    for (size_t i = 0; i < size; i++) {
        hash = (hash ^ bytes[i]) * 1099511628211ull;
    }
    return hash;
}

/// Writes a cipher's key and state to the log if this is the first time it is used or its key has changed.
///
/// @param cipher  The cipher object the game passed.
static void log_key_if_new(void* cipher) {
    uint8_t key[CIPHER_KEY_BYTES + 8];
    const uint64_t address = (uint64_t)(uintptr_t)cipher;
    if (!wsmod_memory_read(address + CIPHER_KEY_OFFSET, key, CIPHER_KEY_BYTES) ||
        !wsmod_memory_read(address + 0xa8, key + CIPHER_KEY_BYTES, 8)) {
        return;
    }
    const uint64_t hash = hash_bytes(key, CIPHER_KEY_BYTES);
    size_t slot = g_tracked_count;
    for (size_t i = 0; i < g_tracked_count; i++) {
        if (g_tracked[i].cipher == address) {
            slot = i;
        }
    }
    if (slot < g_tracked_count && g_tracked[slot].key_hash == hash) {
        return;
    }
    if (slot == g_tracked_count) {
        if (g_tracked_count == TRACKED_CIPHERS) {
            return;
        }
        g_tracked_count++;
    }
    g_tracked[slot].cipher = address;
    g_tracked[slot].key_hash = hash;
    char text[CIPHER_KEY_BYTES * 2 + 1];
    for (size_t i = 0; i < CIPHER_KEY_BYTES; i++) {
        snprintf(text + i * 2, 3, "%02x", key[i]);
    }
    wsmod_log("packet_log: cipher 0x%llx key %s", (unsigned long long)address, text);
}

/// Writes one packet to the log: direction, the cipher it went through, length, the number in its first two bytes and
/// the first bytes as hex.
///
/// @param direction  "in" or "out".
/// @param cipher     The cipher object, to tell connections apart.
/// @param buffer     The packet in the clear.
/// @param length     Its length in bytes.
static void log_packet(const char* direction, void* cipher, const uint8_t* buffer, const uint32_t length) {
    if (atomic_fetch_add(&g_logged, 1) >= g_limit) {
        return;
    }
    if (g_log_keys) {
        log_key_if_new(cipher);
    }
    char text[MAX_DUMP_BYTES * 3 + 1] = "";
    const uint32_t shown = length < g_dump_bytes ? length : g_dump_bytes;
    for (uint32_t i = 0; i < shown; i++) {
        snprintf(text + i * 3, 4, "%02x ", buffer[i]);
    }
    const unsigned number = length >= 2 ? (unsigned)(buffer[0] | buffer[1] << 8) : 0;
    wsmod_log("packet_log: %s cipher 0x%llx %u bytes number 0x%04x %s%s", direction,
              (unsigned long long)(uintptr_t)cipher, (unsigned)length, number, text, shown < length ? "..." : "");
}

/// Replacement for the game's decrypt function: lets the game decrypt the buffer in place, then logs the result.
///
/// @param cipher  The cipher object, passed through.
/// @param buffer  The packet, encrypted when called and decrypted when the game is done. Passed through.
/// @param length  Its length in bytes, passed through.
static void decrypt_detour(void* cipher, uint8_t* buffer, const uint32_t length) {
    g_real_decrypt(cipher, buffer, length);
    log_packet("in ", cipher, buffer, length);
}

/// Replacement for the game's encrypt function: logs the packet in the clear, then lets the game encrypt it.
///
/// @param cipher  The cipher object, passed through.
/// @param buffer  The packet, in the clear when called. Passed through.
/// @param length  Its length in bytes, passed through.
static void encrypt_detour(void* cipher, uint8_t* buffer, const uint32_t length) {
    log_packet("out", cipher, buffer, length);
    g_real_encrypt(cipher, buffer, length);
}

/// Checks that the game's code at an RVA starts with the bytes this build is known to have there.
///
/// @param rva       The function's RVA.
/// @param prologue  The bytes expected at its start, as a byte pattern.
/// @return True if the code is the expected one.
static bool prologue_matches(const uint32_t rva, const char* prologue) {
    WSModBytePattern expected;
    const void* actual = wsmod_game_image_rva_to_ptr(rva, WSMOD_MAX_PATTERN_BYTES);
    return actual && wsmod_byte_pattern_parse(prologue, &expected) && wsmod_byte_pattern_match(&expected, actual);
}

/// Reads the settings, checks the game's code and hooks the directions asked for.
///
/// @param settings  The [packet_log] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    bool incoming = true, outgoing = true, log_keys = true;
    uint32_t dump_bytes = DEFAULT_DUMP_BYTES, limit = DEFAULT_LIMIT;
    char error[160];
    if (!wsmod_ini_section_flag(settings, "incoming", &incoming, error, sizeof error) ||
        !wsmod_ini_section_flag(settings, "outgoing", &outgoing, error, sizeof error) ||
        !wsmod_ini_section_flag(settings, "log_keys", &log_keys, error, sizeof error) ||
        !wsmod_ini_section_uint(settings, "dump_bytes", 0, MAX_DUMP_BYTES, &dump_bytes, error, sizeof error) ||
        !wsmod_ini_section_uint(settings, "limit", 1, MAX_LIMIT, &limit, error, sizeof error)) {
        wsmod_log("packet_log: [packet_log] rejected, nothing changed (%s)", error);
        return;
    }
    if ((incoming && !prologue_matches(DECRYPT_RVA, DECRYPT_PROLOGUE)) ||
        (outgoing && !prologue_matches(ENCRYPT_RVA, ENCRYPT_PROLOGUE))) {
        wsmod_log("packet_log: the cipher is not where this build expects, nothing hooked");
        return;
    }
    g_log_keys = log_keys;
    g_dump_bytes = dump_bytes;
    g_limit = limit;
    if ((incoming && !wsmod_hook_install(DECRYPT_RVA, (void*)decrypt_detour, (void**)&g_real_decrypt)) ||
        (outgoing && !wsmod_hook_install(ENCRYPT_RVA, (void*)encrypt_detour, (void**)&g_real_encrypt))) {
        wsmod_log("packet_log: hooking failed, packets will not be logged");
        return;
    }
    wsmod_log("packet_log: logging %s%s%s, the first %u packets, %u bytes each%s",
              incoming ? "incoming" : "", incoming && outgoing ? " and " : "", outgoing ? "outgoing" : "",
              (unsigned)limit, (unsigned)dump_bytes, log_keys ? ", with keys" : "");
}

const WSModFeature wsmod_packet_log_feature = {
        .name = "packet_log",
        .enabled_by_default = false,
        .description =
        "# Off by default. A diagnostic for mapping the protocol: every packet the game receives (decrypted) or sends\n"
        "# (before encryption) is written to wsmod.log with its number and first bytes, and each connection's key is\n"
        "# written once. Changes nothing about the game.\n",
        .default_settings =
        "# log what the game receives\n"
        "# incoming = yes\n"
        "# log what the game sends\n"
        "# outgoing = yes\n"
        "# how many bytes of each packet to show (0-256)\n"
        "# dump_bytes = 32\n"
        "# stop after this many packets, both directions together (1-1000000)\n"
        "# limit = 500\n"
        "# write each connection's key the first time it is used\n"
        "# log_keys = yes\n",
        .keys = KEYS,
        .apply = apply,
    };
