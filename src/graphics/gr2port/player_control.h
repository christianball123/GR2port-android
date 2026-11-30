// SPDX-FileCopyrightText: Copyright 2026 GR2port
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstddef>
#ifdef __ANDROID__
#include <string>
#include <vector>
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
    u32 styles = 0;
    bool position_valid = false;
    bool background_position_valid = false;
    std::string area, background;
    float x = 0, y = 0, z = 0;
    float background_x = 0, background_z = 0;
    float world_x = 0, world_z = 0;
};

Metrics ReadMetrics();
struct MapArea {
    std::string name;
    float x, z, xx, xz, zx, zz;
};

struct MapMarker {
    std::string icon, title;
    float x, z;
    u32 key;
};

struct Map {
    std::vector<MapArea> areas;
    std::vector<MapMarker> markers;
};

Map ReadMap();
struct Journal {
    std::string data;
    bool live = false;
};

Journal ReadJournal();
enum class MapAction : u32 {
    None,
    Left,
    Right,
    Up,
    Down,
    ZoomOut,
    ZoomIn,
    Select,
    Back,
    Menu,
    World,
    Center,
    FindObjective,
};

enum class MapDisplay : u32 {
    World = 1,
    Following = 2,
    Menu = 4,
    DistrictReady = 8,
};

void SetCompanionActive(bool active);
void SetCompanionMapRequested(bool requested);
bool CompanionMapOpen();
u32 CompanionMapDisplay();
bool CompanionWaypointRecentlySet();
bool SendCompanionMapAction(MapAction action);
bool DragCompanionMap(float x, float y, bool active);
bool TapCompanionMap(float x, float y, float radius);
u64 RequestMissionWaypoint(std::string mission, bool clear);
int MissionWaypointResult(u64 request);
bool DrawCompanionMapClip(VAddr handle, VAddr context, void PS4_SYSV_ABI (*draw)(u64, u64));
bool IsCompanionMapItem(u32 pool, VAddr item);
void ForgetCompanionMapItems(u32 pool);
bool NativeMapOpen();
#endif

} // namespace Gr2Port::PlayerControl
