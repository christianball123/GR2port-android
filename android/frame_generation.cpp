// SPDX-FileCopyrightText: Copyright 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "frame_generation.h"

#include <algorithm>
#include <exception>

#ifdef __ANDROID__
#include <jni.h>
#endif

#include "common/logging/log.h"
#include "graphics/gr2port/imgui_relay.h"
#include "graphics/gr2port/settings.h"
#include "graphics/gr2port/shaders/frame_generation_frag.h"
#include "graphics/gr2port/shaders/fullscreen_vert.h"
#include "graphics/gr2port/ui.h"
#include "graphics/gr2port/vblank.h"
#include "graphics/gr2port/velocity.h"

namespace Gr2Port::Android {
namespace {

constexpr auto SampledImage = vk::DescriptorType::eCombinedImageSampler;
constexpr auto ReadOnly = vk::ImageLayout::eShaderReadOnlyOptimal;
constexpr auto TransferSrc = vk::ImageLayout::eTransferSrcOptimal;
constexpr auto TransferDst = vk::ImageLayout::eTransferDstOptimal;
constexpr auto ColorLayout = vk::ImageLayout::eColorAttachmentOptimal;
constexpr auto Fragment = vk::PipelineStageFlagBits2::eFragmentShader;
constexpr auto Attachment = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
constexpr auto Copy = vk::PipelineStageFlagBits2::eCopy;
constexpr auto Sampled = vk::AccessFlagBits2::eShaderSampledRead;
constexpr auto ColorWrite = vk::AccessFlagBits2::eColorAttachmentWrite;
constexpr auto TransferRead = vk::AccessFlagBits2::eTransferRead;
constexpr auto TransferWrite = vk::AccessFlagBits2::eTransferWrite;
constexpr vk::ImageSubresourceLayers ColorLayers{vk::ImageAspectFlagBits::eColor, 0, 0, 1};

struct Push {
    std::array<float, 2> inverse_size;
    float sharpness;
};

} // namespace

bool FrameGeneration::Configure(const Device& device, Memory& allocator, vk::Format target,
                                u32 slots) {
    Reset();
    d = &device;
    memory = &allocator;
    if (target == format && pipeline.pipeline) {
        return true;
    }
    const auto& dl = d->dispatch;
    if (sets.empty()) {
        d->device.destroyDescriptorPool(pool, nullptr, dl);
        d->device.destroyDescriptorSetLayout(layout, nullptr, dl);
        d->device.destroySampler(linear, nullptr, dl);
        d->device.destroySampler(nearest, nullptr, dl);
        std::array<vk::DescriptorSetLayoutBinding, 4> bindings;
        for (u32 i = 0; i < bindings.size(); ++i) {
            bindings[i] = {i, SampledImage, 1, vk::ShaderStageFlagBits::eFragment};
        }
        layout = CreateSetLayout(*d, bindings);
        const vk::DescriptorPoolSize size{SampledImage, slots * 4};
        pool = d->device.createDescriptorPool(
            {.maxSets = slots, .poolSizeCount = 1, .pPoolSizes = &size}, nullptr, dl).value;
        vk::SamplerCreateInfo sampler{
            .magFilter = vk::Filter::eLinear,
            .minFilter = vk::Filter::eLinear,
            .addressModeU = vk::SamplerAddressMode::eClampToEdge,
            .addressModeV = vk::SamplerAddressMode::eClampToEdge,
            .addressModeW = vk::SamplerAddressMode::eClampToEdge,
        };
        linear = d->device.createSampler(sampler, nullptr, dl).value;
        sampler.magFilter = sampler.minFilter = vk::Filter::eNearest;
        nearest = d->device.createSampler(sampler, nullptr, dl).value;
        if (!layout || !pool || !linear || !nearest) {
            return false;
        }
        const std::vector layouts(slots, layout);
        auto allocated = d->device.allocateDescriptorSets(
            {.descriptorPool = pool, .descriptorSetCount = slots, .pSetLayouts = layouts.data()},
            dl);
        if (allocated.result != vk::Result::eSuccess) {
            return false;
        }
        sets = std::move(allocated.value);
    }
    format = target;
    DestroyPipeline(*d, pipeline);
    const std::array layouts{layout};
    pipeline = CreateGraphicsPipeline(*d, {.vertex = FULLSCREEN_VERT,
                                           .fragment = FRAME_GENERATION_FRAG,
                                           .color = target,
                                           .push_constant_bytes = sizeof(Push),
                                           .set_layouts = layouts});
    return static_cast<bool>(pipeline.pipeline);
}

void FrameGeneration::Resize(vk::Extent2D size) {
    Reset();
    if (!memory || size == extent) {
        return;
    }
    extent = size;
    written = {};
    for (Image& image : images) {
        memory->Destroy(image);
    }
    if (size.width == 0 || size.height == 0) {
        return;
    }
    for (Image& image : images) {
        image = memory->CreateImage(Ui::TargetFormat, size,
                                    vk::ImageUsageFlagBits::eTransferDst |
                                        vk::ImageUsageFlagBits::eSampled,
                                    vk::ImageAspectFlagBits::eColor);
    }
    if (!Ready()) {
        LOG_WARNING(Render_Vulkan, "GR2port: frame generation history allocation failed");
        for (Image& image : images) {
            memory->Destroy(image);
        }
    }
}

void FrameGeneration::Reset() {
    last_frame = 0;
    camera = {};
}

bool FrameGeneration::Eligible(const Scene::Header& header, const u8* packet) {
    const auto now = std::chrono::steady_clock::now();
    camera = ReadTemporalCamera(packet, camera);
    const bool eligible = !camera.cut && last_frame + 1 == header.frame &&
                          header.game_time > last_game_time &&
                          now - last_time < std::chrono::milliseconds{55};
    last_frame = header.frame;
    last_game_time = header.game_time;
    last_time = now;
    return eligible;
}

void FrameGeneration::Capture(vk::CommandBuffer cmd, const Image& world) {
    current ^= 1;
    const vk::Image history = images[current].image;
    ImageBarrier(*d, cmd, world.image, ReadOnly, TransferSrc, Attachment | Fragment,
                 ColorWrite | Sampled, Copy, TransferRead);
    ImageBarrier(*d, cmd, history, written[current] ? ReadOnly : vk::ImageLayout::eUndefined,
                 TransferDst, written[current] ? Fragment | Copy : vk::PipelineStageFlags2{},
                 written[current] ? Sampled | TransferWrite : vk::AccessFlags2{}, Copy, TransferWrite);
    const vk::ImageCopy copy{.srcSubresource = ColorLayers, .dstSubresource = ColorLayers,
                             .extent = {extent.width, extent.height, 1}};
    cmd.copyImage(world.image, TransferSrc, history, TransferDst, copy, d->dispatch);
    ImageBarrier(*d, cmd, history, TransferDst, ReadOnly, Copy, TransferWrite, Fragment, Sampled);
    ImageBarrier(*d, cmd, world.image, TransferSrc, ReadOnly, Copy, TransferRead,
                 Fragment | Attachment, Sampled | ColorWrite |
                     vk::AccessFlagBits2::eColorAttachmentRead);
    written[current] = true;
}

void FrameGeneration::Record(vk::CommandBuffer cmd, u32 slot, const Image& picture,
                             vk::Image target, vk::ImageView target_view, vk::Extent2D target_extent,
                             vk::Rect2D area, u32 sharpening) {
    const auto& dl = d->dispatch;
    constexpr auto Bind = vk::PipelineBindPoint::eGraphics;
    const vk::DescriptorSet set = sets[slot];
    const std::array<vk::DescriptorImageInfo, 4> inputs{{
        {linear, images[1 - current].view, ReadOnly},
        {linear, images[current].view, ReadOnly},
        {linear, picture.view, ReadOnly},
        {nearest, Velocity::MotionView(), vk::ImageLayout::eGeneral},
    }};
    std::array<vk::WriteDescriptorSet, inputs.size()> writes;
    for (u32 i = 0; i < writes.size(); ++i) {
        writes[i] = {.dstSet = set, .dstBinding = i, .descriptorCount = 1,
                     .descriptorType = SampledImage, .pImageInfo = &inputs[i]};
    }
    d->device.updateDescriptorSets(writes, {}, dl);
    ImageBarrier(*d, cmd, target, vk::ImageLayout::eUndefined, ColorLayout, Attachment, {},
                 Attachment, ColorWrite);
    const vk::RenderingAttachmentInfo output{
        .imageView = target_view,
        .imageLayout = ColorLayout,
        .loadOp = vk::AttachmentLoadOp::eClear,
        .storeOp = vk::AttachmentStoreOp::eStore,
        .clearValue = {.color = vk::ClearColorValue{.float32 = std::array<float, 4>{0, 0, 0, 1}}},
    };
    cmd.beginRendering({.renderArea = {{0, 0}, target_extent}, .layerCount = 1,
                        .colorAttachmentCount = 1, .pColorAttachments = &output}, dl);
    const float scale = std::min(static_cast<float>(target_extent.width) / extent.width,
                                 static_cast<float>(target_extent.height) / extent.height);
    const Push push{{1.0f / extent.width, 1.0f / extent.height},
                    (sharpening / 100.0f) * std::clamp(scale - 1.0f, 0.0f, 1.0f)};
    cmd.bindPipeline(Bind, pipeline.pipeline, dl);
    cmd.bindDescriptorSets(Bind, pipeline.layout, 0, set, {}, dl);
    cmd.pushConstants(pipeline.layout, vk::ShaderStageFlagBits::eAllGraphics, 0, sizeof(push),
                      &push, dl);
    cmd.setViewport(0, vk::Viewport{static_cast<float>(area.offset.x),
                                    static_cast<float>(area.offset.y),
                                    static_cast<float>(area.extent.width),
                                    static_cast<float>(area.extent.height), 0.0f, 1.0f}, dl);
    cmd.setScissor(0, area, dl);
    cmd.draw(3, 1, 0, 0, dl);
    ImGuiRelay::Record(cmd, target_extent);
    cmd.endRendering(dl);
    ImageBarrier(*d, cmd, target, ColorLayout, vk::ImageLayout::ePresentSrcKHR,
                 Attachment, ColorWrite, {}, {});
    ImageBarrier(*d, cmd, Velocity::MotionImage(), vk::ImageLayout::eGeneral,
                 vk::ImageLayout::eGeneral, Fragment, Sampled,
                 vk::PipelineStageFlagBits2::eComputeShader,
                 vk::AccessFlagBits2::eShaderStorageWrite);
}

} // namespace Gr2Port::Android

#ifdef __ANDROID__
extern "C" JNIEXPORT jboolean JNICALL
Java_org_gr2port_android_GameActivity_nativeWantsFrameGeneration(JNIEnv*, jclass) {
    try {
        const auto settings = Gr2Port::Settings::Get();
        return settings.graphics.frame_generation && settings.game.frame_rate == 30 &&
               !settings.display.hdr;
    } catch (const std::exception& error) {
        LOG_WARNING(Render_Vulkan, "GR2port: cannot read frame generation setting: {}", error.what());
        return JNI_FALSE;
    }
}

extern "C" JNIEXPORT void JNICALL
Java_org_gr2port_android_GameActivity_nativeSetFrameGenerationRefreshRate(JNIEnv*, jclass,
                                                                       jfloat rate) {
    Gr2Port::Vblank::SetAndroidRefreshRate(rate);
}
#endif
