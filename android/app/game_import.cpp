// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <exception>
#include <jni.h>

#include "core/game_check/game_check.h"

extern "C" JNIEXPORT jstring JNICALL
Java_org_gr2port_android_SetupActivity_validateImport(JNIEnv* env, jclass, jstring folder) {
    const char* path = env->GetStringUTFChars(folder, nullptr);
    if (!path) {
        return nullptr;
    }
    std::string error;
    try {
        error = Gr2Port::GameCheck::ValidateImport(path);
    } catch (const std::exception&) {
        error = "The extracted game files could not be read.";
    }
    env->ReleaseStringUTFChars(folder, path);
    return env->NewStringUTF(error.c_str());
}
