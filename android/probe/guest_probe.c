// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <android/log.h>
#include <android/native_activity.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

#include "bbcpu.h"

#define TAG "GR2Probe"

#ifdef GR2_PROBE_TURNIP
PFN_vkGetInstanceProcAddr gr2_turnip_proc_addr(ANativeActivity* activity);
#endif

uint64_t bb_image_base;

void* runtime_low_map(size_t size, int prot) {
    void* result = mmap(NULL, size, prot, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return result == MAP_FAILED ? NULL : result;
}

static unsigned host_calls;

static uint64_t host_add(uint64_t lhs, uint64_t rhs) {
    ++host_calls;
    return lhs + rhs;
}

static bool guest_round_trip(size_t page_size) {
    // movabs rax, host_add; sub rsp, 8; call rax; add rsp, 8; add rax, 1; ret
    static const uint8_t code[] = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0,
                                   0x48, 0x83, 0xec, 8, 0xff, 0xd0,
                                   0x48, 0x83, 0xc4, 8, 0x48, 0x83, 0xc0, 1, 0xc3};
    uint8_t* guest = runtime_low_map(page_size, PROT_READ | PROT_WRITE);
    if (!guest) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "Could not map the guest fixture");
        return false;
    }
    memcpy(guest, code, sizeof(code));
    const uint64_t callback = (uintptr_t)host_add;
    memcpy(guest + 2, &callback, sizeof(callback));
    if (mprotect(guest, page_size, PROT_READ) != 0) {
        munmap(guest, page_size);
        __android_log_print(ANDROID_LOG_ERROR, TAG, "Could not protect the guest fixture");
        return false;
    }

    bb_image_base = (uintptr_t)guest;
    bbcpu_add_guest_code(bb_image_base, sizeof(code));
    const uint64_t args[] = {40, 1};
    const uint64_t result = bbcpu_call(bb_image_base, 2, args);
    __android_log_print(ANDROID_LOG_INFO, TAG, "Guest returned %" PRIu64 "; host calls: %u",
                        result, host_calls);
    // bbcpu retains registered ranges for the process lifetime.
    return result == 42 && host_calls == 1;
}

static bool report_vulkan(PFN_vkGetInstanceProcAddr get_proc) {
    if (!get_proc) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "Vulkan loader entry point unavailable");
        return false;
    }
    uint32_t loader_version = VK_API_VERSION_1_0;
    PFN_vkEnumerateInstanceVersion enumerate_version =
        (PFN_vkEnumerateInstanceVersion)get_proc(NULL, "vkEnumerateInstanceVersion");
    if (enumerate_version && enumerate_version(&loader_version) != VK_SUCCESS) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "Could not query the Vulkan loader version");
        return false;
    }
    __android_log_print(ANDROID_LOG_INFO, TAG, "Vulkan loader API %u.%u.%u",
                        VK_API_VERSION_MAJOR(loader_version), VK_API_VERSION_MINOR(loader_version),
                        VK_API_VERSION_PATCH(loader_version));
    if (loader_version < VK_API_VERSION_1_3) {
        return false;
    }

    const VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                                   .pApplicationName = "GR2 Android Probe",
                                   .apiVersion = VK_API_VERSION_1_3};
    const VkInstanceCreateInfo info = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                                       .pApplicationInfo = &app};
    const PFN_vkCreateInstance create_instance =
        (PFN_vkCreateInstance)get_proc(NULL, "vkCreateInstance");
    if (!create_instance) {
        return false;
    }
    VkInstance instance;
    const VkResult create = create_instance(&info, NULL, &instance);
    if (create != VK_SUCCESS) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "vkCreateInstance: %d", create);
        return false;
    }

    const PFN_vkEnumeratePhysicalDevices enumerate_gpus =
        (PFN_vkEnumeratePhysicalDevices)get_proc(instance, "vkEnumeratePhysicalDevices");
    const PFN_vkGetPhysicalDeviceProperties2 get_properties =
        (PFN_vkGetPhysicalDeviceProperties2)get_proc(instance, "vkGetPhysicalDeviceProperties2");
    const PFN_vkGetPhysicalDeviceFeatures get_features =
        (PFN_vkGetPhysicalDeviceFeatures)get_proc(instance, "vkGetPhysicalDeviceFeatures");
    const PFN_vkDestroyInstance destroy_instance =
        (PFN_vkDestroyInstance)get_proc(instance, "vkDestroyInstance");

    bool supported = false;
    uint32_t count = 0;
    if (enumerate_gpus && get_properties && get_features &&
        enumerate_gpus(instance, &count, NULL) == VK_SUCCESS && count) {
        VkPhysicalDevice* devices = calloc(count, sizeof(*devices));
        if (devices && enumerate_gpus(instance, &count, devices) == VK_SUCCESS) {
            for (uint32_t i = 0; i < count; ++i) {
                VkPhysicalDeviceDriverProperties driver = {
                    .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
                VkPhysicalDeviceProperties2 gpu = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
                                                   .pNext = &driver};
                get_properties(devices[i], &gpu);
                VkPhysicalDeviceFeatures features;
                get_features(devices[i], &features);
                const uint32_t api = gpu.properties.apiVersion;
                __android_log_print(ANDROID_LOG_INFO, TAG,
                                    "Vulkan GPU: %s, API %u.%u.%u, driver: %s (%d), shaderInt64: %s",
                                    gpu.properties.deviceName, VK_API_VERSION_MAJOR(api),
                                    VK_API_VERSION_MINOR(api), VK_API_VERSION_PATCH(api),
                                    driver.driverName, driver.driverID,
                                    features.shaderInt64 ? "yes" : "no");
#ifdef GR2_PROBE_TURNIP
                supported |= api >= VK_API_VERSION_1_3 &&
                             driver.driverID == VK_DRIVER_ID_MESA_TURNIP && features.shaderInt64;
#else
                supported |= api >= VK_API_VERSION_1_3;
#endif
            }
        }
        free(devices);
    }
    if (destroy_instance) {
        destroy_instance(instance, NULL);
    }
    return supported;
}

__attribute__((visibility("default")))
void ANativeActivity_onCreate(ANativeActivity* activity, void* state, size_t state_size) {
    (void)state;
    (void)state_size;
    static bool ran;
    if (!ran) {
        ran = true;
        const long page_size = sysconf(_SC_PAGESIZE);
        __android_log_print(ANDROID_LOG_INFO, TAG, "Host page size: %ld bytes", page_size);
        const bool cpu_ok = page_size > 0 && guest_round_trip((size_t)page_size);
#ifdef GR2_PROBE_TURNIP
        const bool vk_ok = report_vulkan(gr2_turnip_proc_addr(activity));
        const char* vk_test = "Turnip Vulkan 1.3 with shaderInt64";
#else
        const bool vk_ok = report_vulkan(vkGetInstanceProcAddr);
        const char* vk_test = "Vulkan 1.3";
#endif
        __android_log_print(cpu_ok && vk_ok ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, TAG,
                            "CPU round trip: %s; %s: %s",
                            cpu_ok ? "PASS" : "FAIL", vk_test, vk_ok ? "PASS" : "FAIL");
    }
    ANativeActivity_finish(activity);
}
