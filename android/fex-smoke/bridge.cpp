// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "guest/fex_runtime.h"
#include "guest/host_import.h"

void Core::AndroidGuest::ImportError(const char* name, const char* reason) {
    std::fprintf(stderr, "%s: %s\n", name, reason);
    std::abort();
}

namespace {

struct HostData {
    Core::AndroidGuest::FexRuntime& runtime;
    std::span<u8> callback;
    mutable bool callback_ok = false;
    mutable bool import_caller_ok = false;
};

void HostCall(const void* data, Core::Recompiled::GuestRegisters& call, std::span<const u64>) {
    const auto& host = *static_cast<const HostData*>(data);
    const auto caller = host.runtime.ImportReturn();
    Core::Recompiled::GuestRegisters callback{};
    callback.gpr[0] = 11;
    callback.stack_argument = 48;
    const double a = 1.25;
    const double b = 2.5;
    std::memcpy(callback.xmm[0], &a, sizeof(a));
    std::memcpy(callback.xmm[1], &b, sizeof(b));
    const auto callback_address = reinterpret_cast<VAddr>(host.callback.data());
    const bool first_callback = host.runtime.Callback(callback_address, callback, true) &&
                                callback.out_gpr[0] == 59;
    constexpr size_t immediate_offset = 11;
    host.callback[immediate_offset] = 7;
    host.runtime.Invalidate(callback_address + immediate_offset, 1);
    host.callback_ok = first_callback && host.runtime.Callback(callback_address, callback, true);
    host.import_caller_ok = caller != 0 && host.runtime.ImportReturn() == caller;
    double input;
    double sum;
    std::memcpy(&input, call.xmm[0], sizeof(input));
    std::memcpy(&sum, callback.out_xmm[0], sizeof(sum));
    const double output = input + sum;
    std::memcpy(call.out_xmm[0], &output, sizeof(output));
    call.out_gpr[0] = call.gpr[0] + 10 * call.gpr[3] + 100 * call.stack_argument;
    call.out_gpr[1] = callback.out_gpr[0];
}

double TypedImport(u64 a, double fraction, int b, int c, int d, int e, int f, int g) {
    return a + fraction + b + c + d + e + f + g;
}

int Fail(const char* test) {
    std::fprintf(stderr, "GR2_FEX_BRIDGE_FAILED %s\n", test);
    return 1;
}

} // namespace

int main() {
    auto runtime = Core::AndroidGuest::FexRuntime::Create();
    if (!runtime) {
        return Fail("create");
    }
    // mov rax, [rsp+8]; add rax, rdi; add rax, 0; addsd xmm0, xmm1; ret
    std::array<u8, 17> callback{0x48, 0x8b, 0x44, 0x24, 0x08, 0x48, 0x01, 0xf8, 0x48,
                                 0x83, 0xc0, 0, 0xf2, 0x0f, 0x58, 0xc1, 0xc3};
    HostData host{*runtime, callback};
    const VAddr veneer = runtime->AddHostCall(HostCall, &host);
    if (veneer == 0) {
        return Fail("register-host-call");
    }
    // movabs rax, veneer; jmp rax
    std::array<u8, 12> caller{0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};
    std::memcpy(caller.data() + 2, &veneer, sizeof(veneer));
    // mov rax, fs:[0]; ret
    const std::array<u8, 10> read_tls{0x64, 0x48, 0x8b, 0x04, 0x25, 0, 0, 0, 0, 0xc3};
    if (!runtime->AddCode(caller) || !runtime->AddCode(read_tls) || !runtime->AddCode(callback)) {
        return Fail("register-code");
    }

    alignas(16) std::array<u8, 16_KB> stack{};
    Core::Recompiled::GuestRegisters registers{};
    const double input = 2.5;
    std::memcpy(registers.xmm[0], &input, sizeof(input));
    registers.gpr[0] = 1;
    registers.gpr[3] = 2;
    registers.stack_argument = 3;
    if (!runtime->Run(reinterpret_cast<VAddr>(caller.data()), stack, 0, registers, true)) {
        return Fail("guest-return");
    }
    double result;
    std::memcpy(&result, registers.out_xmm[0], sizeof(result));
    if (!host.callback_ok || !host.import_caller_ok || registers.out_gpr[0] != 321 ||
        registers.out_gpr[1] != 66 ||
        result != 6.25) {
        std::fprintf(stderr, "RAX=%llu RDX=%llu XMM0=%g\n",
                     static_cast<unsigned long long>(registers.out_gpr[0]),
                     static_cast<unsigned long long>(registers.out_gpr[1]), result);
        return Fail("import-registers");
    }
    const u64 cookie = 42;
    if (!runtime->Run(reinterpret_cast<VAddr>(read_tls.data()), stack,
                      reinterpret_cast<VAddr>(&cookie), registers) ||
        registers.out_gpr[0] != cookie) {
        return Fail("guest-tls");
    }
    using Core::AndroidGuest::Detail::Import;
    const VAddr typed = runtime->AddHostCall(&Import<decltype(&TypedImport)>::Invoke<&TypedImport>,
                                             "typed test import");
    for (u64 i = 0; i < 6; ++i) {
        registers.gpr[i] = i + 1;
    }
    registers.stack_argument = 7;
    if (!runtime->Run(typed, stack, 0, registers, true)) {
        return Fail("typed-import");
    }
    std::memcpy(&result, registers.out_xmm[0], sizeof(result));
    if (result != 30.5) {
        return Fail("typed-import-result");
    }
    // mov rax,[rsp]; add rax,[rsp+8]; add rax,rdi; add rax,rsi; hlt
    const std::array<u8, 16> entry{0x48, 0x8b, 0x04, 0x24, 0x48, 0x03, 0x44, 0x24,
                                   0x08, 0x48, 0x01, 0xf8, 0x48, 0x01, 0xf0, 0xf4};
    runtime->AddCode(entry);
    const std::array<u64, 2> entry_words{17, 31};
    const bool returned = runtime->RunProcess(reinterpret_cast<VAddr>(entry.data()), stack, 0,
                                               registers, entry_words);
    if (returned || registers.out_gpr[0] != 51 || runtime->ImportReturn() != 0) {
        return Fail("process-entry");
    }
    std::puts("GR2_FEX_BRIDGE_OK integer=ok fp=ok stack=ok tls=ok callback=ok import=ok "
              "entry=ok invalidation=ok");
    return 0;
}
