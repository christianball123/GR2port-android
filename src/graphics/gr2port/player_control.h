// SPDX-FileCopyrightText: Copyright 2026 GR2port
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstddef>
#ifdef __ANDROID__
#include <string>
#endif

#include "common/types.h"

namespace Xbyak {
class CodeGenerator;
}

// The player's controls. FUN_008f6430 runs them each frame, with the control type of the game's
// Controls option and the gravity style the player has. The keyboard's game functions follow both,
// and the control type seen last is kept for the keyboard prompts of the next start.
namespace Gr2Port::PlayerControl {

/// Observes the player's controls.
bool Install(VAddr module_base, Xbyak::CodeGenerator& c, size_t capacity);

#ifdef __ANDROID__
struct Metrics {
    float health = -1.0f;
    float health_max = -1.0f;
    float gravity = -1.0f;
    float special = -1.0f;
    float special_max = -1.0f;
    int gems = -1;
    bool position_valid = false;
    bool background_position_valid = false;
    std::string area, background;
    float x = 0, y = 0, z = 0;
    float background_x = 0, background_z = 0;
};

Metrics ReadMetrics();
struct Journal {
    std::string data;
    bool live = false;
};

Journal ReadJournal();
void SetCompanionActive(bool active);
#endif

} // namespace Gr2Port::PlayerControl
