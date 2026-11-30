// SPDX-FileCopyrightText: Copyright 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <chrono>

#include "graphics/gr2port/memory.h"
#include "graphics/gr2port/pipeline.h"
#include "temporal_camera.h"

namespace Gr2Port::Android {

class FrameGeneration {
public:
    static bool SupportsRefreshRate(double rate) { return rate >= 59.4 && rate <= 60.6; }

    // Configure and resize with the device idle.
    bool Configure(const Device& device, Memory& memory, vk::Format format, u32 slots);
    void Resize(vk::Extent2D extent);
    void Reset();
    bool Ready() const { return images[0].image && images[1].image; }
    bool Matches(vk::Extent2D size) const { return Ready() && size == extent; }
    bool Eligible(const Scene::Header& header, const u8* packet);
    void Capture(vk::CommandBuffer cmd, const Image& world);
    void Record(vk::CommandBuffer cmd, u32 slot, const Image& picture, vk::Image target,
                vk::ImageView target_view, vk::Extent2D target_extent, vk::Rect2D area,
                u32 sharpening);

private:
    const Device* d = nullptr;
    Memory* memory = nullptr;
    vk::Format format = vk::Format::eUndefined;
    vk::DescriptorSetLayout layout;
    vk::DescriptorPool pool;
    vk::Sampler linear;
    vk::Sampler nearest;
    Pipeline pipeline;
    std::vector<vk::DescriptorSet> sets;
    std::array<Image, 2> images;
    std::array<bool, 2> written{};
    vk::Extent2D extent;
    u32 current = 0;
    u64 last_frame = 0;
    double last_game_time = 0.0;
    TemporalCamera camera;
    std::chrono::steady_clock::time_point last_time;
};

} // namespace Gr2Port::Android
