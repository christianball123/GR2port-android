// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <array>
#include <barrier>
#include <cstdio>
#include <cstring>
#include <thread>

#include "common/rdtsc.h"
#include "core/libraries/fiber/fiber.h"
#include "core/libraries/libc_internal/libc_internal.h"
#include "core/loader/symbols_resolver.h"
#include "core/recompiled/recompiled.h"
#include "core/tls.h"
#include "graphics/gr2port/hooks.h"
#include "graphics/gr2port/menu_kit.h"

static float PS4_SYSV_ABI RendererCallback(const float* value, float factor, int bias) {
    return *value * factor + bias;
}

namespace {

using Core::Recompiled::HostFiber;

struct FiberSmoke {
    u32 mxcsr = 0;
    u16 fcw = 0;
    HostFiber thread;
    HostFiber* fiber = nullptr;
    VAddr entry = 0;
    u64 value = 0;
    alignas(16) std::array<u8, 512> stack{};
};

void PS4_SYSV_ABI YieldFiber(FiberSmoke* smoke, u64 value) {
    smoke->value = value;
    smoke->fiber->SwitchTo(smoke->thread);
    ++smoke->value;
    smoke->fiber->SwitchTo(smoke->thread);
}

void EnterFiber(void* arg) {
    auto& smoke = *static_cast<FiberSmoke*>(arg);
    Core::Recompiled::SetFpControl(0x9fc0, 0x037f);
    Core::Recompiled::RunFiber(smoke.entry, reinterpret_cast<u64>(&smoke), 41,
                               smoke.stack.data(), smoke.stack.size());
}

bool TestFiber() {
    const auto yield = reinterpret_cast<VAddr>(Gr2Port::Hooks::HostTarget(&YieldFiber));
    const std::array<u8, 24> code{
        0x0f, 0xae, 0x1f,                         // stmxcsr [rdi]
        0xd9, 0x7f, 0x04,                         // fnstcw [rdi + 4]
        0x48, 0x83, 0xec, 0x08,                   // sub rsp, 8
        0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0,       // mov rax, yield
        0xff, 0xd0,                               // call rax
        0x0f, 0x0b,                               // ud2
    };
    auto* entry = Core::Recompiled::AllocateGuestCode(code.size());
    std::memcpy(entry, code.data(), code.size());
    std::memcpy(entry + 12, &yield, sizeof(yield));

    FiberSmoke smoke;
    smoke.entry = reinterpret_cast<VAddr>(entry);
    HostFiber fiber(EnterFiber, &smoke);
    smoke.fiber = &fiber;
    smoke.thread.SwitchTo(fiber);
    if (smoke.value != 41 || smoke.mxcsr != 0x9fc0 || smoke.fcw != 0x037f) {
        return false;
    }
    smoke.thread.SwitchTo(fiber);
    return smoke.value == 42;
}

bool TestUnalignedAccess() {
    const std::array<u8, 7> code{0xf0, 0x48, 0x0f, 0xc1, 0x77, 0x01, 0xc3};
    // lock xadd qword ptr [rdi + 1], rsi; ret
    auto* entry = Core::Recompiled::AllocateGuestCode(code.size());
    std::memcpy(entry, code.data(), code.size());

    alignas(16) std::array<u8, 16> data{};
    data[1] = 40;
    Core::Recompiled::GuestRegisters registers{};
    registers.gpr[0] = reinterpret_cast<u64>(data.data());
    registers.gpr[1] = 2;
    Core::Recompiled::CallGuest(reinterpret_cast<VAddr>(entry), registers);
    u64 result;
    std::memcpy(&result, data.data() + 1, sizeof(result));
    return result == 42;
}

bool TestCallRetStackOverflow() {
    const auto code = std::to_array<u8>({
        0xff, 0xcf,                   // dec edi
        0x74, 0x06,                   // jz done
        0xe8, 0xf7, 0xff, 0xff, 0xff, // call entry
        0xc3,                         // ret
        0xb8, 42, 0, 0, 0,            // done: mov eax, 42
        0xc3,                         // ret
    });
    auto* entry = Core::Recompiled::AllocateGuestCode(code.size());
    std::memcpy(entry, code.data(), code.size());
    Core::Recompiled::GuestRegisters registers{};
    registers.gpr[0] = 70'000; // 16 bytes per prediction, with 1 MiB below FEX's initial cursor.
    Core::Recompiled::CallGuest(reinterpret_cast<VAddr>(entry), registers);
    return registers.out_gpr[0] == 42;
}

bool TestTimestampCounter() {
    const auto code = std::to_array<u8>({
        0x0f, 0x31,             // rdtsc
        0x48, 0xc1, 0xe2, 0x20, // shl rdx, 32
        0x48, 0x09, 0xd0,       // or rax, rdx
        0xc3,                   // ret
    });
    auto* entry = Core::Recompiled::AllocateGuestCode(code.size());
    std::memcpy(entry, code.data(), code.size());

    Core::Recompiled::GuestRegisters registers{};
    const u64 before = Common::FencedRDTSC();
    Core::Recompiled::CallGuest(reinterpret_cast<VAddr>(entry), registers);
    const u64 after = Common::FencedRDTSC();
    return before <= registers.out_gpr[0] && registers.out_gpr[0] <= after;
}

bool TestFiberMigration() {
    using namespace Libraries::Fiber;
    Core::Loader::SymbolsResolver symbols;
    RegisterLib(&symbols);
    Core::Loader::SymbolResolver request{
        .name = "a0LLrZWac0M",
        .library = "libSceFiber",
        .library_version = 1,
        .module = "libSceFiber",
        .type = Core::Loader::SymbolType::Function,
    };
    const auto* run = symbols.FindSymbol(request);
    request.name = "B0ZX2hx9DMw";
    const auto* yield = symbols.FindSymbol(request);
    if (!run || !yield) {
        return false;
    }

    const auto code = std::to_array<u8>({
        0x49, 0xbc, 0, 0, 0, 0, 0, 0, 0, 0,          // mov r12, sceFiberReturnToThread
        0x53,                                         // push rbx
        0x48, 0x83, 0xec, 0x10,                       // sub rsp, 16
        0x48, 0x89, 0xfb,                             // mov rbx, rdi
        0x64, 0x48, 0x8b, 0x04, 0x25, 0x28, 0, 0, 0, // mov rax, fs:[0x28]
        0x48, 0x89, 0x03,                             // mov [rbx], rax
        0x48, 0x89, 0x73, 0x08,                       // mov [rbx + 8], rsi
        0x0f, 0xae, 0x5b, 0x20,                       // stmxcsr [rbx + 32]
        0xd9, 0x7b, 0x24,                             // fnstcw [rbx + 36]
        0xbf, 41, 0, 0, 0,                           // mov edi, 41
        0x48, 0x89, 0xe6,                             // mov rsi, rsp
        0x41, 0xff, 0xd4,                             // call r12
        0x64, 0x48, 0x8b, 0x04, 0x25, 0x28, 0, 0, 0, // mov rax, fs:[0x28]
        0x48, 0x89, 0x43, 0x10,                       // mov [rbx + 16], rax
        0x48, 0x8b, 0x04, 0x24,                       // mov rax, [rsp]
        0x48, 0x89, 0x43, 0x18,                       // mov [rbx + 24], rax
        0xbf, 42, 0, 0, 0,                           // mov edi, 42
        0x31, 0xf6,                                   // xor esi, esi
        0x41, 0xff, 0xd4,                             // call r12
        0x0f, 0x0b,                                   // ud2
    });
    auto* entry = Core::Recompiled::AllocateGuestCode(code.size());
    std::memcpy(entry, code.data(), code.size());
    std::memcpy(entry + 2, &yield->virtual_address, sizeof(yield->virtual_address));

    struct {
        u64 first_tls;
        u64 first_argument;
        u64 second_tls;
        u64 second_argument;
        u32 mxcsr;
        u16 fcw;
    } result{};
    static_assert(offsetof(Core::Tcb, tcb_canary) == 0x28 && offsetof(decltype(result), mxcsr) == 32);
    alignas(16) std::array<u8, 512> stack{};
    OrbisFiber fiber{};
    if (sceFiberInitialize(&fiber, "migration", reinterpret_cast<OrbisFiberEntry>(entry),
                           reinterpret_cast<u64>(&result), stack.data(), stack.size(), nullptr,
                           0x03500000) != 0) {
        return false;
    }

    const auto run_fiber = [&](u64 canary, u64 argument, u64 expected) {
        Core::Tcb tcb{.tcb_canary = canary};
        Core::SetTcbBase(&tcb);
        Core::Recompiled::SetThreadPointer(&tcb);
        u64 returned = 0;
        Core::Recompiled::GuestRegisters registers{};
        registers.gpr[0] = reinterpret_cast<u64>(&fiber);
        registers.gpr[1] = argument;
        registers.gpr[2] = reinterpret_cast<u64>(&returned);
        Core::Recompiled::CallGuest(run->virtual_address, registers);
        return registers.out_gpr[0] == 0 && returned == expected && tcb.tcb_fiber == nullptr;
    };

    std::barrier handoff(2);
    bool first_ok = false;
    bool second_ok = false;
    std::thread first([&] {
        first_ok = run_fiber(111, 11, 41);
        handoff.arrive_and_wait();
    });
    std::thread second([&] {
        handoff.arrive_and_wait();
        if (first_ok) {
            second_ok = run_fiber(222, 22, 42);
        }
    });
    first.join();
    second.join();
    return sceFiberFinalize(&fiber) == 0 && first_ok && second_ok && result.first_tls == 111 &&
           result.second_tls == 222 && result.first_argument == 11 && result.second_argument == 22 &&
           result.mxcsr == 0x9fc0 && result.fcw == 0x037f;
}

} // namespace

// Linux AArch64 builds this test into the game executable (gr2port --fex-import-smoke), because
// the game there is an executable rather than a shared library.
#ifndef GR2_FEX_SMOKE_ENTRY
#define GR2_FEX_SMOKE_ENTRY main
#endif

int GR2_FEX_SMOKE_ENTRY() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::puts("Initializing FEX");
    Core::Recompiled::Configure();
    Core::Loader::SymbolsResolver symbols;
    Libraries::LibcInternal::RegisterLib(&symbols);
    const Core::Loader::SymbolResolver request{
        .name = "j4ViWNHEgww",
        .library = "libSceLibcInternal",
        .library_version = 1,
        .module = "libSceLibcInternal",
        .type = Core::Loader::SymbolType::Function,
    };
    const auto* symbol = symbols.FindSymbol(request);
    if (symbol == nullptr || !Core::Recompiled::IsGuestCode(symbol->virtual_address)) {
        std::fputs("PS4 strlen import did not resolve to guest code\n", stderr);
        return 1;
    }
    Core::Recompiled::GuestRegisters registers{};
    const char text[] = "Gravity Rush 2";
    registers.gpr[0] = reinterpret_cast<u64>(text);
    Core::Recompiled::CallGuest(symbol->virtual_address, registers);
    if (registers.out_gpr[0] != sizeof(text) - 1) {
        std::fputs("PS4 strlen import returned the wrong value\n", stderr);
        return 1;
    }
    const auto callback = reinterpret_cast<VAddr>(Gr2Port::Hooks::HostTarget(&RendererCallback));
    if (!Core::Recompiled::IsGuestCode(callback)) {
        std::fputs("Renderer callback did not resolve to guest code\n", stderr);
        return 1;
    }
    const float value = 2.5f;
    const Gr2Port::MenuKit::GameFunction call{
        reinterpret_cast<decltype(&RendererCallback)>(callback)};
    if (call(&value, 2.0f, 4) != 9.0f) {
        std::fputs("Renderer callback returned the wrong value\n", stderr);
        return 1;
    }
    std::puts("GR2_FEX_GAME_IMPORT_OK libSceLibcInternal:strlen=14 renderer_callback=ok");
    if (!TestFiber()) {
        std::fputs("FEX fiber did not preserve its guest state across a yield\n", stderr);
        return 1;
    }
    std::puts("GR2_FEX_FIBER_OK");
    if (!TestFiberMigration()) {
        std::fputs("FEX guest fiber did not migrate between threads correctly\n", stderr);
        return 1;
    }
    std::puts("GR2_FEX_FIBER_MIGRATION_OK");
    if (!TestUnalignedAccess()) {
        std::fputs("FEX unaligned atomic operation returned the wrong value\n", stderr);
        return 1;
    }
    std::puts("GR2_FEX_UNALIGNED_OK");
    if (!TestCallRetStackOverflow()) {
        std::fputs("FEX call/return stack did not recover at its guard page\n", stderr);
        return 1;
    }
    std::puts("GR2_FEX_CALLRET_OK");
    if (!TestTimestampCounter()) {
        std::fputs("FEX RDTSC did not use the same counter as the PS4 kernel time imports\n", stderr);
        return 1;
    }
    std::puts("GR2_FEX_TSC_OK");
    auto snprintf_request = request;
    snprintf_request.name = "eLdDw6l0-bU";
    const auto* snprintf = symbols.FindSymbol(snprintf_request);
    if (snprintf == nullptr) {
        return 1;
    }
    char formatted[16]{};
    const char format[] = "%d:%d:%d:%d:%.1f";
    const char expected[] = "1:2:3:4:2.5";
    const double number = 2.5;
    registers = {};
    registers.gpr[0] = reinterpret_cast<u64>(formatted);
    registers.gpr[1] = sizeof(formatted);
    registers.gpr[2] = reinterpret_cast<u64>(format);
    registers.gpr[3] = 1;
    registers.gpr[4] = 2;
    registers.gpr[5] = 3;
    registers.stack_argument = 4;
    std::memcpy(registers.xmm[0], &number, sizeof(number));
    Core::Recompiled::CallGuestWithStackArgument(snprintf->virtual_address, registers);
    if (registers.out_gpr[0] != sizeof(expected) - 1 || std::strcmp(formatted, expected) != 0) {
        std::fputs("PS4 snprintf did not read the guest variadic arguments correctly\n", stderr);
        return 1;
    }
    std::puts("GR2_FEX_SNPRINTF_OK");
    return 0;
}
