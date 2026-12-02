// SPDX-FileCopyrightText: Copyright 2026 GR2port
// SPDX-License-Identifier: GPL-2.0-or-later

// JNI entry points of the Android Second Screen Companion. The data and commands themselves live in
// companion_data.cpp, which the Linux AArch64 companion shares.

#include <span>
#include <string>
#include <vector>
#include <jni.h>
#include "companion_data.h"

namespace {

namespace Companion = Gr2Port::Companion;

jbyteArray ByteArray(JNIEnv* env, std::span<const u8> bytes) {
    if (bytes.empty()) return nullptr;
    auto data = env->NewByteArray(static_cast<jsize>(bytes.size()));
    if (data) env->SetByteArrayRegion(data, 0, static_cast<jsize>(bytes.size()),
                                    reinterpret_cast<const jbyte*>(bytes.data()));
    return data;
}

jobjectArray ByteArrays(JNIEnv* env, const std::vector<Companion::Bytes>& items) {
    const auto byte_array = env->FindClass("[B");
    if (!byte_array) return nullptr;
    const auto result = env->NewObjectArray(static_cast<jsize>(items.size()), byte_array, nullptr);
    if (!result) return nullptr;
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].empty()) continue;
        const auto bytes = ByteArray(env, items[i]);
        if (!bytes) return nullptr;
        env->SetObjectArrayElement(result, static_cast<jsize>(i), bytes);
        env->DeleteLocalRef(bytes);
        if (env->ExceptionCheck()) return nullptr;
    }
    return result;
}

std::string String(JNIEnv* env, jstring value) {
    if (!value) return {};
    const char* chars = env->GetStringUTFChars(value, nullptr);
    if (!chars) return {};
    std::string result(chars);
    env->ReleaseStringUTFChars(value, chars);
    return result;
}

} // namespace

extern "C" JNIEXPORT jboolean JNICALL
Java_org_gr2port_android_GameActivity_nativeCompanionEnabled(JNIEnv*, jclass) {
    return Companion::Enabled();
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_gr2port_android_GameActivity_nativeToggleCompanion(JNIEnv*, jclass) {
    return Companion::Toggle();
}

extern "C" JNIEXPORT jint JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeState(JNIEnv*, jclass) {
    return Companion::State();
}

extern "C" JNIEXPORT jstring JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMetrics(JNIEnv* env, jclass) {
    return env->NewStringUTF(Companion::Metrics().c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeJournal(JNIEnv* env, jclass) {
    return env->NewStringUTF(Companion::Journal().c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeSetActive(JNIEnv*, jclass, jboolean active) {
    Companion::SetActive(active);
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMenuArt(JNIEnv* env, jclass) {
    const auto art = Companion::MenuArt();
    return art ? ByteArrays(env, *art) : nullptr;
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMenuFonts(JNIEnv* env, jclass) {
    const auto fonts = Companion::MenuFonts();
    return fonts ? ByteArrays(env, *fonts) : nullptr;
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeTalismanText(JNIEnv* env, jclass) {
    return ByteArray(env, Companion::TalismanText());
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMissionText(JNIEnv* env, jclass) {
    return ByteArray(env, Companion::MissionText());
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMapTile(JNIEnv* env, jclass, jstring area) {
    if (!area) return nullptr;
    return ByteArray(env, Companion::MapTile(String(env, area)));
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeAction(JNIEnv*, jclass, jint action) {
    return Companion::Action(action);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMapDrag(JNIEnv*, jclass, jfloat x, jfloat y,
                                                            jboolean active) {
    return Companion::MapDrag(x, y, active);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMapTap(JNIEnv*, jclass, jfloat x, jfloat y,
                                                           jfloat radius) {
    return Companion::MapTap(x, y, radius);
}

extern "C" JNIEXPORT jlong JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeRequestMissionWaypoint(JNIEnv* env, jclass,
                                                                          jstring mission, jboolean clear) {
    if (!mission) return 0;
    return static_cast<jlong>(Companion::RequestMissionWaypoint(String(env, mission), clear));
}

extern "C" JNIEXPORT jint JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMissionWaypointResult(JNIEnv*, jclass, jlong request) {
    return Companion::MissionWaypointResult(static_cast<u64>(request));
}

extern "C" JNIEXPORT jlong JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeRequestPreview(JNIEnv*, jclass) {
    return static_cast<jlong>(Companion::RequestPreview());
}

extern "C" JNIEXPORT void JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeSetMapRequested(JNIEnv*, jclass, jboolean requested) {
    Companion::SetMapRequested(requested);
}

extern "C" JNIEXPORT jlong JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeRequestMapFrame(JNIEnv*, jclass) {
    return static_cast<jlong>(Companion::RequestMapFrame());
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMapFrame(JNIEnv* env, jclass, jlong request) {
    return ByteArray(env, Companion::MapFrame(static_cast<u64>(request)));
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_org_gr2port_android_CompanionPresentation_nativePreview(JNIEnv* env, jclass, jlong request) {
    return ByteArray(env, Companion::Preview(static_cast<u64>(request)));
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeTrophies(JNIEnv* env, jclass) {
    return ByteArray(env, Companion::Trophies());
}
