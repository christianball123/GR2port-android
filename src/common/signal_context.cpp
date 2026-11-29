// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "common/arch.h"
#include "common/signal_context.h"

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__) && defined(ARCH_ARM64)
#include <cstddef>
#include <cstring>
#include <asm/sigcontext.h>
#include <sys/ucontext.h>
#elif defined(__FreeBSD__)
#include <machine/npx.h>
#include <sys/ucontext.h>
#else
#include <sys/ucontext.h>
#endif

namespace Common {

#if defined(__linux__) && defined(ARCH_ARM64)
namespace {
constexpr u64 ExceptionClass(u64 esr) {
    return (esr >> 26) & 0x3f;
}

u64 Arm64SignalEsr(const void* ctx) {
    const auto& records = static_cast<const ucontext_t*>(ctx)->uc_mcontext.__reserved;
    for (std::size_t offset = 0; offset + sizeof(_aarch64_ctx) <= sizeof(records);) {
        _aarch64_ctx header;
        std::memcpy(&header, records + offset, sizeof(header));
        if (header.magic == 0 || header.size < sizeof(header) ||
            header.size > sizeof(records) - offset || header.size % 16 != 0) {
            break;
        }
        if (header.magic == ESR_MAGIC && header.size >= sizeof(esr_context)) {
            esr_context record;
            std::memcpy(&record, records + offset, sizeof(record));
            return record.esr;
        }
        offset += header.size;
    }
    return 0;
}
} // namespace
#endif

void* GetRip(void* ctx) {
#if defined(_WIN32)
    return (void*)((EXCEPTION_POINTERS*)ctx)->ContextRecord->Rip;
#elif defined(__APPLE__) && defined(ARCH_X86_64)
    return (void*)((ucontext_t*)ctx)->uc_mcontext->__ss.__rip;
#elif defined(__APPLE__) && defined(ARCH_ARM64)
    return (void*)((ucontext_t*)ctx)->uc_mcontext->__ss.__pc;
#elif defined(__FreeBSD__)
    return (void*)((ucontext_t*)ctx)->uc_mcontext.mc_rip;
#elif defined(ARCH_X86_64)
    return (void*)((ucontext_t*)ctx)->uc_mcontext.gregs[REG_RIP];
#elif defined(__linux__) && defined(ARCH_ARM64)
    return reinterpret_cast<void*>(static_cast<ucontext_t*>(ctx)->uc_mcontext.pc);
#else
#error "Unsupported architecture"
#endif
}

bool IsWriteError(void* ctx) {
#if defined(_WIN32)
    return ((EXCEPTION_POINTERS*)ctx)->ExceptionRecord->ExceptionInformation[0] == 1;
#elif defined(__APPLE__) && defined(ARCH_X86_64)
    return ((ucontext_t*)ctx)->uc_mcontext->__es.__err & 0x2;
#elif defined(__APPLE__) && defined(ARCH_ARM64)
    return ((ucontext_t*)ctx)->uc_mcontext->__es.__esr & 0x40;
#elif defined(__FreeBSD__) && defined(ARCH_X86_64)
    return ((ucontext_t*)ctx)->uc_mcontext.mc_err & 0x2;
#elif defined(ARCH_X86_64)
    return ((ucontext_t*)ctx)->uc_mcontext.gregs[REG_ERR] & 0x2;
#elif defined(__linux__) && defined(ARCH_ARM64)
    const u64 esr = Arm64SignalEsr(ctx);
    constexpr u64 WriteNotRead = 1 << 6;
    constexpr u64 DataAbortFromLowerEL = 0x24;
    return ExceptionClass(esr) == DataAbortFromLowerEL && (esr & WriteNotRead) != 0;
#else
#error "Unsupported architecture"
#endif
}

bool IsExecuteError(void* ctx) {
#if defined(_WIN32)
    return ((EXCEPTION_POINTERS*)ctx)->ExceptionRecord->ExceptionInformation[0] == 0xf;
#elif defined(__APPLE__) && defined(ARCH_X86_64)
    return ((ucontext_t*)ctx)->uc_mcontext->__es.__err & 0x10;
#elif defined(__FreeBSD__) && defined(ARCH_X86_64)
    return ((ucontext_t*)ctx)->uc_mcontext.mc_err & 0x10;
#elif defined(ARCH_X86_64)
    return ((ucontext_t*)ctx)->uc_mcontext.gregs[REG_ERR] & 0x10;
#elif defined(__linux__) && defined(ARCH_ARM64)
    constexpr u64 InstructionAbortFromLowerEL = 0x20;
    return ExceptionClass(Arm64SignalEsr(ctx)) == InstructionAbortFromLowerEL;
#else
#error "Unsupported architecture"
#endif
}

} // namespace Common
