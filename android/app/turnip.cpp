// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <array>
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

std::array<std::string, 2> DriverPaths() {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env || env->PushLocalFrame(8) != JNI_OK) {
        return {};
    }
    const auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    const auto activity_class = activity ? env->GetObjectClass(activity) : nullptr;
    const auto method = activity_class
                            ? env->GetMethodID(activity_class, "getVulkanDriverConfiguration",
                                               "()[Ljava/lang/String;")
                            : nullptr;
    const auto values = method ? static_cast<jobjectArray>(env->CallObjectMethod(activity, method))
                               : nullptr;
    std::array<std::string, 2> paths;
    if (values && !env->ExceptionCheck() && env->GetArrayLength(values) == 2) {
        for (jsize i = 0; i < 2; ++i) {
            const auto value = static_cast<jstring>(env->GetObjectArrayElement(values, i));
            if (!value) break;
            const char* path = env->GetStringUTFChars(value, nullptr);
            if (!path) break;
            paths[i] = path;
            env->ReleaseStringUTFChars(value, path);
        }
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
    }
    env->PopLocalFrame(nullptr);
    return paths;
}

} // namespace

PFN_vkGetInstanceProcAddr CustomVulkanGetProcAddress() {
    static const auto proc = []() -> PFN_vkGetInstanceProcAddr {
        auto [hooks, library] = DriverPaths();
        if (hooks.empty() || library.empty()) {
            return nullptr;
        }
        const std::filesystem::path path{library};
        std::error_code ec;
        if (!std::filesystem::is_regular_file(path, ec)) {
            LOG_ERROR(Render_Vulkan, "GR2port: selected Vulkan driver is missing: {}",
                      path.filename().string());
            return nullptr;
        }
        hooks += '/';
        const auto directory = path.parent_path().string() + '/';
        const auto name = path.filename().string();
        LOG_INFO(Render_Vulkan, "GR2port: trying Android Vulkan driver {}", name);
        void* loader = adrenotools_open_libvulkan(RTLD_NOW, ADRENOTOOLS_DRIVER_CUSTOM, nullptr,
                                                 hooks.c_str(), directory.c_str(), name.c_str(),
                                                 nullptr, nullptr);
        const auto get_proc = loader ? reinterpret_cast<PFN_vkGetInstanceProcAddr>(
                                           dlsym(loader, "vkGetInstanceProcAddr"))
                                     : nullptr;
        if (!get_proc) {
            const char* error = dlerror();
            LOG_ERROR(Render_Vulkan, "GR2port: could not open Vulkan driver {}: {}", name,
                      error ? error : "driver setup failed");
            if (loader) dlclose(loader);
        }
        // The loader stays open for the lifetime of its instances and devices.
        return get_proc;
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
