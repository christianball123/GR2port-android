// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <android/log.h>
#include <android/native_activity.h>
#include <dlfcn.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <vulkan/vulkan.h>

#include <adrenotools/driver.h>

PFN_vkGetInstanceProcAddr gr2_turnip_proc_addr(ANativeActivity* activity) {
    JNIEnv* env = activity->env;
    jclass activity_class = (*env)->GetObjectClass(env, activity->clazz);
    jmethodID get_info = (*env)->GetMethodID(env, activity_class, "getApplicationInfo",
                                            "()Landroid/content/pm/ApplicationInfo;");
    jobject app_info = get_info ? (*env)->CallObjectMethod(env, activity->clazz, get_info) : NULL;
    jclass app_info_class = app_info ? (*env)->GetObjectClass(env, app_info) : NULL;
    jfieldID lib_dir = app_info_class ? (*env)->GetFieldID(env, app_info_class, "nativeLibraryDir",
                                                         "Ljava/lang/String;") : NULL;
    jstring dir = lib_dir ? (*env)->GetObjectField(env, app_info, lib_dir) : NULL;
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        dir = NULL;
    }
    const char* native_dir = dir ? (*env)->GetStringUTFChars(env, dir, NULL) : NULL;
    if (!native_dir) {
        __android_log_print(ANDROID_LOG_ERROR, "GR2Probe", "Cannot read nativeLibraryDir");
        return NULL;
    }

    char hooks[PATH_MAX];
    const int size = snprintf(hooks, sizeof(hooks), "%s/", native_dir);
    (*env)->ReleaseStringUTFChars(env, dir, native_dir);
    if (size < 0 || (size_t)size >= sizeof(hooks)) {
        return NULL;
    }

    void* loader = adrenotools_open_libvulkan(RTLD_NOW, ADRENOTOOLS_DRIVER_CUSTOM, NULL, hooks,
                                             hooks, "libvulkan_freedreno.so", NULL, NULL);
    if (!loader) {
        const char* error = dlerror();
        __android_log_print(ANDROID_LOG_ERROR, "GR2Probe", "Could not open Turnip: %s",
                            error ? error : "driver setup failed");
        return NULL;
    }
    return (PFN_vkGetInstanceProcAddr)dlsym(loader, "vkGetInstanceProcAddr");
}
