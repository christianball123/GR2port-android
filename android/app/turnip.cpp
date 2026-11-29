// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <filesystem>
#include <string>

#include <SDL3/SDL_system.h>
#include <SDL3/SDL_video.h>
#include <adrenotools/driver.h>
#include <android/native_window.h>
#include <dlfcn.h>
#include <jni.h>

#include "android/app/turnip.h"
#include <vulkan/vulkan_android.h>

#include "common/logging/log.h"

namespace Gr2Port::Android {
namespace {

std::string NativeLibraryDirectory() {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env || env->PushLocalFrame(8) != JNI_OK) {
        return {};
    }
    const auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    const auto activity_class = activity ? env->GetObjectClass(activity) : nullptr;
    const auto method = activity_class
                            ? env->GetMethodID(activity_class, "getApplicationInfo",
                                               "()Landroid/content/pm/ApplicationInfo;")
                            : nullptr;
    const auto info = method ? env->CallObjectMethod(activity, method) : nullptr;
    const auto info_class = info ? env->GetObjectClass(info) : nullptr;
    const auto field = info_class ? env->GetFieldID(info_class, "nativeLibraryDir", "Ljava/lang/String;")
                                  : nullptr;
    const auto value = field ? static_cast<jstring>(env->GetObjectField(info, field)) : nullptr;
    std::string directory;
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
    } else if (value) {
        if (const auto* path = env->GetStringUTFChars(value, nullptr)) {
            directory = path;
            env->ReleaseStringUTFChars(value, path);
        } else if (env->ExceptionCheck()) {
            env->ExceptionClear();
        }
    }
    env->PopLocalFrame(nullptr);
    return directory;
}

} // namespace

PFN_vkGetInstanceProcAddr TurnipGetProcAddress() {
    static const auto proc = []() -> PFN_vkGetInstanceProcAddr {
        auto directory = NativeLibraryDirectory();
        if (directory.empty()) {
            return nullptr;
        }
        directory += '/';
        constexpr char Driver[] = "libvulkan_freedreno.so";
        std::error_code ec;
        if (!std::filesystem::is_regular_file(directory + Driver, ec)) {
            return nullptr;
        }
        void* loader = adrenotools_open_libvulkan(RTLD_NOW, ADRENOTOOLS_DRIVER_CUSTOM, nullptr,
                                                 directory.c_str(), directory.c_str(), Driver,
                                                 nullptr, nullptr);
        if (!loader) {
            const char* error = dlerror();
            LOG_ERROR(Render_Vulkan, "GR2port: could not open Turnip: {}",
                      error ? error : "driver setup failed");
            return nullptr;
        }
        // The loader stays open for the lifetime of its instances and devices.
        return reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(loader, "vkGetInstanceProcAddr"));
    }();
    return proc;
}

VkResult CreateSurface(SDL_Window* window, VkInstance instance, PFN_vkGetInstanceProcAddr proc,
                       VkSurfaceKHR* surface) {
    auto* native_window = static_cast<ANativeWindow*>(SDL_GetPointerProperty(
        SDL_GetWindowProperties(window), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr));
    if (!native_window) {
        return VK_ERROR_SURFACE_LOST_KHR;
    }
    const auto create = reinterpret_cast<PFN_vkCreateAndroidSurfaceKHR>(
        proc(instance, "vkCreateAndroidSurfaceKHR"));
    if (!create) {
        return VK_ERROR_EXTENSION_NOT_PRESENT;
    }
    const VkAndroidSurfaceCreateInfoKHR info{
        .sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR,
        .window = native_window,
    };
    return create(instance, &info, nullptr, surface);
}

} // namespace Gr2Port::Android
