// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <exception>
#include <jni.h>

#include "graphics/gr2port/graphics_menu.h"

extern "C" JNIEXPORT jstring JNICALL
Java_org_gr2port_android_LauncherGraphics_readSettings(JNIEnv* env, jclass, jstring path,
                                                      jstring edits, jboolean save) {
    const char* config = env->GetStringUTFChars(path, nullptr);
    if (!config) {
        return nullptr;
    }
    const char* changes = env->GetStringUTFChars(edits, nullptr);
    std::string result;
    if (changes) {
        try {
            result = Gr2Port::GraphicsMenu::LauncherSettings(config, changes, save == JNI_TRUE);
        } catch (const std::exception&) {
        }
        env->ReleaseStringUTFChars(edits, changes);
    }
    env->ReleaseStringUTFChars(path, config);
    return result.empty() ? nullptr : env->NewStringUTF(result.c_str());
}
