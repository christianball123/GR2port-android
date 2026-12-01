// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <vulkan/vulkan.h>

struct SDL_Window;

namespace Gr2Port::Android {

PFN_vkGetInstanceProcAddr CustomVulkanGetProcAddress();
VkResult CreateSurface(SDL_Window* window, VkInstance instance, PFN_vkGetInstanceProcAddr proc,
                       VkSurfaceKHR* surface);

} // namespace Gr2Port::Android
