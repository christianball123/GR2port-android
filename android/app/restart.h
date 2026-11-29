// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <SDL3/SDL_system.h>
#include <jni.h>

namespace Gr2Port::Android {

inline bool RequestRestart() {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (env == nullptr || env->PushLocalFrame(4) != JNI_OK) {
        if (env != nullptr) {
            env->ExceptionClear();
        }
        return false;
    }
    const auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    const auto type = activity ? env->GetObjectClass(activity) : nullptr;
    const auto restart = type ? env->GetMethodID(type, "requestRestart", "()V") : nullptr;
    if (restart) {
        env->CallVoidMethod(activity, restart);
    }
    const bool ok = restart && !env->ExceptionCheck();
    if (!ok) {
        env->ExceptionClear();
    }
    env->PopLocalFrame(nullptr);
    return ok;
}

} // namespace Gr2Port::Android
