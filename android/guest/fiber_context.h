// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>

#include "common/types.h"

namespace Core::AndroidGuest {

struct FiberRegisters {
    std::array<u64, 5> preserved_gprs;
    VAddr rbp;
    VAddr rsp;
    VAddr stack_bottom;
    VAddr stack_top;
    u32 mxcsr;
    u16 fcw;
};

void SaveGuestFiber(FiberRegisters& saved);
void ResumeGuestFiber(const FiberRegisters& saved);
void StartGuestFiber(VAddr entry, u64 arg_on_initialize, u64 arg_on_run, void* stack,
                     u64 stack_size, bool reset_fp_control);

// Each host fiber owns the suspended FEX invocation on its stack.
void* SwapFiberContext(void* context);
void DiscardFiberContext(void* context);

} // namespace Core::AndroidGuest
