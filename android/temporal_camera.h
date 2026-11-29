// SPDX-FileCopyrightText: Copyright 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cmath>
#include <cstring>

#include "graphics/gr2port/scene.h"

namespace Gr2Port::Android {

struct TemporalCamera {
    float horizontal_fov = 1.0f;
    float vertical_fov = 1.0f;
    bool valid = false;
    bool stationary = false;
    bool cut = true;
};

inline TemporalCamera ReadTemporalCamera(const u8* packet, TemporalCamera previous) {
    const u8* light = packet + Scene::LightOffset;
    float m[16];
    float iv[4];
    std::memcpy(m, light + offsetof(Scene::Light, view_to_previous), sizeof(m));
    std::memcpy(iv, light + offsetof(Scene::Light, inverse_projection), sizeof(iv));
    if (!(iv[0] > 0.0f && iv[1] > 0.0f && std::isfinite(iv[0]) && std::isfinite(iv[1])) ||
        !std::ranges::all_of(m, [](float value) { return std::isfinite(value); })) {
        return {};
    }
    const float horizontal_fov = 2.0f * std::atan(iv[0]);
    const float vertical_fov = 2.0f * std::atan(iv[1]);
    const float translation = std::hypot(m[12] * iv[0], m[13] * iv[1], m[15]);
    const float sine = 0.5f * std::hypot(m[9] * iv[1] + m[7], -m[3] - m[8] * iv[0],
                                         m[4] * iv[0] - m[1] * iv[1]);
    const float cosine = 0.5f * (m[0] * iv[0] + m[5] * iv[1] - m[11] - 1.0f);
    const float angle = std::atan2(sine, cosine);
    const float fov_change = std::hypot(horizontal_fov - previous.horizontal_fov,
                                        vertical_fov - previous.vertical_fov);
    return {horizontal_fov, vertical_fov, true,
            previous.valid && translation < 0.001f && angle < 0.001f && fov_change < 0.001f,
            !previous.valid || translation > 30.0f || angle > 0.7854f || fov_change > 0.35f};
}

} // namespace Gr2Port::Android
