// packet_log.c - hooks the game's packet decryption and encryption and logs what passes through
//
// Both detours work in place on the buffer the game gives them, as the game's own cipher does. The decrypt detour
// logs after the game has decrypted; the encrypt detour logs before the game encrypts. Everything passes straight
// through to the game. Each function is hooked only if its first bytes are the ones this build is known to have.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "packet_log.h"

#include "number_list.h"
#include "options.h"
#include "packed_world.h"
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
static constexpr uint32_t DECRYPT_RVA = 0xc2de0;
#define DECRYPT_PROLOGUE "48 89 6C 24 18 48 89 74 24 20 57 4C 8B 91 A8 00"
static constexpr uint32_t ENCRYPT_RVA = 0xc2d10;
#define ENCRYPT_PROLOGUE "48 89 5C 24 10 48 89 74 24 18 48 89 7C 24 20 4C"

static constexpr uint64_t CIPHER_KEY_OFFSET = 0x28;
static constexpr size_t CIPHER_KEY_BYTES = 128;
static constexpr size_t TRACKED_CIPHERS = 8; // cipher objects whose key has been written
static constexpr size_t LINE_BYTES = 240; // payload bytes per log line: the log cuts a line at 1024 characters

/// The game's packet cipher (decrypt and encrypt have the same form): works on `buffer`, `length` bytes, in place,
/// with the connection's cipher object.
typedef void Cipher(void* cipher, uint8_t* buffer, uint32_t length);

// declared through the type, so the compiler checks that each detour matches the game's function
static Cipher decrypt_detour;
static Cipher encrypt_detour;

static Cipher* g_real_decrypt;
static Cipher* g_real_encrypt;
static bool g_log_keys;
static uint32_t g_dump_bytes;
static uint32_t g_limit;
static bool g_unwrap;
static WSModNumberList g_full; // message numbers shown in full
static WSModNumberList g_skip; // message numbers not logged at all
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

/// Writes a packet to the log: a line with the direction, the cipher it went through, the message number, the payload
/// length and the first bytes of the payload as hex, then further lines for the rest (each line holds LINE_BYTES
/// bytes, as the log cuts longer ones). A number in the `full` list shows up to WSMOD_PACKET_LOG_MAX_FULL_BYTES bytes.
///
/// @param direction  "in" or "out".
/// @param cipher     The cipher object, to tell connections apart.
/// @param label      Words naming the message, such as "number 0x0111" or "inner 0x082d of 0x038c".
/// @param number     The message number, to pick how much to show.
/// @param payload    The message after its number.
/// @param size       Its length in bytes.
static void write_line(const char* direction, void* cipher, const char* label, const uint16_t number,
                       const uint8_t* payload, const size_t size) {
    const size_t limit = wsmod_number_list_contains(&g_full, number) ? WSMOD_PACKET_LOG_MAX_FULL_BYTES : g_dump_bytes;
    const size_t shown = size < limit ? size : limit;
    for (size_t from = 0; from == 0 || from < shown; from += LINE_BYTES) {
        char text[LINE_BYTES * 3 + 1] = "";
        const size_t count = shown - from < LINE_BYTES ? shown - from : LINE_BYTES;
        for (size_t i = 0; i < count; i++) {
            snprintf(text + i * 3, 4, "%02x ", payload[from + i]);
        }
        const bool last = from + count >= shown;
        if (from == 0) {
            wsmod_log("packet_log: %s cipher 0x%llx %s payload %zu bytes: %s%s", direction,
                      (unsigned long long)(uintptr_t)cipher, label, size, text,
                      !last ? "" : shown < size ? "..." : "");
        }
        else {
            wsmod_log("packet_log: %s cipher 0x%llx more +0x%04zx: %s%s", direction,
                      (unsigned long long)(uintptr_t)cipher, from,
                      text, !last ? "" : shown < size ? "..." : "");
        }
    }
}

/// Logs one packet in the clear: the key if it is new, then a line for the packet, and for a bundle packet from the
/// client a second line for the message inside it. Numbers in the `skip` list are left out and do not count towards
/// the limit.
///
/// @param direction  "in" or "out".
/// @param cipher     The cipher object, to tell connections apart.
/// @param buffer     The packet in the clear: a two-byte number, then the payload.
/// @param length     Its length in bytes.
static void log_packet(const char* direction, void* cipher, const uint8_t* buffer, const uint32_t length) {
    if (length < 2 || atomic_load(&g_logged) >= g_limit) {
        return; // past the limit, no packet is unwrapped or looked up again
    }
    const uint16_t number = (uint16_t)(buffer[0] | buffer[1] << 8);
    uint16_t inner = 0;
    const uint8_t* inner_payload = nullptr;
    size_t inner_size = 0;
    const bool bundled = g_unwrap && number == WSMOD_PACKED_WORLD_NUMBER &&
        wsmod_packed_world_unwrap(buffer + 2, length - 2, &inner, &inner_payload, &inner_size);
    if (wsmod_number_list_contains(&g_skip, bundled ? inner : number)) {
        return;
    }
    if (atomic_fetch_add(&g_logged, 1) >= g_limit) {
        return;
    }
    if (g_log_keys) {
        log_key_if_new(cipher);
    }
    char label[64];
    if (bundled) {
        snprintf(label, sizeof label, "inner 0x%04x of 0x%04x", (unsigned)inner, (unsigned)number);
        write_line(direction, cipher, label, inner, inner_payload, inner_size);
        return;
    }
    snprintf(label, sizeof label, "number 0x%04x", (unsigned)number);
    write_line(direction, cipher, label, number, buffer + 2, length - 2);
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
    static WSModPacketLogOptions options; // keep its lists off the stack
    char error[200];
    if (!wsmod_packet_log_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("packet_log: [packet_log] rejected, nothing changed (%s)", error);
        return;
    }
    const bool incoming = options.incoming;
    const bool outgoing = options.outgoing;
    if ((incoming && !prologue_matches(DECRYPT_RVA, DECRYPT_PROLOGUE)) ||
        (outgoing && !prologue_matches(ENCRYPT_RVA, ENCRYPT_PROLOGUE))) {
        wsmod_log("packet_log: the cipher is not where this build expects, nothing hooked");
        return;
    }
    g_log_keys = options.log_keys;
    g_dump_bytes = options.dump_bytes;
    g_limit = options.limit;
    g_unwrap = options.unwrap;
    g_full = options.full;
    g_skip = options.skip;
    if ((incoming && !wsmod_hook_install(DECRYPT_RVA, (void*)decrypt_detour, (void**)&g_real_decrypt)) ||
        (outgoing && !wsmod_hook_install(ENCRYPT_RVA, (void*)encrypt_detour, (void**)&g_real_encrypt))) {
        wsmod_log("packet_log: hooking failed, packets will not be logged");
        return;
    }
    wsmod_log("packet_log: logging %s%s%s, the first %u packets, %u bytes each%s",
              incoming ? "incoming" : "", incoming && outgoing ? " and " : "", outgoing ? "outgoing" : "",
              (unsigned)options.limit, (unsigned)options.dump_bytes, options.log_keys ? ", with keys" : "");
}

const WSModFeature wsmod_packet_log_feature = {
        .name = "packet_log",
        .enabled_by_default = false,
        .description = WSMOD_PACKET_LOG_DESCRIPTION,
        .default_settings = WSMOD_PACKET_LOG_DEFAULT_SETTINGS,
        .keys = WSMOD_PACKET_LOG_KEYS,
        .apply = apply,
    };
