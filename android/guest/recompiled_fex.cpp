// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <array>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <utility>
#include <vector>

#include "common/assert.h"
#include "common/logging/log.h"
#include "core/recompiled/recompiled.h"
#include "core/signals.h"
#include "guest/host_callback.h"
#include "guest/host_import.h"

namespace Core {
namespace {

std::unique_ptr<AndroidGuest::FexRuntime> runtime;
std::vector<u8> stub_arena;
std::mutex stub_mutex;
size_t stub_used = 0;
thread_local VAddr thread_pointer = 0;
thread_local AndroidGuest::GuestFpControl next_fp_control;

void InvokeGuest(VAddr entry, Recompiled::GuestRegisters& registers, bool stack_argument) {
    if (runtime->HasActiveThread()) {
        ASSERT_MSG(runtime->Callback(entry, registers, stack_argument),
                   "FEX callback failed at {:#x}", entry);
    } else {
        thread_local std::vector<u8> stack(1_MB);
        ASSERT_MSG(runtime->Run(entry, stack, thread_pointer, registers, stack_argument),
                   "FEX call failed at {:#x}", entry);
    }
}

void CallProgramExit(const void* data, Recompiled::GuestRegisters&, std::span<const u64>) {
    reinterpret_cast<void (*)()>(const_cast<void*>(data))();
    UNREACHABLE_MSG("The PS4 process called its exit function");
}

} // namespace

namespace AndroidGuest {

VAddr RegisterCallback(FexRuntime::HostCall call, const void* data) {
    ASSERT(runtime);
    const auto address = runtime->AddHostCall(call, data);
    ASSERT_MSG(address != 0, "Could not allocate a FEX callback veneer");
    return address;
}

VAddr RegisterImport(FexRuntime::HostCall call, const char* name) {
    ASSERT_MSG(runtime, "FEX is not initialized for PS4 import {}", name);
    const auto address = runtime->AddHostCall(call, name);
    ASSERT_MSG(address != 0, "Could not allocate a FEX veneer for {}", name);
    return address;
}

void ImportError(const char* name, const char* reason) {
    UNREACHABLE_MSG("FEX import {}: {}", name, reason);
}

} // namespace AndroidGuest

namespace Recompiled {

void Configure() {
    if (runtime) {
        return;
    }
    runtime = AndroidGuest::FexRuntime::Create();
    ASSERT_MSG(runtime, "FEX could not initialize; this build requires 4 KiB Android pages");
    stub_arena.resize(1_MB);
    ASSERT(runtime->AddCode(stub_arena));
    Signals::Instance();
    // Tear down the context before FEX's process-wide allocators and config are destroyed.
    ASSERT(std::atexit([] { runtime.reset(); }) == 0);
    LOG_INFO(Core, "Android FEX guest execution enabled");
}

bool Enabled() {
    return runtime != nullptr;
}

void AddGuestCode(VAddr start, u64 size) {
    ASSERT(runtime->AddCode({reinterpret_cast<const u8*>(start), size}));
}

bool IsGuestCode(VAddr address) {
    return runtime && runtime->IsCode(address);
}

void Exclude(VAddr, u64) {}
void Invalidate(VAddr address, u64 size) {
    if (runtime) {
        runtime->Invalidate(address, size);
    }
}
void CheckWrite(VAddr, u64) {}
void LoadHookLibrary() {}
void LoadLibrary(VAddr) {}
void LoadModuleLibrary(const std::string&, VAddr) {}

void AddHookCode(VAddr start, u64 size) {
    AddGuestCode(start, size);
}

bool HookEntry(VAddr, EntryHook, void*, VAddr) {
    return false;
}

void CallHost(HookCpu*, const void*) {
    UNREACHABLE_MSG("FEX does not support recompiled C entry hooks");
}

VAddr GuestReturn(u64 value) {
    return value;
}

void SetThreadPointer(void* tcb) {
    thread_pointer = reinterpret_cast<VAddr>(tcb);
}

void GetFpControl(u32* mxcsr, u16* fcw) {
    const auto fp_control = runtime->GetFpControl();
    *mxcsr = fp_control.mxcsr;
    *fcw = fp_control.fcw;
}

void SetFpControl(u32 mxcsr, u16 fcw) {
    next_fp_control = {mxcsr, fcw};
}

void CallGuest(VAddr function, GuestRegisters& registers) {
    InvokeGuest(function, registers, false);
}

void CallGuestWithStackArgument(VAddr function, GuestRegisters& registers) {
    InvokeGuest(function, registers, true);
}

void* RunThread(VAddr function, void* arg, void* stack, u64 stack_size) {
    GuestRegisters registers{};
    registers.gpr[0] = reinterpret_cast<u64>(arg);
    ASSERT_MSG(runtime->Run(function, {static_cast<u8*>(stack), stack_size}, thread_pointer,
                            registers, false, std::exchange(next_fp_control, {})),
               "FEX thread start failed at {:#x}", function);
    return reinterpret_cast<void*>(registers.out_gpr[0]);
}

void RunEntry(VAddr entry, const void* params, const void* exit_function, void* stack,
              u64 stack_size) {
    GuestRegisters registers{};
    registers.gpr[0] = reinterpret_cast<u64>(params);
    registers.gpr[1] = runtime->AddHostCall(CallProgramExit, exit_function);
    ASSERT(registers.gpr[1] != 0);
    std::array<u64, 2> words;
    std::memcpy(words.data(), params, sizeof(words));
    runtime->RunProcess(entry, {static_cast<u8*>(stack), stack_size}, thread_pointer, registers,
                        words);
    UNREACHABLE_MSG("FEX stopped while executing PS4 entry {:#x}", entry);
}

void RunFiber(VAddr entry, u64 arg_on_initialize, u64 arg_on_run_to, void* stack, u64 stack_size) {
    GuestRegisters registers{};
    registers.gpr[0] = arg_on_initialize;
    registers.gpr[1] = arg_on_run_to;
    ASSERT_MSG(runtime->Run(entry, {static_cast<u8*>(stack), stack_size}, thread_pointer,
                            registers, false, std::exchange(next_fp_control, {})),
               "FEX fiber stopped at entry {:#x}", entry);
}

u8* AllocateGuestCode(u64 size) {
    std::scoped_lock lock{stub_mutex};
    const auto start = (stub_used + 15) & ~size_t{15};
    ASSERT_MSG(start <= stub_arena.size() && size <= stub_arena.size() - start,
               "The FEX guest stub arena is full");
    stub_used = start + size;
    return stub_arena.data() + start;
}

VAddr ImportReturn() {
    return runtime ? runtime->ImportReturn() : 0;
}

VAddr GuestCaller(const void* return_address) {
    const auto guest_return = ImportReturn();
    return guest_return != 0 ? guest_return : reinterpret_cast<VAddr>(return_address);
}

} // namespace Recompiled
} // namespace Core
