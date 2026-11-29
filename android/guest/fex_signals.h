// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <signal.h>

namespace Core::AndroidGuest {

bool HandleCallRetStackFault(int signal, const siginfo_t* info, void* context) noexcept;
bool HandleUnalignedAccess(int signal, const siginfo_t* info, void* context) noexcept;

} // namespace Core::AndroidGuest
