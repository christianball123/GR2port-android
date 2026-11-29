// SPDX-FileCopyrightText: Copyright 2026 GR2port
// SPDX-License-Identifier: GPL-2.0-or-later

#version 460
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_GOOGLE_include_directive : require

#include "texture_slots.glsl"
layout(set = 0, binding = 0) uniform texture2D textures[];
layout(set = 1, binding = 0) uniform sampler samplers[4];

layout(constant_id = 0) const bool sharp_upscaling = false;

layout(push_constant) uniform Constants {
    uint picture;
    float sharpness;
    vec2 source_size;
    vec2 inverse_source_size;
};

layout(location = 0) in vec2 position;

layout(location = 0) out vec4 color;

void main() {
    vec2 texcoord = 0.5 * position + 0.5;
    if (sharp_upscaling && sharpness > 0.0) {
        // Ease the bilinear weights between texel centers without sampling outside their pair.
        const vec2 phase = fract(texcoord * source_size - 0.5);
        texcoord += phase * (1.0 - phase) * (2.0 * phase - 1.0) *
                    (sharpness * inverse_source_size);
    }
    const vec3 picture_color =
        texture(sampler2D(textures[picture & TextureSlotMask], samplers[1]), texcoord).rgb;
    color = vec4(picture_color, 1.0);
}
