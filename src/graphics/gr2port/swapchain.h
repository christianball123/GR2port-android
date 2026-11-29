// SPDX-FileCopyrightText: Copyright 2026 GR2port
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <vector>

#include "graphics/gr2port/device.h"

namespace Gr2Port {

/// The window's swapchain: immediate presentation without VSync where the surface has it, else
/// FIFO. Each image has its own semaphore for the end of the frame drawn into it.
class Swapchain {
public:
    explicit Swapchain(Device& device) : d{device} {}

    /// Creates the swapchain at the window's size, replacing the current one. The device must
    /// be idle.
    bool Create(u32 width, u32 height);

    /// Acquires the next image, signalling acquired; false when the swapchain needs creating.
    bool Acquire(vk::Semaphore acquired, u32& index);

#ifdef __ANDROID__
    void SetFrameGeneration(bool wanted) {
        frame_generation_wanted = wanted;
    }
    bool FrameGenerationReady() const {
        return frame_generation_ready;
    }
    // A zero timeout leaves the semaphore unsignalled when no extra image is ready.
    bool TryAcquire(vk::Semaphore acquired, u32& index, bool& needs_recreate);
#endif

    /// Presents image index after its rendered semaphore; false when the swapchain needs
    /// creating.
    bool Present(u32 index);
    /// If hdr is true, Create makes an HDR10 swapchain where the surface offers one.
    void SetHdr(bool hdr) {
        hdr_wanted = hdr;
    }
    /// The images take HDR10: ST 2084 of BT.2020 light.
    bool Hdr() const {
        return hdr;
    }

    vk::Format Format() const {
        return format;
    }
    vk::Extent2D Extent() const {
        return extent;
    }
    vk::Image Image(u32 index) const {
        return images[index];
    }
    vk::ImageView View(u32 index) const {
        return views[index];
    }
    vk::Semaphore Rendered(u32 index) const {
        return rendered[index];
    }

private:
    void Destroy();
    vk::Result Acquire(vk::Semaphore acquired, u32& index, u64 timeout);

    Device& d;
#ifdef __ANDROID__
    bool surface_lost = false;
    bool frame_generation_wanted = false;
    bool frame_generation_ready = false;
#endif
    vk::SwapchainKHR swapchain;
    vk::Format format = vk::Format::eUndefined;
    bool hdr_wanted = false;
    bool hdr = false;
    vk::Extent2D extent;
    std::vector<vk::Image> images;
    std::vector<vk::ImageView> views;
    std::vector<vk::Semaphore> rendered;
};

} // namespace Gr2Port
