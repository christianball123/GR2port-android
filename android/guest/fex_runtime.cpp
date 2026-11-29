// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <cerrno>
#include <cinttypes>
#include <cstring>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include <android/log.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>

#include "Common/Config.h"
#include "Common/HostFeatures.h"
#include <FEXCore/Core/Context.h>
#include <FEXCore/Core/CoreState.h>
#include <FEXCore/Core/SignalDelegator.h>
#include <FEXCore/Core/X86Enums.h>
#include <FEXCore/Debug/InternalThreadState.h>
#include <FEXCore/HLE/SyscallHandler.h>
#include <FEXCore/Utils/ArchHelpers/Arm64.h>

#include "guest/fex_runtime.h"
#include "guest/fex_signals.h"
#include "guest/fiber_context.h"

namespace Core::AndroidGuest {
namespace {

using FEXCore::Core::InternalThreadState;
using namespace FEXCore::X86State;

constexpr std::array ArgRegisters{REG_RDI, REG_RSI, REG_RDX, REG_RCX, REG_R8, REG_R9};
constexpr std::array FiberRegistersMap{REG_RBX, REG_R12, REG_R13, REG_R14, REG_R15};
constexpr size_t GuestStubSize = 16;
constexpr size_t StubArenaSize = 1_MB;
constexpr size_t FexPageSize = 4_KB;
constexpr u32 FirstHostOperation = 0x47520000;
constexpr char LogTag[] = "GR2portFex";

struct CallRetStack;

struct RunState {
    const FexRuntime* runtime;
    InternalThreadState* thread;
    VAddr stack_bottom;
    VAddr stack_top;
    VAddr import_return = 0;
    bool failed = false;
    bool switched_fiber = false;
    VAddr fiber_return = 0;
    std::thread::id owner_thread = std::this_thread::get_id();
    CallRetStack* callret = nullptr;
    void* context = nullptr;
    void (*discard)(RunState&) = nullptr;
};

thread_local RunState* active_run = nullptr;

struct CallRetStack {
    static constexpr size_t WritableSize = InternalThreadState::CALLRET_STACK_SIZE;
    static constexpr size_t InitialOffset = WritableSize / 4;
    static constexpr size_t MappingSize = WritableSize + 2 * FexPageSize;
    void* mapping =
        mmap(nullptr, MappingSize, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    ~CallRetStack() {
        Reset();
    }

    void Reset() {
        if (mapping != MAP_FAILED) {
            munmap(mapping, MappingSize);
            mapping = MAP_FAILED;
        }
    }

    u8* Prepare() const {
        if (mapping == MAP_FAILED) {
            return nullptr;
        }
        auto* base = static_cast<u8*>(mapping) + FexPageSize;
        return mprotect(base, WritableSize, PROT_READ | PROT_WRITE) == 0 ? base : nullptr;
    }
};

struct SignalDelegator final : FEXCore::SignalDelegator {
    VAddr callback_return = 0;

    VAddr GetThunkCallbackRET() const override {
        return callback_return;
    }
};

} // namespace

void SaveGuestFiber(FiberRegisters& saved) {
    auto& run = *active_run;
    const auto& cpu = run.thread->CurrentFrame->State;
    for (size_t i = 0; i < FiberRegistersMap.size(); ++i) {
        saved.preserved_gprs[i] = cpu.gregs[FiberRegistersMap[i]];
    }
    saved.rbp = cpu.gregs[REG_RBP];
    saved.rsp = cpu.gregs[REG_RSP];
    saved.stack_bottom = run.stack_bottom;
    saved.stack_top = run.stack_top;
    saved.mxcsr = cpu.mxcsr;
    saved.fcw = cpu.FCW;
}

void ResumeGuestFiber(const FiberRegisters& saved) {
    auto& run = *active_run;
    auto& cpu = run.thread->CurrentFrame->State;
    for (size_t i = 0; i < FiberRegistersMap.size(); ++i) {
        cpu.gregs[FiberRegistersMap[i]] = saved.preserved_gprs[i];
    }
    cpu.gregs[REG_RBP] = saved.rbp;
    cpu.gregs[REG_RSP] = saved.rsp;
    cpu.gregs[REG_RAX] = 0;
    cpu.mxcsr = (cpu.mxcsr & 0x3f) | (saved.mxcsr & ~0x3fu);
    cpu.FCW = saved.fcw;
    run.stack_bottom = saved.stack_bottom;
    run.stack_top = saved.stack_top;

    // The veneer ends in RET. The incoming guest stack supplies its destination, and the
    // native syscall returns on this host thread. Discard the outgoing return predictions.
    auto* const callret = run.thread->CallRetStackBase;
    if (madvise(callret, CallRetStack::WritableSize, MADV_DONTNEED) != 0) {
        std::memset(callret, 0, CallRetStack::WritableSize);
    }
    cpu.callret_sp = reinterpret_cast<VAddr>(callret) + CallRetStack::InitialOffset;
    run.switched_fiber = true;
}

void StartGuestFiber(VAddr entry, u64 arg_on_initialize, u64 arg_on_run, void* stack,
                     u64 stack_size, bool reset_fp_control) {
    auto& run = *active_run;
    auto& cpu = run.thread->CurrentFrame->State;
    const auto bottom = reinterpret_cast<VAddr>(stack);
    const auto top = (bottom + stack_size) & ~VAddr{15};
    const std::array return_chain{entry, run.fiber_return};
    const VAddr rsp = top - sizeof(return_chain);
    std::memcpy(reinterpret_cast<void*>(rsp), return_chain.data(), sizeof(return_chain));
    ResumeGuestFiber({{}, 0, rsp, bottom, top, reset_fp_control ? 0x9fc0u : cpu.mxcsr,
                      reset_fp_control ? u16{0x037f} : cpu.FCW});
    if (reset_fp_control) {
        cpu.mxcsr = 0x9fc0;
    }
    cpu.gregs[REG_RDI] = arg_on_initialize;
    cpu.gregs[REG_RSI] = arg_on_run;
    cpu.xmm = {};
    std::memset(cpu.avx_high, 0, sizeof(cpu.avx_high));
    std::memset(cpu.mm, 0, sizeof(cpu.mm));
    cpu.AbridgedFTW = 0;
}

bool HandleCallRetStackFault(int signal, const siginfo_t* info, void* context) noexcept {
    if (signal != SIGSEGV || info == nullptr || info->si_code != SEGV_ACCERR ||
        context == nullptr || active_run == nullptr) {
        return false;
    }

    auto& machine = static_cast<ucontext_t*>(context)->uc_mcontext;
    auto* thread = active_run->thread;
    const auto base = reinterpret_cast<VAddr>(thread->CallRetStackBase);
    const auto fault = reinterpret_cast<VAddr>(info->si_addr);
    // FEX keeps the prediction cursor in x25. CALL pushes with STP pre-index, and RET pops
    // with LDP post-index. Retry the faulting instruction from the initial cursor, as on Linux.
    auto& cursor = machine.regs[25];
    const bool push = fault == base - 16 && cursor == base;
    const bool pop = fault == base + CallRetStack::WritableSize && cursor == fault;
    if ((!push && !pop) || !thread->CTX->IsAddressInCodeBuffer(thread, machine.pc)) {
        return false;
    }

    cursor = base + CallRetStack::InitialOffset;
    return true;
}

bool HandleUnalignedAccess(int signal, const siginfo_t* info, void* context) noexcept {
    if (signal != SIGBUS || info == nullptr || info->si_code != BUS_ADRALN || context == nullptr ||
        active_run == nullptr) {
        return false;
    }

    auto& machine = static_cast<ucontext_t*>(context)->uc_mcontext;
    auto* thread = active_run->thread;
    if (!thread->CTX->IsAddressInCodeBuffer(thread, machine.pc)) {
        return false;
    }

    namespace Arm64 = FEXCore::ArchHelpers::Arm64;
    const auto adjustment = Arm64::HandleUnalignedAccess(
        thread, Arm64::UnalignedHandlerType::HalfBarrier, machine.pc,
        reinterpret_cast<uint64_t*>(machine.regs));
    if (!adjustment) {
        return false;
    }
    machine.pc += *adjustment;
    return true;
}

void* SwapFiberContext(void* context) {
    auto* next = static_cast<RunState*>(context);
    if (next != nullptr && next->owner_thread != std::this_thread::get_id()) {
        __android_log_assert(nullptr, LogTag, "Cannot resume a FEX fiber on a different thread");
    }
    return std::exchange(active_run, next);
}

void DiscardFiberContext(void* context) {
    if (auto* run = static_cast<RunState*>(context)) {
        run->discard(*run);
        run->callret->Reset();
    }
}

struct FexRuntime::State final : FEXCore::HLE::SyscallHandler {
    struct Import {
        HostCall call;
        const void* data;
    };

    SignalDelegator signals;
    FEXCore::HostFeatures features{};
    fextl::unique_ptr<FEXCore::Context::Context> context;
    std::mutex registry_mutex;
    std::mutex threads_mutex;
    std::vector<std::span<const u8>> ranges;
    std::vector<Import> imports;
    std::vector<InternalThreadState*> threads;
    u8* stubs = nullptr;

    State() {
        OSABI = FEXCore::HLE::SyscallOSABI::OS_GENERIC;
        FEX::Config::InitializeConfigs(FEX::Config::PortableInformation{});
        FEXCore::Config::Initialize();
        FEXCore::Config::Load();
        FEXCore::Config::Set(FEXCore::Config::CONFIG_IS64BIT_MODE, "1");
        FEXCore::Config::Set(FEXCore::Config::CONFIG_DISABLETELEMETRY, "1");
        // The PS4 kernel time imports read the same ARM counter as translated RDTSC.
        FEXCore::Config::Set(FEXCore::Config::CONFIG_SMALLTSCSCALE, "0");
    }

    ~State() override {
        context.reset();
        if (stubs != nullptr) {
            munmap(stubs, StubArenaSize);
        }
        FEXCore::Config::Shutdown();
    }

    FEXCore::HLE::ExecutableRangeInfo QueryGuestExecutableRange(InternalThreadState*,
                                                                u64 address) override {
        std::scoped_lock lock{registry_mutex};
        for (const auto& range : ranges) {
            const auto begin = reinterpret_cast<VAddr>(range.data());
            if (address - begin < range.size()) {
                return {begin, range.size(), true};
            }
        }
        return {};
    }

    std::optional<FEXCore::ExecutableFileSectionInfo> LookupExecutableFileSection(
        InternalThreadState*, u64) override {
        return std::nullopt;
    }

    void InvalidateGuestCodeRange(InternalThreadState*, u64 address, u64 size) override {
        if (size == 0) {
            return;
        }
        std::scoped_lock threads_lock{threads_mutex};
        std::scoped_lock code_lock{context->GetCodeInvalidationMutex()};
        context->InvalidateCodeBuffersCodeRange(address, size);
        for (auto* thread : threads) {
            context->InvalidateThreadCachedCodeRange(thread, address, size);
        }
    }

    using Vectors = std::array<__uint128_t, FEXCore::Core::CPUState::NUM_XMMS>;

    void SetArguments(InternalThreadState* thread, const Recompiled::GuestRegisters& registers) {
        auto& cpu = thread->CurrentFrame->State;
        for (size_t i = 0; i < ArgRegisters.size(); ++i) {
            cpu.gregs[ArgRegisters[i]] = registers.gpr[i];
        }
        Vectors xmm{}, ymm{};
        std::memcpy(xmm.data(), registers.xmm, sizeof(registers.xmm));
        context->SetXMMRegistersFromState(thread, xmm.data(), features.SupportsAVX ? ymm.data() : nullptr);
    }

    void ReadResults(InternalThreadState* thread, Recompiled::GuestRegisters& registers) {
        const auto& cpu = thread->CurrentFrame->State;
        registers.out_gpr[0] = cpu.gregs[REG_RAX];
        registers.out_gpr[1] = cpu.gregs[REG_RDX];
        Vectors xmm{}, ymm{};
        context->ReconstructXMMRegisters(thread, xmm.data(), features.SupportsAVX ? ymm.data() : nullptr);
        std::memcpy(registers.out_xmm, xmm.data(), sizeof(registers.out_xmm));
    }

    u64 HandleSyscall(FEXCore::Core::CpuStateFrame* frame, FEXCore::HLE::SyscallArguments*) override {
        auto& gpr = frame->State.gregs;
        const u64 id = gpr[REG_RAX] - FirstHostOperation;
        std::optional<Import> host;
        {
            std::scoped_lock lock{registry_mutex};
            if (id < imports.size()) {
                host = imports[id];
            }
        }
        if (active_run == nullptr) {
            return gpr[REG_RAX] = static_cast<u64>(-ENOSYS);
        }
        const VAddr rsp = gpr[REG_RSP];
        if (!host || rsp % sizeof(u64) != 0 || rsp < active_run->stack_bottom ||
            rsp > active_run->stack_top - sizeof(u64)) {
            if (!active_run->failed) {
                __android_log_print(ANDROID_LOG_ERROR, LogTag,
                                    "Rejected guest syscall nr=%#" PRIx64 " rip=%#" PRIx64
                                    " rsp=%#" PRIx64,
                                    gpr[REG_RAX], frame->State.rip, rsp);
            }
            active_run->failed = true;
            return gpr[REG_RAX] = static_cast<u64>(-ENOSYS);
        }

        Recompiled::GuestRegisters registers{};
        for (size_t i = 0; i < ArgRegisters.size(); ++i) {
            registers.gpr[i] = gpr[ArgRegisters[i]];
        }
        // SYSCALL replaces RCX; the veneer saved the fourth argument in R10.
        registers.gpr[3] = gpr[REG_R10];
        if (rsp <= active_run->stack_top - 2 * sizeof(u64)) {
            std::memcpy(&registers.stack_argument, reinterpret_cast<const void*>(rsp + sizeof(u64)),
                        sizeof(u64));
        }
        Vectors xmm{}, ymm{};
        context->ReconstructXMMRegisters(frame->Thread, xmm.data(), features.SupportsAVX ? ymm.data() : nullptr);
        std::memcpy(registers.xmm, xmm.data(), sizeof(registers.xmm));
        const auto previous_return = active_run->import_return;
        std::memcpy(&active_run->import_return, reinterpret_cast<const void*>(rsp), sizeof(VAddr));
        const auto* stack_args = reinterpret_cast<const u64*>(rsp + sizeof(u64));
        host->call(host->data, registers,
                   {stack_args, (active_run->stack_top - rsp - sizeof(u64)) / sizeof(u64)});
        active_run->import_return = previous_return;
        if (std::exchange(active_run->switched_fiber, false)) {
            return gpr[REG_RAX];
        }
        std::memcpy(xmm.data(), registers.out_xmm, sizeof(registers.out_xmm));
        context->SetXMMRegistersFromState(frame->Thread, xmm.data(), features.SupportsAVX ? ymm.data() : nullptr);
        gpr[REG_RDX] = registers.out_gpr[1];
        // With OS_GENERIC FEX fills RAX from the frame, not the C++ return value.
        return gpr[REG_RAX] = registers.out_gpr[0];
    }
};

FexRuntime::FexRuntime(std::unique_ptr<State> state) : state{std::move(state)} {}
FexRuntime::~FexRuntime() = default;

std::unique_ptr<FexRuntime> FexRuntime::Create() {
    if (sysconf(_SC_PAGESIZE) != FexPageSize) {
        return nullptr;
    }
    auto state = std::make_unique<State>();
    auto* stubs = mmap(nullptr, StubArenaSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS,
                       -1, 0);
    if (stubs == MAP_FAILED) {
        return nullptr;
    }
    state->stubs = static_cast<u8*>(stubs);
    state->stubs[0] = 0xf4; // HLT: stop after the guest function returns.
    state->stubs[2] = 0x0f; // UD2: a guest fiber entry must yield instead of returning.
    state->stubs[3] = 0x0b;
    state->stubs[2] = 0x0f;
    state->stubs[3] = 0x3e; // FEX CALLBACKRET: return to the native caller.
    state->signals.callback_return = reinterpret_cast<VAddr>(state->stubs + 2);
    state->ranges.emplace_back(state->stubs, StubArenaSize);
    state->features = FEX::FetchHostFeatures();
    state->context = FEXCore::Context::Context::CreateNewContext(state->features);
    if (!state->context) {
        return nullptr;
    }
    state->context->SetSignalDelegator(&state->signals);
    state->context->SetSyscallHandler(state.get());
    state->context->EnableExitOnHLT();
    if (!state->context->InitCore()) {
        return nullptr;
    }
    return std::unique_ptr<FexRuntime>{new FexRuntime{std::move(state)}};
}

bool FexRuntime::AddCode(std::span<const u8> code) {
    if (code.empty()) {
        return false;
    }
    std::scoped_lock lock{state->registry_mutex};
    state->ranges.push_back(code);
    return true;
}

bool FexRuntime::IsCode(VAddr address) const {
    return state->QueryGuestExecutableRange(nullptr, address).Size != 0;
}

bool FexRuntime::HasActiveThread() const {
    return active_run != nullptr && active_run->runtime == this;
}

void FexRuntime::Invalidate(VAddr address, u64 size) {
    state->InvalidateGuestCodeRange(nullptr, address, size);
}

VAddr FexRuntime::AddHostCall(HostCall call, const void* data) {
    std::scoped_lock lock{state->registry_mutex};
    const size_t index = state->imports.size();
    if (call == nullptr || index >= StubArenaSize / GuestStubSize - 1) {
        return 0;
    }
    auto* stub = state->stubs + (index + 1) * GuestStubSize;
    // mov r10, rcx; mov eax, id; syscall; ret
    std::array<u8, GuestStubSize> code{0x49, 0x89, 0xca, 0xb8, 0, 0, 0, 0, 0x0f, 0x05, 0xc3};
    const u32 id = FirstHostOperation + static_cast<u32>(index);
    std::memcpy(code.data() + 4, &id, sizeof(id));
    std::memcpy(stub, code.data(), code.size());
    state->imports.push_back({call, data});
    return reinterpret_cast<VAddr>(stub);
}

bool FexRuntime::Run(VAddr entry, std::span<u8> stack, VAddr tls,
                     Recompiled::GuestRegisters& registers, bool stack_argument,
                     GuestFpControl fp_control) {
    // libSceFiber accepts explicit guest stacks as small as 512 bytes.
    if (active_run != nullptr || stack.size() < 512 || !IsCode(entry)) {
        return false;
    }
    const VAddr top = reinterpret_cast<VAddr>(stack.data() + stack.size()) & ~VAddr{15};
    const VAddr rsp = top - (stack_argument ? 3 : 1) * sizeof(u64);
    const auto stop = reinterpret_cast<VAddr>(state->stubs);
    std::memcpy(reinterpret_cast<void*>(rsp), &stop, sizeof(stop));
    if (stack_argument) {
        std::memcpy(reinterpret_cast<void*>(rsp + sizeof(u64)), &registers.stack_argument,
                    sizeof(u64));
    }
    return Execute(entry, stack, tls, rsp, registers, fp_control);
}

bool FexRuntime::RunProcess(VAddr entry, std::span<u8> stack, VAddr tls,
                            Recompiled::GuestRegisters& registers,
                            std::span<const u64, 2> entry_words) {
    if (active_run != nullptr || stack.size() < FexPageSize || !IsCode(entry)) {
        return false;
    }
    const VAddr top = reinterpret_cast<VAddr>(stack.data() + stack.size()) & ~VAddr{15};
    const VAddr rsp = top - 3 * sizeof(u64);
    std::memcpy(reinterpret_cast<void*>(rsp), entry_words.data(), entry_words.size_bytes());
    return Execute(entry, stack, tls, rsp, registers, {});
}

VAddr FexRuntime::ImportReturn() const {
    return HasActiveThread() ? active_run->import_return : 0;
}

GuestFpControl FexRuntime::GetFpControl() const {
    if (!HasActiveThread()) {
        return {};
    }
    const auto& cpu = active_run->thread->CurrentFrame->State;
    return {cpu.mxcsr, cpu.FCW};
}

bool FexRuntime::Execute(VAddr entry, std::span<u8> stack, VAddr tls, VAddr rsp,
                         Recompiled::GuestRegisters& registers, GuestFpControl fp_control) {
    CallRetStack callret;
    auto* base = callret.Prepare();
    if (base == nullptr) {
        return false;
    }
    auto* context = state->context.get();
    auto* thread = context->CreateThread(entry, rsp);
    if (thread == nullptr) {
        return false;
    }
    thread->CallRetStackBase = base;
    auto& cpu = thread->CurrentFrame->State;
    cpu.callret_sp = reinterpret_cast<VAddr>(base) + CallRetStack::InitialOffset;
    using CpuState = FEXCore::Core::CPUState;
    std::array<CpuState::gdt_segment, 32> gdt{};
    cpu.segment_arrays[CpuState::SEGMENT_ARRAY_INDEX_GDT] = gdt.data();
    cpu.segment_arrays[CpuState::SEGMENT_ARRAY_INDEX_LDT] = gdt.data();
    cpu.cs_idx = CpuState::DEFAULT_USER_CS << 3;
    auto* code_segment = CpuState::GetSegmentFromIndex(cpu, cpu.cs_idx);
    CpuState::SetGDTLimit(code_segment, 0xf'ffff);
    code_segment->L = 1;
    cpu.fs_cached = tls;
    cpu.mxcsr = fp_control.mxcsr;
    cpu.FCW = fp_control.fcw;
    state->SetArguments(thread, registers);
    {
        std::scoped_lock lock{state->threads_mutex};
        state->threads.push_back(thread);
    }

    RunState run{this, thread, reinterpret_cast<VAddr>(stack.data()),
                 reinterpret_cast<VAddr>(stack.data() + stack.size())};
    run.fiber_return = reinterpret_cast<VAddr>(state->stubs + 2);
    run.callret = &callret;
    run.context = state.get();
    run.discard = [](RunState& retiring) {
        auto* owner = static_cast<State*>(retiring.context);
        {
            std::scoped_lock lock{owner->threads_mutex};
            std::erase(owner->threads, retiring.thread);
        }
        owner->context->DestroyThread(retiring.thread);
    };
    active_run = &run;
    context->ExecuteThread(thread);
    active_run = nullptr;

    const bool returned = !run.failed && cpu.gregs[REG_RSP] == rsp + sizeof(u64) &&
                          cpu.rip == reinterpret_cast<VAddr>(state->stubs);
    if (!returned) {
        __android_log_print(ANDROID_LOG_ERROR, LogTag,
                            "Guest execution stopped: entry=%#" PRIx64 " rip=%#" PRIx64
                            " rsp=%#" PRIx64,
                            entry, cpu.rip, cpu.gregs[REG_RSP]);
    }
    state->ReadResults(thread, registers);
    run.discard(run);
    return returned;
}

bool FexRuntime::Callback(VAddr entry, Recompiled::GuestRegisters& registers, bool stack_argument) {
    auto* run = active_run;
    if (run == nullptr || run->runtime != this || run->failed ||
        state->QueryGuestExecutableRange(nullptr, entry).Size == 0) {
        return false;
    }
    auto* frame = run->thread->CurrentFrame;
    auto& cpu = frame->State;
    const VAddr rsp = cpu.gregs[REG_RSP];
    // Reserve the caller's red zone and make the entry RSP 8 mod 16. FEX subtracts 16.
    if (rsp < run->stack_bottom || rsp > run->stack_top || rsp - run->stack_bottom < 176) {
        return false;
    }
    const VAddr callback_rsp = ((rsp - 128) & ~VAddr{15}) - sizeof(u64);
    if (stack_argument) {
        std::memcpy(reinterpret_cast<void*>(callback_rsp - sizeof(u64)), &registers.stack_argument,
                    sizeof(u64));
    }

    const auto saved_gprs = std::to_array(cpu.gregs);
    const auto saved_flags = std::to_array(cpu.flags);
    const auto saved_xmm = cpu.xmm;
    alignas(16) u8 saved_avx_high[sizeof(cpu.avx_high)];
    alignas(16) u8 saved_mm[sizeof(cpu.mm)];
    std::memcpy(saved_avx_high, cpu.avx_high, sizeof(cpu.avx_high));
    std::memcpy(saved_mm, cpu.mm, sizeof(cpu.mm));
    const auto saved_rip = cpu.rip;
    const auto saved_callret = cpu.callret_sp;
    const auto saved_pf = cpu.pf_raw;
    const auto saved_af = cpu.af_raw;
    const auto saved_mxcsr = cpu.mxcsr;
    const auto saved_fcw = cpu.FCW;
    const auto saved_ftw = cpu.AbridgedFTW;
    const auto saved_syscall = frame->InSyscallInfo;
    state->SetArguments(run->thread, registers);
    cpu.gregs[REG_RSP] = callback_rsp;
    state->context->HandleCallback(run->thread, entry);
    state->ReadResults(run->thread, registers);
    const bool returned = !run->failed && cpu.gregs[REG_RSP] == callback_rsp;
    std::ranges::copy(saved_gprs, cpu.gregs);
    std::ranges::copy(saved_flags, cpu.flags);
    cpu.xmm = saved_xmm;
    std::memcpy(cpu.avx_high, saved_avx_high, sizeof(cpu.avx_high));
    std::memcpy(cpu.mm, saved_mm, sizeof(cpu.mm));
    cpu.rip = saved_rip;
    cpu.callret_sp = saved_callret;
    cpu.pf_raw = saved_pf;
    cpu.af_raw = saved_af;
    cpu.mxcsr = saved_mxcsr;
    cpu.FCW = saved_fcw;
    cpu.AbridgedFTW = saved_ftw;
    frame->InSyscallInfo = saved_syscall;
    return returned;
}

} // namespace Core::AndroidGuest
