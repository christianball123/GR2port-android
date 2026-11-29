// SPDX-FileCopyrightText: Copyright 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#version 460

layout(set = 0, binding = 0) uniform sampler2D previous_world;
layout(set = 0, binding = 1) uniform sampler2D current_world;
layout(set = 0, binding = 2) uniform sampler2D current_picture;
layout(set = 0, binding = 3) uniform sampler2D camera_motion;

layout(push_constant) uniform Constants {
    vec2 inverse_source_size;
    float sharpness;
};

layout(location = 0) in vec2 position;
layout(location = 0) out vec4 color;

float Difference(vec3 a, vec3 b) {
    vec3 delta = abs(a - b);
    return max(delta.r, max(delta.g, delta.b));
}

vec2 Motion(vec2 uv) {
    const vec2 ndc = texture(camera_motion, uv).xy;
    if (any(isnan(ndc)) || any(isinf(ndc))) {
        return vec2(0.0);
    }
    return ndc * vec2(0.5, -0.5);
}

void main() {
    vec2 uv = 0.5 * position + 0.5;
    const vec2 phase = fract(uv / inverse_source_size - 0.5);
    uv += phase * (1.0 - phase) * (2.0 * phase - 1.0) * (sharpness * inverse_source_size);
    const vec3 picture = texture(current_picture, uv).rgb;
    const vec3 world = texture(current_world, uv).rgb;
    // Pixels changed by the HUD keep their current screen positions.
    const float hud = smoothstep(0.002, 0.015, Difference(picture, world));
    const vec2 offset = 0.5 * Motion(uv);
    const vec2 current_uv = uv - offset;
    const vec2 previous_uv = uv + offset;
    if (hud >= 1.0 || any(greaterThan(abs(offset), vec2(0.12))) ||
        any(lessThan(min(current_uv, previous_uv), vec2(0.0))) ||
        any(greaterThan(max(current_uv, previous_uv), vec2(1.0)))) {
        color = vec4(picture, 1.0);
        return;
    }
    const vec3 a = texture(previous_world, previous_uv).rgb;
    const vec3 b = texture(current_world, current_uv).rgb;
    const float confidence = 1.0 - smoothstep(0.035, 0.17, Difference(a, b));
    color = vec4(mix(picture, 0.5 * (a + b), confidence * (1.0 - hud)), 1.0);
}
