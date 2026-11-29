// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <sys/mman.h>

#include "common/assert.h"
#include "core/recompiled/recompiled.h"
#include "guest/fiber_context.h"

extern "C" void Gr2SwitchFiberStack(void** save, void* resume);
extern "C" void Gr2StartFiberStack();

namespace Core::Recompiled {

HostFiber::HostFiber() = default;

HostFiber::HostFiber(void (*entry)(void*), void* arg) {
    constexpr u64 GuardSize = 16_KB;
    stack_size = 8_MB + GuardSize;
    stack = mmap(nullptr, stack_size, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    ASSERT_MSG(stack != MAP_FAILED && mprotect(stack, GuardSize, PROT_NONE) == 0,
               "Could not allocate a guarded ARM64 fiber stack");

    // Initial saved state for fiber_arm64.S, with x19/x20 carrying entry and its argument.
    struct alignas(16) Frame {
        u64 x19;
        u64 x20;
        u64 x21_x29[9];
        u64 x30;
        u64 d8_d15[8];
        u64 fpcr;
        u64 fpsr;
    };
    static_assert(sizeof(Frame) == 176 && offsetof(Frame, x30) == 88);
    auto* frame = reinterpret_cast<Frame*>(static_cast<u8*>(stack) + stack_size) - 1;
    *frame = {};
    frame->x19 = reinterpret_cast<u64>(entry);
    frame->x20 = reinterpret_cast<u64>(arg);
    frame->x30 = reinterpret_cast<u64>(&Gr2StartFiberStack);
    stack_pointer = frame;
}

HostFiber::~HostFiber() {
    if (stack != nullptr) {
        AndroidGuest::DiscardFiberContext(context);
        munmap(stack, stack_size);
    }
}

void HostFiber::SwitchTo(HostFiber& to) {
    ASSERT_MSG(this != &to && to.stack_pointer != nullptr, "Invalid ARM64 fiber switch");
    context = AndroidGuest::SwapFiberContext(to.context);
    Gr2SwitchFiberStack(&stack_pointer, to.stack_pointer);
}

} // namespace Core::Recompiled
