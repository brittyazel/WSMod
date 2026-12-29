// event_format - turn the arguments of a Lua event into one line of text
//
// The game fires an event with a format string (one letter per argument: `i` integer, `b` boolean, `S` string,
// `U` unit, and so on) and an array of 8-byte argument slots. This module reads each slot according to its letter
// and writes it as text, so a log line shows what the event carried. It has no Windows or game knowledge: the
// caller supplies a function that reads memory, which keeps the module testable on the host.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_EVENT_FORMAT_H
#define WSMOD_EVENT_FORMAT_H

#include <stddef.h>
#include <stdint.h>

/// How many argument slots one event is formatted from at most; further letters are ignored.
#define WSMOD_EVENT_FORMAT_MAX_ARGS 8

/// A function that copies bytes out of the game's memory without faulting. Used to follow the pointers that
/// string arguments hold.
///
/// @param address  Where to read from.
/// @param out      Receives the bytes.
/// @param size     How many bytes to copy.
/// @param context  The pointer given to wsmod_event_format_args, passed back unchanged.
/// @return True if all `size` bytes were copied.
typedef bool (*WSModEventFormatReader)(uint64_t address, void* out, size_t size, void* context);

/// Call to describe an event's arguments as text such as `i=5 b=true S="Hello" U=0x1f3a0`. Integers (`i`) are
/// shown as signed 32-bit numbers, booleans (`b`) as true or false, floats (`f`) as the double the game passes,
/// strings (`S`) as quoted text (a pointer to a std::wstring or to bare UTF-16 is accepted; anything else
/// falls back to the raw value), and every other letter as the raw 64-bit value in hex, since those are pointers
/// to game objects.
///
/// @param format      The event's format string, one letter per argument.
/// @param slots       The argument slots, one 8-byte value per letter.
/// @param slot_count  How many slots `slots` holds; letters beyond it are not shown.
/// @param read        Reads memory for string arguments.
/// @param context     Passed to `read`.
/// @param out         Receives the text, always terminated.
/// @param out_size    Size of `out`, in bytes. Text that does not fit is cut.
/// @return How many characters were written, not counting the terminator.
[[nodiscard]] size_t wsmod_event_format_args(const char* format, const uint64_t* slots, size_t slot_count,
                                             WSModEventFormatReader read, void* context, char* out,
                                             size_t out_size);

#endif
