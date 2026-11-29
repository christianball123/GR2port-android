// SPDX-FileCopyrightText: Copyright 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>

#include "common/logging/log.h"
#include "core/game_check/game_patches.h"
#include "graphics/gr2port/memory.h"
#include "graphics/gr2port/pipeline.h"
#include "graphics/gr2port/settings.h"
#include "graphics/gr2port/shaders/gsr2_convert_comp.h"
#include "graphics/gr2port/shaders/gsr2_upscale_comp.h"
#include "graphics/gr2port/upscaler.h"
#include "temporal_camera.h"

namespace Gr2Port::Upscaler {
namespace {

using Clock = std::chrono::steady_clock;
constexpr auto Compute = vk::PipelineStageFlagBits2::eComputeShader;
constexpr auto Sampled = vk::AccessFlagBits2::eShaderSampledRead;
constexpr auto Written = vk::AccessFlagBits2::eShaderStorageWrite;
constexpr auto General = vk::ImageLayout::eGeneral;
constexpr auto SampledImage = vk::DescriptorType::eCombinedImageSampler;
constexpr auto StorageImage = vk::DescriptorType::eStorageImage;
constexpr auto Stage = vk::ShaderStageFlagBits::eCompute;
constexpr auto FloatFormat = vk::Format::eR16G16B16A16Sfloat;

struct Push {
    std::array<u32, 2> render;
    std::array<u32, 2> output;
    std::array<float, 2> render_inverse;
    std::array<float, 2> output_inverse;
    Offset jitter;
    u32 reset;
    u32 stationary;
    float horizontal_fov;
};
static_assert(sizeof(Push) == 52);

const Device* g_device = nullptr;
Memory* g_memory = nullptr;
std::atomic<bool> g_active = false;
bool g_adaptive = false;
bool g_fixed_480p = false;
thread_local bool g_lower_resolution = false;
vk::Extent2D g_render;
vk::Extent2D g_output;
Pipeline g_convert;
Pipeline g_resolve;
vk::Sampler g_nearest;
vk::Sampler g_linear;
vk::DescriptorSetLayout g_layout;
vk::DescriptorPool g_pool;
std::array<vk::DescriptorSet, 3> g_sets;
vk::DescriptorImageInfo g_depth;
vk::DescriptorImageInfo g_velocity;
Image g_motion;
Image g_color;
Image g_picture;
std::array<Image, 2> g_history;
bool g_initialized = false;
bool g_reset = true;
bool g_drawn = false;
u32 g_next_history = 0;
u32 g_phase = 0;
u64 g_frame = 0;
u64 g_last_drawn = 0;
Offset g_jitter;
Android::TemporalCamera g_camera;
Clock::time_point g_last_time;

void DestroyImages() {
    for (Image* image : {&g_motion, &g_color, &g_picture, &g_history[0], &g_history[1]}) {
        g_memory->Destroy(*image);
    }
}

bool CreatePipelines(const Device& d) {
    std::array<vk::DescriptorSetLayoutBinding, 5> bindings;
    for (u32 i = 0; i < bindings.size(); ++i) {
        bindings[i] = {i, i < 3 ? SampledImage : StorageImage, 1, Stage};
    }
    g_layout = CreateSetLayout(d, bindings);
    if (!g_layout) {
        return false;
    }
    const std::array layouts{g_layout, g_layout, g_layout};
    const std::array sizes{vk::DescriptorPoolSize{SampledImage, 9},
                           vk::DescriptorPoolSize{StorageImage, 6}};
    const auto pool = d.device.createDescriptorPool(
        {.maxSets = 3, .poolSizeCount = sizes.size(), .pPoolSizes = sizes.data()}, nullptr,
        d.dispatch);
    g_pool = pool.value;
    if (pool.result != vk::Result::eSuccess) {
        return false;
    }
    const auto sets = d.device.allocateDescriptorSets(
        {.descriptorPool = g_pool, .descriptorSetCount = layouts.size(),
         .pSetLayouts = layouts.data()}, d.dispatch);
    if (sets.result != vk::Result::eSuccess) {
        return false;
    }
    std::ranges::copy(sets.value, g_sets.begin());
    vk::SamplerCreateInfo sampler{
        .addressModeU = vk::SamplerAddressMode::eClampToEdge,
        .addressModeV = vk::SamplerAddressMode::eClampToEdge,
        .addressModeW = vk::SamplerAddressMode::eClampToEdge,
    };
    g_nearest = d.device.createSampler(sampler, nullptr, d.dispatch).value;
    sampler.magFilter = sampler.minFilter = vk::Filter::eLinear;
    g_linear = d.device.createSampler(sampler, nullptr, d.dispatch).value;
    const std::array layout{g_layout};
    g_convert = CreateComputePipeline(d, GSR2_CONVERT_COMP, sizeof(Push), layout);
    g_resolve = CreateComputePipeline(d, GSR2_UPSCALE_COMP, sizeof(Push), layout);
    return g_nearest && g_linear && g_convert.pipeline && g_resolve.pipeline;
}

void WriteSet(vk::DescriptorSet set, const std::array<vk::DescriptorImageInfo, 5>& images) {
    std::array<vk::WriteDescriptorSet, 5> writes;
    for (u32 i = 0; i < writes.size(); ++i) {
        writes[i] = {.dstSet = set, .dstBinding = i, .descriptorCount = 1,
                     .descriptorType = i < 3 ? SampledImage : StorageImage,
                     .pImageInfo = &images[i]};
    }
    g_device->device.updateDescriptorSets(writes, {}, g_device->dispatch);
}

void Dispatch(vk::CommandBuffer cmd, const Pipeline& pipeline, vk::DescriptorSet set,
              const Push& push, vk::Extent2D extent) {
    const auto& dl = g_device->dispatch;
    constexpr auto Bind = vk::PipelineBindPoint::eCompute;
    cmd.bindPipeline(Bind, pipeline.pipeline, dl);
    cmd.bindDescriptorSets(Bind, pipeline.layout, 0, set, {}, dl);
    cmd.pushConstants(pipeline.layout, Stage, 0, sizeof(push), &push, dl);
    cmd.dispatch((extent.width + 7) / 8, (extent.height + 7) / 8, 1, dl);
}

float Halton(u32 index, u32 base) {
    float value = 0.0f;
    float scale = 1.0f;
    while (index != 0) {
        scale /= static_cast<float>(base);
        value += static_cast<float>(index % base) * scale;
        index /= base;
    }
    return value;
}

} // namespace

void ExtendInstance(std::vector<const char*>&, u32, const vk::detail::DispatchLoaderDynamic&) {}

void ExtendDevice(vk::Instance, vk::PhysicalDevice, const vk::detail::DispatchLoaderDynamic&,
                  vk::DeviceCreateInfo&, vk::PhysicalDeviceFeatures2&,
                  vk::PhysicalDeviceVulkan11Features&, vk::PhysicalDeviceVulkan12Features&,
                  vk::PhysicalDeviceVulkan13Features&) {}

void OnDeviceCreated(Device&) {}

bool Start(const Device& device, Memory& memory, vk::Extent2D picture) {
    const Settings::Values settings = Settings::Get();
    g_adaptive = GamePatches::IsAdaptiveRenderSize(settings.game.render_size);
    g_fixed_480p = settings.game.render_size == GamePatches::Fixed480p;
    if (settings.graphics.upscaler != Settings::Upscaler::Gsr2) {
        return true;
    }
    g_device = &device;
    g_memory = &memory;
    constexpr auto Required = vk::FormatFeatureFlagBits::eStorageImage |
                              vk::FormatFeatureFlagBits::eSampledImage;
    const auto features = [&](vk::Format format) {
        return device.gpu.getFormatProperties(format, device.dispatch).optimalTilingFeatures;
    };
    if ((features(FloatFormat) & (Required | vk::FormatFeatureFlagBits::eSampledImageFilterLinear)) !=
            (Required | vk::FormatFeatureFlagBits::eSampledImageFilterLinear) ||
        (features(vk::Format::eR32Uint) & Required) != Required || !CreatePipelines(device)) {
        LOG_WARNING(Render_Vulkan, "GR2port: Snapdragon GSR 2 could not start");
        Stop();
        return true;
    }
    g_active.store(true, std::memory_order_release);
    return Resize(RenderExtent(picture), picture);
}

void Stop() {
    g_active.store(false, std::memory_order_release);
    if (!g_device) {
        return;
    }
    const Device& d = *g_device;
    d.device.destroyDescriptorPool(g_pool, nullptr, d.dispatch);
    DestroyImages();
    DestroyPipeline(d, g_resolve);
    DestroyPipeline(d, g_convert);
    d.device.destroyDescriptorSetLayout(g_layout, nullptr, d.dispatch);
    d.device.destroySampler(g_linear, nullptr, d.dispatch);
    d.device.destroySampler(g_nearest, nullptr, d.dispatch);
    g_device = nullptr;
    g_memory = nullptr;
    g_pool = nullptr;
    g_layout = nullptr;
    g_linear = nullptr;
    g_nearest = nullptr;
    g_render = vk::Extent2D{};
    g_output = vk::Extent2D{};
}

bool Active() {
    return g_active.load(std::memory_order_acquire);
}

vk::Extent2D RenderExtent(vk::Extent2D output) {
    const bool active = Active();
    const auto scale = [](u32 pixels) {
        return std::clamp(2u * ((pixels + 1u) / 3u), std::min(pixels, 2u), pixels);
    };
    if (g_lower_resolution || (active && g_fixed_480p)) {
        return {scale(output.width), scale(output.height)};
    }
    if (!active || g_adaptive || output.height <= 544) {
        return output;
    }
    const u32 height = std::max(544u, 2u * ((output.height + 2u) / 4u));
    const u32 width = 2u * ((output.width * height + output.height) / (2u * output.height));
    return {std::clamp(width, std::min(output.width, 2u), output.width), height};
}

void SetLowerResolution(bool lower) {
    g_lower_resolution = lower;
}

float LodBias() {
    return 0.0f;
}

bool Resize(vk::Extent2D render, vk::Extent2D output) {
    if (!Active() || (g_render == render && g_output == output)) {
        return true;
    }
    constexpr auto Usage = vk::ImageUsageFlagBits::eStorage | vk::ImageUsageFlagBits::eSampled;
    const auto make = [&](vk::Extent2D size, vk::Format format) {
        return g_memory->CreateImage(format, size, Usage, vk::ImageAspectFlagBits::eColor);
    };
    g_memory->Destroy(g_motion);
    g_memory->Destroy(g_color);
    g_motion = make(render, FloatFormat);
    g_color = make(render, vk::Format::eR32Uint);
    if (output != g_output) {
        for (Image* image : {&g_picture, &g_history[0], &g_history[1]}) {
            g_memory->Destroy(*image);
            *image = make(output, FloatFormat);
        }
    }
    if (!g_motion.image || !g_color.image || !g_picture.image || !g_history[0].image ||
        !g_history[1].image) {
        LOG_WARNING(Render_Vulkan, "GR2port: Snapdragon GSR 2 image allocation failed");
        Stop();
        return true;
    }
    g_render = render;
    g_output = output;
    g_initialized = false;
    g_reset = true;
    g_next_history = 0;
    for (u32 next = 0; next < g_history.size(); ++next) {
        WriteSet(g_sets[1 + next], {{{g_linear, g_history[1 - next].view, General},
                                     {g_nearest, g_motion.view, General},
                                     {g_nearest, g_color.view, General},
                                     {{}, g_picture.view, General},
                                     {{}, g_history[next].view, General}}});
    }
    return true;
}

void SetInputs(vk::Image, vk::ImageView depth, vk::Image, vk::ImageView velocity) {
    g_depth = vk::DescriptorImageInfo{
        g_nearest, depth, vk::ImageLayout::eDepthStencilReadOnlyOptimal};
    g_velocity = vk::DescriptorImageInfo{g_nearest, velocity, General};
}

void SetColor(vk::Image, vk::ImageView color, vk::Format) {
    if (Active()) {
        WriteSet(g_sets[0], {{{g_nearest, color, vk::ImageLayout::eShaderReadOnlyOptimal},
                             g_depth, g_velocity, {{}, g_motion.view, General},
                             {{}, g_color.view, General}}});
    }
}

void SetFrame(u64 frame, u32) {
    g_frame = frame;
    g_drawn = false;
    g_jitter = {};
}

void BeginFrame(const u8* packet) {
    if (!Active()) {
        return;
    }
    const auto now = Clock::now();
    g_camera = Android::ReadTemporalCamera(packet, g_camera);
    g_reset = g_reset || g_camera.cut || g_frame != g_last_drawn + 1 ||
              now - g_last_time > std::chrono::milliseconds{100};
    g_last_time = now;
    g_last_drawn = g_frame;
    g_drawn = true;
    g_phase = g_reset ? 0 : (g_phase + 1) % 32;
    g_jitter = g_reset ? Offset{} : Offset{Halton(g_phase, 2) - 0.5f, Halton(g_phase, 3) - 0.5f};
}

Offset Jitter() {
    return g_jitter;
}

vk::Viewport SceneViewport(vk::Extent2D extent, bool jittered) {
    const Offset jitter = jittered ? g_jitter : Offset{};
    return {
        .x = jitter.x,
        .y = static_cast<float>(extent.height) + jitter.y,
        .width = static_cast<float>(extent.width),
        .height = -static_cast<float>(extent.height),
        .minDepth = 0.0f,
        .maxDepth = 1.0f,
    };
}

bool Record(vk::CommandBuffer cmd, vk::Image, vk::ImageView) {
    const Device& d = *g_device;
    const auto writable = [&](const Image& image) {
        ImageBarrier(d, cmd, image.image, g_initialized ? General : vk::ImageLayout::eUndefined,
                     General, g_initialized ? Compute : vk::PipelineStageFlags2{},
                     g_initialized ? Sampled | Written : vk::AccessFlags2{}, Compute, Written);
    };
    const auto readable = [&](const Image& image) {
        ImageBarrier(d, cmd, image.image, General, General, Compute, Written, Compute, Sampled);
    };
    if (!g_initialized) {
        ImageBarrier(d, cmd, g_history[1].image, vk::ImageLayout::eUndefined, General, {}, {},
                     Compute, Sampled);
    }
    for (const Image* image : {&g_motion, &g_color, &g_picture, &g_history[g_next_history]}) {
        writable(*image);
    }
    const Push push{
        {g_render.width, g_render.height}, {g_output.width, g_output.height},
        {1.0f / g_render.width, 1.0f / g_render.height},
        {1.0f / g_output.width, 1.0f / g_output.height},
        g_jitter, g_reset || !g_drawn, g_camera.stationary, g_camera.horizontal_fov,
    };
    Dispatch(cmd, g_convert, g_sets[0], push, g_render);
    readable(g_motion);
    readable(g_color);
    Dispatch(cmd, g_resolve, g_sets[1 + g_next_history], push, g_output);
    readable(g_picture);
    readable(g_history[g_next_history]);
    g_initialized = true;
    g_reset = !g_drawn;
    g_next_history ^= 1;
    return false;
}

bool SetSharpened(bool) {
    return false;
}

vk::ImageView OutputView() {
    return g_picture.view;
}

} // namespace Gr2Port::Upscaler
