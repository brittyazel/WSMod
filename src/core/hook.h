/*
 * hook - function detours, by RVA.
 *
 * A thin wrapper over MinHook (toolchain/libsrc/dl_minhook). MinHook does the
 * hard part: decoding instructions to find a safe patch length, relocating
 * relative branches and RIP-relative operands into a trampoline. Keeping it
 * behind this header means the rest of the loader never names MinHook, so the
 * engine can be swapped without touching anything else.
 *
 * SPDX-License-Identifier: MIT
 * Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.
 */

#ifndef WSMOD_HOOK_H
#define WSMOD_HOOK_H

#include <stdbool.h>
#include <stdint.h>
#include <wchar.h>

/* Starts the detour engine. Safe to call more than once. */
bool wsmod_hook_init(void);

/* Detours the function at `rva`; `*original` receives the trampoline. Enabled immediately. */
bool wsmod_hook_install(uint32_t rva, void *detour, void **original);

/* Detours an exported function of a loaded system DLL, e.g. (L"kernel32.dll", "GetCommandLineW"). */
bool wsmod_hook_install_api(const wchar_t *module, const char *function, void *detour, void **original);

#endif
