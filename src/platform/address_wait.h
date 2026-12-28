// address_wait - sleeping until a value in memory changes, without an object of the system's
//
// WaitOnAddress and WakeByAddressAll: a thread sleeps on a 32-bit value and is woken by its address. Nothing has to be
// made or closed for it, and waking costs next to nothing when nobody sleeps. Windows has them from 8 on, and Wine.
// They are looked up while the program runs, so that WSMod still loads where they are missing.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ADDRESS_WAIT_H
#define WSMOD_ADDRESS_WAIT_H

#include <stdint.h>

/// Call before the other two, from a feature's apply. Calling it again is harmless.
///
/// @return False if the system does not have them (Windows 7): do not call the others.
[[nodiscard]] bool wsmod_address_wait_find();

/// Call to sleep while a value stays as it was. May return early: look at the value again.
///
/// @param address     The value.
/// @param seen        What it was when the caller looked: if it is another by now, this returns at once.
/// @param timeout_ms  The longest sleep, in milliseconds; negative: no limit.
void wsmod_address_wait(_Atomic uint32_t* address, uint32_t seen, int32_t timeout_ms);

/// Call after changing a value, to wake every thread that sleeps on it. The memory is not touched, only its address is
/// used: it may have been freed since the change.
///
/// @param address  The value.
void wsmod_address_wake(_Atomic uint32_t* address);

#endif
