// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>
#include <span>

#include "core/recompiled/recompiled.h"

namespace Core::AndroidGuest {

struct GuestFpControl {
    u32 mxcsr = 0x1f80;
    u16 fcw = 0x037f;
};

// A process owns one FEX context. Each Run uses a separate FEX thread and the caller's guest stack.
class FexRuntime {
public:
    using HostCall = void (*)(const void* data, Recompiled::GuestRegisters& registers,
                              std::span<const u64> stack_arguments);

    static std::unique_ptr<FexRuntime> Create();
    ~FexRuntime();

    FexRuntime(const FexRuntime&) = delete;
    FexRuntime& operator=(const FexRuntime&) = delete;

    // Code is readable by FEX but never executed directly by the host CPU.
    bool AddCode(std::span<const u8> code);
    bool IsCode(VAddr address) const;
    bool HasActiveThread() const;
    GuestFpControl GetFpControl() const;
    void Invalidate(VAddr address, u64 size);
    VAddr AddHostCall(HostCall call, const void* data = nullptr);
    bool Run(VAddr entry, std::span<u8> stack, VAddr tls, Recompiled::GuestRegisters& registers,
             bool stack_argument = false, GuestFpControl fp_control = {});
    // The PS4 executable starts with its two entry words on the stack and no return address.
    bool RunProcess(VAddr entry, std::span<u8> stack, VAddr tls,
                    Recompiled::GuestRegisters& registers, std::span<const u64, 2> entry_words);
    // Re-enter the current guest thread from one of its native host calls.
    bool Callback(VAddr entry, Recompiled::GuestRegisters& registers, bool stack_argument = false);
    VAddr ImportReturn() const;

private:
    struct State;
    explicit FexRuntime(std::unique_ptr<State> state);
    bool Execute(VAddr entry, std::span<u8> stack, VAddr tls, VAddr rsp,
                 Recompiled::GuestRegisters& registers, GuestFpControl fp_control);
    std::unique_ptr<State> state;
};

} // namespace Core::AndroidGuest
