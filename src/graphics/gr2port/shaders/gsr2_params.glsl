// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: BSD-3-Clause

layout(push_constant) uniform Params {
    uvec2 renderSize;
    uvec2 displaySize;
    vec2 renderSizeRcp;
    vec2 displaySizeRcp;
    vec2 jitterOffset;
    uint reset;
    uint sameCameraFrmNum;
    float cameraFovAngleHor;
} params;
