// dialog.c - see dialog.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "dialog.h"

#include "encoding.h"
#include "log.h"

#include <windows.h>

#ifndef WSMOD_NO_DIALOGS
/// user32!MessageBoxW: shows a text in a window and waits until it is closed.
///
/// @param owner    The window it belongs to, or nullptr.
/// @param text     The text.
/// @param caption  The window's title.
/// @param type     Its buttons, picture, and the like (MB_...).
/// @return The button that closed it.
typedef int WINAPI ShowMessageBox(HWND owner, LPCWSTR text, LPCWSTR caption, UINT type);

/// Shows it. WSMod needs user32 for nothing else, so it is asked for here and not by the DLL itself.
///
/// @param text  The text, as UTF-8.
static void show(const char* text) {
    wchar_t wide[1024];
    const HMODULE user32 = LoadLibraryW(L"user32.dll");
    ShowMessageBox* const show_box = user32 ? (ShowMessageBox*)(void*)GetProcAddress(user32, "MessageBoxW") : nullptr;
    if (show_box && wsmod_encoding_utf8_to_wide(text, wide, sizeof wide / sizeof wide[0])) {
        (void)show_box(nullptr, wide, L"WSMod", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
    }
}
#endif

/// Logs it, then shows it. The Wine test's build (WSMOD_NO_DIALOGS) only logs it: nobody is there to close a window.
void wsmod_dialog_show(const char* text) {
    wsmod_log("dialog: %s", text);
#ifndef WSMOD_NO_DIALOGS
    show(text);
#endif
}
