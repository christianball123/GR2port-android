// SPDX-FileCopyrightText: Copyright 2026 GR2port
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>

#ifdef __ANDROID__
#include <SDL3/SDL_system.h>
#include <android/native_window_jni.h>
#endif

#include "common/logging/log.h"
#include "graphics/gr2port/device_lost.h"
#include "graphics/gr2port/settings.h"
#include "graphics/gr2port/swapchain.h"
#include "graphics/gr2port/vblank.h"

#ifdef __ANDROID__
#include <vulkan/vulkan_android.h>
#endif

namespace Gr2Port {

namespace {

#ifdef __ANDROID__
bool RecreateAndroidSurface(Device& d) {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env || env->PushLocalFrame(8) != JNI_OK) {
        return false;
    }
    const auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    const auto activity_class = activity ? env->GetObjectClass(activity) : nullptr;
    const auto get_surface = activity_class
                                 ? env->GetStaticMethodID(activity_class, "getNativeSurface",
                                                          "()Landroid/view/Surface;")
                                 : nullptr;
    const auto surface = get_surface ? env->CallStaticObjectMethod(activity_class, get_surface)
                                     : nullptr;
    const auto surface_class = surface ? env->GetObjectClass(surface) : nullptr;
    const auto is_valid = surface_class ? env->GetMethodID(surface_class, "isValid", "()Z")
                                        : nullptr;
    ANativeWindow* native_window = nullptr;
    if (is_valid && env->CallBooleanMethod(surface, is_valid) && !env->ExceptionCheck()) {
        native_window = ANativeWindow_fromSurface(env, surface);
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
    }
    env->PopLocalFrame(nullptr);
    if (!native_window) {
        return false;
    }
    const auto create = reinterpret_cast<PFN_vkCreateAndroidSurfaceKHR>(
        d.dispatch.vkGetInstanceProcAddr(d.instance, "vkCreateAndroidSurfaceKHR"));
    const VkAndroidSurfaceCreateInfoKHR info{
        .sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR,
        .window = native_window,
    };
    VkSurfaceKHR created = VK_NULL_HANDLE;
    const VkResult result = create ? create(d.instance, &info, nullptr, &created)
                                   : VK_ERROR_EXTENSION_NOT_PRESENT;
    ANativeWindow_release(native_window);
    if (result != VK_SUCCESS) {
        return false;
    }
    d.surface = created;
    return true;
}
#endif

vk::SurfaceFormatKHR PickFormat(const std::vector<vk::SurfaceFormatKHR>& formats, bool hdr) {
    if (hdr) {
        for (const vk::SurfaceFormatKHR& f : formats) {
            if ((f.format == vk::Format::eA2B10G10R10UnormPack32 ||
                 f.format == vk::Format::eA2R10G10B10UnormPack32) &&
                f.colorSpace == vk::ColorSpaceKHR::eHdr10St2084EXT) {
                return f;
            }
        }
        LOG_WARNING(Render_Vulkan, "GR2port: the window takes no HDR10, so it shows SDR");
    }
    for (const vk::SurfaceFormatKHR& f : formats) {
        if ((f.format == vk::Format::eB8G8R8A8Unorm || f.format == vk::Format::eR8G8B8A8Unorm) &&
            f.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear) {
            return f;
        }
    }
    return formats.front();
}

// Without VSync frames show at once where the surface allows it. Double and triple buffering
// queue frames for the display (FIFO), the one mode every device has.
vk::PresentModeKHR PickMode(const std::vector<vk::PresentModeKHR>& modes, Settings::VSync vsync) {
    if (vsync == Settings::VSync::Off &&
        std::ranges::find(modes, vk::PresentModeKHR::eImmediate) != modes.end()) {
        return vk::PresentModeKHR::eImmediate;
    }
    return vk::PresentModeKHR::eFifo;
}

} // namespace

bool Swapchain::Create(u32 width, u32 height) {
    const auto& dl = d.dispatch;
#ifdef GR2_MOBILE
    frame_generation_ready = false;
#endif
#ifdef __ANDROID__
    if (surface_lost) {
        if (d.surface) {
            if (d.device.waitIdle(dl) != vk::Result::eSuccess) {
                return false;
            }
            Destroy();
            if (swapchain) {
                d.device.destroySwapchainKHR(swapchain, nullptr, dl);
                swapchain = nullptr;
            }
            d.instance.destroySurfaceKHR(d.surface, nullptr, dl);
            d.surface = nullptr;
            LOG_INFO(Render_Vulkan, "GR2port: Android surface lost; waiting for a new window");
        }
        if (!RecreateAndroidSurface(d)) {
            return false;
        }
        surface_lost = false;
    }
#endif
    const auto [caps_result, caps] = d.gpu.getSurfaceCapabilitiesKHR(d.surface, dl);
    const auto [formats_result, formats] = d.gpu.getSurfaceFormatsKHR(d.surface, dl);
    const auto [modes_result, modes] = d.gpu.getSurfacePresentModesKHR(d.surface, dl);
    if (caps_result != vk::Result::eSuccess || formats_result != vk::Result::eSuccess ||
        modes_result != vk::Result::eSuccess || formats.empty()) {
#ifdef GR2_MOBILE
        surface_lost = true;
#endif
        LOG_ERROR(Render_Vulkan, "GR2port: no surface properties: {}, {}, {}",
                  vk::to_string(caps_result), vk::to_string(formats_result),
                  vk::to_string(modes_result));
        return false;
    }
    extent = caps.currentExtent;
    if (extent.width == UINT32_MAX) {
        extent.width = std::clamp(width, caps.minImageExtent.width, caps.maxImageExtent.width);
        extent.height = std::clamp(height, caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (extent.width == 0 || extent.height == 0) {
        return false;
    }
    const vk::SurfaceFormatKHR surface_format = PickFormat(formats, hdr_wanted);
    // Double and triple buffering keep two and three images where the surface allows that many;
    // without VSync the swapchain takes one more than the surface's least.
    const Settings::VSync vsync = Settings::Get().display.vsync;
    u32 image_count = caps.minImageCount + 1;
    if (vsync == Settings::VSync::DoubleBuffered) {
        image_count = std::max(caps.minImageCount, 2u);
    } else if (vsync == Settings::VSync::TripleBuffered) {
        image_count = std::max(caps.minImageCount, 3u);
    }
    vk::PresentModeKHR present_mode = PickMode(modes, vsync);
#ifdef GR2_MOBILE
    if (frame_generation_wanted && surface_format.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear &&
        (caps.maxImageCount == 0 || caps.maxImageCount > caps.minImageCount)) {
        present_mode = vk::PresentModeKHR::eFifo;
        image_count = caps.minImageCount + 2;
    }
#endif
    if (caps.maxImageCount != 0) {
        image_count = std::min(image_count, caps.maxImageCount);
    }
    auto transform = caps.currentTransform;
#ifdef GR2_MOBILE
    // The renderer draws in the SDL window's orientation. Let Android rotate the surface.
    if (caps.supportedTransforms & vk::SurfaceTransformFlagBitsKHR::eIdentity) {
        transform = vk::SurfaceTransformFlagBitsKHR::eIdentity;
    }
#endif
    const vk::SwapchainKHR old = swapchain;
    const vk::SwapchainCreateInfoKHR info{
        .surface = d.surface,
        .minImageCount = image_count,
        .imageFormat = surface_format.format,
        .imageColorSpace = surface_format.colorSpace,
        .imageExtent = extent,
        .imageArrayLayers = 1,
        .imageUsage = vk::ImageUsageFlagBits::eColorAttachment |
                      vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eTransferSrc,
        .preTransform = transform,
        .compositeAlpha = vk::CompositeAlphaFlagBitsKHR::eOpaque,
        .presentMode = present_mode,
        .clipped = true,
        .oldSwapchain = old,
    };
    const auto [result, created] = d.device.createSwapchainKHR(info, nullptr, dl);
    Destroy();
    if (old) {
        d.device.destroySwapchainKHR(old, nullptr, dl);
    }
    swapchain = nullptr;
    if (result != vk::Result::eSuccess) {
#ifdef GR2_MOBILE
        surface_lost = result == vk::Result::eErrorSurfaceLostKHR ||
                       result == vk::Result::eErrorNativeWindowInUseKHR;
#endif
        LOG_ERROR(Render_Vulkan, "GR2port: no swapchain: {}", vk::to_string(result));
        return false;
    }
    swapchain = created;
    format = surface_format.format;
    hdr = surface_format.colorSpace == vk::ColorSpaceKHR::eHdr10St2084EXT;
    if (hdr && d.hdr_metadata) {
        const Settings::Display display = Settings::Get().display;
        const vk::HdrMetadataEXT metadata{
            .displayPrimaryRed = {0.708f, 0.292f},
            .displayPrimaryGreen = {0.170f, 0.797f},
            .displayPrimaryBlue = {0.131f, 0.046f},
            .whitePoint = {0.3127f, 0.3290f},
            .maxLuminance = static_cast<float>(display.hdr_peak_nits),
            .maxContentLightLevel = static_cast<float>(display.hdr_peak_nits),
            .maxFrameAverageLightLevel = static_cast<float>(display.hdr_paper_white_nits),
        };
        d.device.setHdrMetadataEXT(swapchain, metadata, dl);
    }
    images = d.device.getSwapchainImagesKHR(swapchain, dl).value;
#ifdef GR2_MOBILE
    frame_generation_ready = frame_generation_wanted && !hdr &&
                             surface_format.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear &&
                             present_mode == vk::PresentModeKHR::eFifo &&
                             images.size() > caps.minImageCount;
#endif
    for (const vk::Image image : images) {
        const vk::ImageViewCreateInfo view_info{
            .image = image,
            .viewType = vk::ImageViewType::e2D,
            .format = format,
            .subresourceRange = {vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1},
        };
        views.push_back(d.device.createImageView(view_info, nullptr, dl).value);
        rendered.push_back(d.device.createSemaphore({}, nullptr, dl).value);
    }
    LOG_INFO(Render_Vulkan, "GR2port: swapchain {}x{}, {} images, {}, {}", extent.width,
             extent.height, images.size(), vk::to_string(info.presentMode), hdr ? "HDR10" : "SDR");
    Vblank::SetSynced(info.presentMode != vk::PresentModeKHR::eImmediate);
    return true;
}

void Swapchain::Destroy() {
    const auto& dl = d.dispatch;
    for (const vk::ImageView view : views) {
        d.device.destroyImageView(view, nullptr, dl);
    }
    for (const vk::Semaphore semaphore : rendered) {
        d.device.destroySemaphore(semaphore, nullptr, dl);
    }
    views.clear();
    rendered.clear();
    images.clear();
}

bool Swapchain::Acquire(vk::Semaphore acquired, u32& index) {
    const vk::Result result = Acquire(acquired, index, UINT64_MAX);
    return result == vk::Result::eSuccess || result == vk::Result::eSuboptimalKHR;
}

#ifdef GR2_MOBILE
bool Swapchain::TryAcquire(vk::Semaphore acquired, u32& index, bool& needs_recreate) {
    const vk::Result result = Acquire(acquired, index, 0);
    if (result == vk::Result::eSuccess || result == vk::Result::eSuboptimalKHR) {
        return true;
    }
    if (result != vk::Result::eNotReady && result != vk::Result::eTimeout) {
        needs_recreate = true;
    }
    return false;
}
#endif

vk::Result Swapchain::Acquire(vk::Semaphore acquired, u32& index, u64 timeout) {
    if (!swapchain) {
        return vk::Result::eErrorOutOfDateKHR;
    }
    const auto [result, image] =
        d.device.acquireNextImageKHR(swapchain, timeout, acquired, nullptr, d.dispatch);
    DeviceLost::Check(d, result, "the swapchain's next image");
#ifdef GR2_MOBILE
    if (result == vk::Result::eErrorSurfaceLostKHR) {
        surface_lost = true;
    }
#endif
    if (result == vk::Result::eSuccess || result == vk::Result::eSuboptimalKHR) {
        index = image;
    }
    return result;
}

bool Swapchain::Present(u32 index) {
    const vk::PresentInfoKHR info{
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &rendered[index],
        .swapchainCount = 1,
        .pSwapchains = &swapchain,
        .pImageIndices = &index,
    };
    const vk::Result result = d.queue.presentKHR(info, d.dispatch);
    DeviceLost::Check(d, result, "the present");
#ifdef GR2_MOBILE
    if (result == vk::Result::eErrorSurfaceLostKHR) {
        surface_lost = true;
    }
    // The compositor can report a suboptimal presentation while handling rotation.
    if (result == vk::Result::eSuboptimalKHR) {
        return true;
    }
#endif
    return result == vk::Result::eSuccess;
}

} // namespace Gr2Port
