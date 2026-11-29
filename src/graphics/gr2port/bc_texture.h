// SPDX-FileCopyrightText: Copyright 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <array>
#include <cstring>
#include <span>

#include "graphics/amdgpu/tiling.h"
#include "graphics/renderer_vulkan/vk_common.h"
#include "graphics/texture_cache/tile.h"

// bcdec v0.985, iOrange/bcdec@80859ed3b7afb1c527a2a99d70c61457bea72d0c (MIT).
#include "externals/bcdec/bcdec.h"

namespace Gr2Port::BcTexture {

struct Format {
    vk::Format image;
    u32 bytes;
};

inline Format DecodeFormat(vk::Format source) {
    switch (source) {
    case vk::Format::eBc1RgbaUnormBlock:
    case vk::Format::eBc2UnormBlock:
    case vk::Format::eBc3UnormBlock:
    case vk::Format::eBc7UnormBlock:
        return {vk::Format::eR8G8B8A8Unorm, 4};
    case vk::Format::eBc1RgbaSrgbBlock:
    case vk::Format::eBc2SrgbBlock:
    case vk::Format::eBc3SrgbBlock:
    case vk::Format::eBc7SrgbBlock:
        return {vk::Format::eR8G8B8A8Srgb, 4};
    case vk::Format::eBc4UnormBlock:
        return {vk::Format::eR8Unorm, 1};
    case vk::Format::eBc4SnormBlock:
        return {vk::Format::eR8Snorm, 1};
    case vk::Format::eBc5UnormBlock:
        return {vk::Format::eR8G8Unorm, 2};
    case vk::Format::eBc5SnormBlock:
        return {vk::Format::eR8G8Snorm, 2};
    case vk::Format::eBc6HUfloatBlock:
    case vk::Format::eBc6HSfloatBlock:
        return {vk::Format::eR16G16B16A16Sfloat, 8};
    default:
        return {vk::Format::eUndefined, 0};
    }
}

inline u32 Bit(u32 value, u32 index) {
    return (value >> index) & 1;
}

// The same four thin tile modes and one-sample addressing as host_shaders/tiling.comp.
struct BlockAddress {
    u32 bytes;
    u32 bank_swizzle;
    bool linear;
    bool display;
    bool macro;
    u32 bank_width = 0;
    u32 bank_height = 0;
    u32 banks = 0;
    u32 tile_split = 0;
    u32 aspect = 0;

    BlockAddress(AmdGpu::TileMode mode, u32 bits, u32 swizzle, bool micro_mip)
        : bytes{bits / 8}, bank_swizzle{swizzle},
          linear{mode == AmdGpu::TileMode::DisplayLinearAligned},
          display{mode == AmdGpu::TileMode::Display1DThin ||
                  mode == AmdGpu::TileMode::Display2DThin},
          macro{!micro_mip && (mode == AmdGpu::TileMode::Display2DThin ||
                               mode == AmdGpu::TileMode::Thin2DThin)} {
        if (macro) {
            const auto mode_info = AmdGpu::CalculateMacrotileMode(mode, bits, 1);
            bank_width = AmdGpu::GetBankWidth(mode_info);
            bank_height = AmdGpu::GetBankHeight(mode_info);
            banks = AmdGpu::GetNumBanks(mode_info);
            tile_split = AmdGpu::CalculateTileSplit(mode, AmdGpu::GetArrayMode(mode),
                                                    AmdGpu::GetMicroTileMode(mode), bits);
            aspect = AmdGpu::GetMacrotileAspect(mode_info);
        }
    }

    u64 Offset(u32 x, u32 y, u32 layer, u32 pitch, u32 height) const {
        if (linear) {
            return ((u64{layer} * height + y) * pitch + x) * bytes;
        }
        u32 pixel = Bit(x, 0) | (Bit(y, 0) << 1) | (Bit(x, 1) << 2);
        if (display && bytes == 8) {
            pixel |= (Bit(x, 2) << 3) | (Bit(y, 1) << 4);
        } else {
            pixel |= (Bit(y, 1) << 3) | (Bit(x, 2) << 4);
        }
        pixel |= Bit(y, 2) << 5;
        if (!macro) {
            const u64 tile = (u64{layer} * (height / 8) + y / 8) * (pitch / 8) + x / 8;
            return (tile * 64 + pixel) * bytes;
        }

        constexpr u32 pipes = 8;
        const u32 micro_bytes = std::min(64 * bytes, tile_split);
        const u32 split = pixel * bytes / micro_bytes;
        const u32 macro_pitch = 8 * bank_width * pipes * aspect;
        const u32 macro_height = 8 * bank_height * banks / aspect;
        const u32 macro_bytes =
            micro_bytes * (macro_pitch / 8) * (macro_height / 8) / (pipes * banks);
        const u32 macros_per_row = pitch / macro_pitch;
        const u64 slice_bytes = u64{macros_per_row} * (height / macro_height) * macro_bytes;
        const u64 slice_offset = slice_bytes * (split + (64 * bytes / micro_bytes) * layer);
        const u64 macro_offset = (u64{y / macro_height} * macros_per_row + x / macro_pitch) *
                                 macro_bytes;
        const u32 tile = ((y / 8) % bank_height) * bank_width + (x / 8 / pipes) % bank_width;
        const u64 offset = slice_offset + macro_offset + tile * micro_bytes +
                           (pixel * bytes) % micro_bytes;

        // Display2DThin and Thin2DThin both use P8_32x32_16x16.
        const u32 pipe = (Bit(x, 3) ^ Bit(y, 3) ^ Bit(x, 4)) |
                         ((Bit(x, 4) ^ Bit(y, 4)) << 1) |
                         ((Bit(x, 5) ^ Bit(y, 5)) << 2);
        const u32 tx = x / 8 / (bank_width * pipes);
        const u32 ty = y / 8 / bank_height;
        u32 bank = 0;
        switch (banks) {
        case 16:
            bank = (Bit(tx, 0) ^ Bit(ty, 3)) |
                   ((Bit(tx, 1) ^ Bit(ty, 2) ^ Bit(ty, 3)) << 1) |
                   ((Bit(tx, 2) ^ Bit(ty, 1)) << 2) | ((Bit(tx, 3) ^ Bit(ty, 0)) << 3);
            break;
        case 8:
            bank = (Bit(tx, 0) ^ Bit(ty, 2)) |
                   ((Bit(tx, 1) ^ Bit(ty, 1) ^ Bit(ty, 2)) << 1) |
                   ((Bit(tx, 2) ^ Bit(ty, 0)) << 2);
            break;
        case 4:
            bank = (Bit(tx, 0) ^ Bit(ty, 1)) | ((Bit(tx, 1) ^ Bit(ty, 0)) << 1);
            break;
        case 2:
            bank = Bit(tx, 0) ^ Bit(ty, 0);
            break;
        }
        bank ^= bank_swizzle + (banks / 2 - 1) * layer;
        bank ^= (banks / 2 + 1) * split;
        bank &= banks - 1;
        return (offset & 255) | (pipe << 8) | (bank << 11) |
               ((offset & ~u64{255}) * pipes * banks);
    }
};

inline void DecodeBlock(vk::Format format, const void* input, u8* output) {
    switch (format) {
    case vk::Format::eBc1RgbaUnormBlock:
    case vk::Format::eBc1RgbaSrgbBlock:
        bcdec_bc1(input, output, 16);
        break;
    case vk::Format::eBc2UnormBlock:
    case vk::Format::eBc2SrgbBlock:
        bcdec_bc2(input, output, 16);
        break;
    case vk::Format::eBc3UnormBlock:
    case vk::Format::eBc3SrgbBlock:
        bcdec_bc3(input, output, 16);
        break;
    case vk::Format::eBc4UnormBlock:
    case vk::Format::eBc4SnormBlock:
        bcdec_bc4(input, output, 4, format == vk::Format::eBc4SnormBlock);
        break;
    case vk::Format::eBc5UnormBlock:
    case vk::Format::eBc5SnormBlock:
        bcdec_bc5(input, output, 8, format == vk::Format::eBc5SnormBlock);
        break;
    case vk::Format::eBc6HUfloatBlock:
    case vk::Format::eBc6HSfloatBlock: {
        std::array<u16, 48> rgb;
        bcdec_bc6h_half(input, rgb.data(), 12, format == vk::Format::eBc6HSfloatBlock);
        constexpr u16 one = 0x3c00;
        for (u32 i = 0; i < 16; i++) {
            std::memcpy(output + i * 8, rgb.data() + i * 3, 6);
            std::memcpy(output + i * 8 + 6, &one, 2);
        }
        break;
    }
    case vk::Format::eBc7UnormBlock:
    case vk::Format::eBc7SrgbBlock:
        bcdec_bc7(input, output, 16);
        break;
    default:
        break;
    }
}

inline bool DecodeMip(vk::Format format, const BlockAddress& address,
                      const VideoCore::MipInfo& mip, vk::Extent2D extent, u32 layers,
                      u32 source_layers,
                      std::span<const u8> source, std::span<u8> destination) {
    const u32 bytes = DecodeFormat(format).bytes;
    const u32 pitch = (mip.pitch + 3) / 4;
    if (!bytes || !pitch || !address.bytes || source_layers < layers || !source_layers) {
        return false;
    }
    // ComputeImageSize pads the reported BC height to 32 texels even for a linear mip.
    // Its actual layer stride follows the allocation size.
    const u32 height = address.linear ? mip.size / source_layers / pitch / address.bytes
                                      : (mip.height + 3) / 4;
    const u32 blocks_x = (extent.width + 3) / 4;
    const u32 blocks_y = (extent.height + 3) / 4;
    if (blocks_x > pitch || blocks_y > height ||
        destination.size() < u64{extent.width} * extent.height * layers * bytes) {
        return false;
    }
    alignas(8) std::array<u8, 128> block;
    for (u32 layer = 0; layer < layers; layer++) {
        for (u32 y = 0; y < blocks_y; y++) {
            for (u32 x = 0; x < blocks_x; x++) {
                const u64 offset = address.Offset(x, y, layer, pitch, height);
                if (offset + address.bytes > source.size()) {
                    return false;
                }
                DecodeBlock(format, source.data() + offset, block.data());
                const u32 columns = std::min(4u, extent.width - x * 4);
                const u32 rows = std::min(4u, extent.height - y * 4);
                for (u32 row = 0; row < rows; row++) {
                    const u64 output = ((u64{layer} * extent.height + y * 4 + row) *
                                            extent.width + x * 4) * bytes;
                    std::memcpy(destination.data() + output, block.data() + row * 4 * bytes,
                                columns * bytes);
                }
            }
        }
    }
    return true;
}

} // namespace Gr2Port::BcTexture
