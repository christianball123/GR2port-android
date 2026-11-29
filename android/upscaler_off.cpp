// SPDX-FileCopyrightText: Copyright 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>

#include "graphics/gr2port/upscaler.h"

namespace Gr2Port::Upscaler {

namespace {
thread_local bool g_lower_resolution = false;
}

void ExtendInstance(std::vector<const char*>&, u32, const vk::detail::DispatchLoaderDynamic&) {}

void ExtendDevice(vk::Instance, vk::PhysicalDevice, const vk::detail::DispatchLoaderDynamic&,
                  vk::DeviceCreateInfo&, vk::PhysicalDeviceFeatures2&,
                  vk::PhysicalDeviceVulkan11Features&, vk::PhysicalDeviceVulkan12Features&,
                  vk::PhysicalDeviceVulkan13Features&) {}

void OnDeviceCreated(Device&) {}

bool Start(const Device&, Memory&, vk::Extent2D) {
    return true;
}

void Stop() {}

bool Active() {
    return false;
}

vk::Extent2D RenderExtent(vk::Extent2D output) {
    const auto scale = [](u32 pixels) {
        return std::clamp(2u * ((pixels * 17u + 22u) / 45u), std::min(pixels, 2u), pixels);
    };
    return g_lower_resolution ? vk::Extent2D{scale(output.width), scale(output.height)} : output;
}

void SetLowerResolution(bool lower) {
    g_lower_resolution = lower;
}

float LodBias() {
    return 0.0f;
}

bool Resize(vk::Extent2D, vk::Extent2D) {
    return true;
}

void SetInputs(vk::Image, vk::ImageView, vk::Image, vk::ImageView) {}

void SetColor(vk::Image, vk::ImageView, vk::Format) {}

void SetFrame(u64, u32) {}

void BeginFrame(const u8*) {}

Offset Jitter() {
    return {};
}

vk::Viewport SceneViewport(vk::Extent2D extent, bool) {
    return {
        .x = 0.0f,
        .y = static_cast<float>(extent.height),
        .width = static_cast<float>(extent.width),
        .height = -static_cast<float>(extent.height),
        .minDepth = 0.0f,
        .maxDepth = 1.0f,
    };
}

bool Record(vk::CommandBuffer, vk::Image, vk::ImageView) {
    return false;
}

bool SetSharpened(bool) {
    return false;
}

vk::ImageView OutputView() {
    return {};
}

} // namespace Gr2Port::Upscaler
