// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstring>
#include <span>
#include <tuple>
#include <type_traits>

#include "guest/fex_runtime.h"

namespace Core::AndroidGuest {

VAddr RegisterImport(FexRuntime::HostCall call, const char* name);
[[noreturn]] void ImportError(const char* name, const char* reason);

namespace Detail {

template <typename T>
inline constexpr bool Integer = std::is_pointer_v<T> || std::is_enum_v<T> ||
    (std::is_integral_v<T> && !std::is_same_v<T, __int128_t> && !std::is_same_v<T, __uint128_t>);

template <typename T>
inline constexpr bool Vector = std::is_same_v<T, float> || std::is_same_v<T, double>;

struct Arguments {
    const Recompiled::GuestRegisters& registers;
    std::span<const u64> stack;
    const char* name;
    size_t gpr = 0;
    size_t xmm = 0;

    const void* NextStackSlot() {
        if (stack.empty()) {
            ImportError(name, "argument outside the guest stack");
        }
        const auto* slot = stack.data();
        stack = stack.subspan(1);
        return slot;
    }

    template <typename T>
    T Read() {
        if constexpr (Vector<T>) {
            const void* slot = xmm < std::size(registers.xmm) ? registers.xmm[xmm++] : NextStackSlot();
            T value;
            std::memcpy(&value, slot, sizeof(value));
            return value;
        } else {
            u64 value;
            if (gpr < std::size(registers.gpr)) {
                value = registers.gpr[gpr++];
            } else {
                std::memcpy(&value, NextStackSlot(), sizeof(value));
            }
            if constexpr (std::is_pointer_v<T>) {
                return reinterpret_cast<T>(value);
            } else if constexpr (std::is_same_v<T, bool>) {
                return static_cast<u8>(value) != 0;
            } else {
                return static_cast<T>(value);
            }
        }
    }
};

template <typename Signature>
struct Import {
    template <auto Function>
    static void Invoke(const void* name, Recompiled::GuestRegisters&, std::span<const u64>) {
        ImportError(static_cast<const char*>(name), "unsupported PS4 signature");
    }
};

template <typename R, typename... Args>
struct Import<R (*)(Args...)> {
    template <auto Function>
    static void Invoke(const void* name, Recompiled::GuestRegisters& registers,
                       std::span<const u64> stack) {
        InvokeFunction(Function, static_cast<const char*>(name), registers, stack);
    }

    static void InvokeFunction(R (*function)(Args...), const char* name,
                               Recompiled::GuestRegisters& registers, std::span<const u64> stack) {
        if constexpr (((Integer<Args> || Vector<Args>) && ...) &&
                      (Integer<R> || Vector<R> || std::is_void_v<R>)) {
            Arguments args{registers, stack, name};
            auto values = std::tuple<Args...>{args.Read<Args>()...};
            if constexpr (std::is_void_v<R>) {
                std::apply(function, values);
            } else {
                const auto result = std::apply(function, values);
                if constexpr (Vector<R>) {
                    std::memcpy(registers.out_xmm[0], &result, sizeof(result));
                } else if constexpr (std::is_pointer_v<R>) {
                    registers.out_gpr[0] = reinterpret_cast<u64>(result);
                } else {
                    registers.out_gpr[0] = static_cast<u64>(result);
                }
            }
        } else {
            ImportError(name, "unsupported PS4 argument or result type");
        }
    }
};

template <typename R, typename... Args>
struct Import<R (*)(Args...) noexcept> : Import<R (*)(Args...)> {};

} // namespace Detail

template <auto Function>
VAddr ImportAddress(const char* name) {
    return RegisterImport(&Detail::Import<decltype(Function)>::template Invoke<Function>, name);
}

} // namespace Core::AndroidGuest
