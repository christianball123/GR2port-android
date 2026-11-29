// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "guest/host_import.h"

namespace Core::AndroidGuest {

VAddr RegisterCallback(FexRuntime::HostCall call, const void* data);

template <typename R, typename... Args>
VAddr CallbackAddress(R (*callback)(Args...)) {
    static_assert(((Detail::Integer<Args> || Detail::Vector<Args>) && ...) &&
                      (Detail::Integer<R> || Detail::Vector<R> || std::is_void_v<R>),
                  "FEX renderer callbacks require a supported PS4 signature");
    using Callback = decltype(callback);
    return RegisterCallback(
        [](const void* data, Recompiled::GuestRegisters& registers, std::span<const u64> stack) {
            const auto invoke = reinterpret_cast<Callback>(const_cast<void*>(data));
            Detail::Import<Callback>::InvokeFunction(invoke, "renderer callback", registers, stack);
        },
        reinterpret_cast<const void*>(callback));
}

} // namespace Core::AndroidGuest
