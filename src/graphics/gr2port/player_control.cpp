// SPDX-FileCopyrightText: Copyright 2026 GR2port
// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#ifdef __ANDROID__
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>
#include <nlohmann/json.hpp>
#include "core/memory.h"
#endif

#include "common/logging/log.h"
#include "input/game_functions.h"

#include "graphics/gr2port/hooks.h"
#include "graphics/gr2port/menu_kit.h"
#include "graphics/gr2port/player_control.h"
#include "graphics/gr2port/settings.h"

namespace Gr2Port::PlayerControl {

namespace {

// void FUN_008f6430(controls, ...): the player's controls, once a frame.
constexpr Hooks::Entry Controls{0x8f6430, 6, Hooks::FramePrologue};

// The Controls option's control type, an int, 0 to 4 for Type A to Type E.
constexpr VAddr ControlType = 0x1f2cab8;

// Active gravity style: 0 Normal, 1 Lunar, 2 Jupiter. The pending request at 0x5548
// resets to 3 after the game applies a style change.
constexpr u64 StyleOffset = 0x5540;

std::atomic<VAddr> g_base{0};
std::atomic<u32> g_kept_type{0};

#ifdef __ANDROID__
using Clock = std::chrono::steady_clock;
std::mutex metrics_mutex;
Metrics metrics;
Map scene_map;
Clock::time_point sampled_at;
Clock::time_point journal_sampled_at;
Clock::time_point map_sampled_at;
std::string journal;
std::atomic<bool> companion_active{false};
std::atomic<bool> companion_map_requested{false};
std::atomic<Clock::duration::rep> companion_map_seen{0};
std::atomic<u32> companion_map_display{0};
std::atomic<Clock::duration::rep> companion_waypoint_set_at{0};
std::atomic<MapAction> companion_map_action{MapAction::None};
std::atomic<bool> companion_map_can_drag{false};
VAddr companion_map_page = 0;
bool companion_default_zoom_pending = false;
VAddr companion_map_manager = 0;
VAddr companion_map_hud = 0;
VAddr companion_map_area = 0;
VAddr companion_pending_area = 0;
using MarkerRevision = std::array<u64, 2>;
MarkerRevision companion_marker_revision{};
MarkerRevision companion_pending_markers{};
u64 live_marker_revision = 0;
std::vector<u32> live_marker_keys;
Clock::time_point companion_area_since;
Clock::time_point companion_markers_since;
Clock::time_point companion_press_until;
Clock::time_point companion_follow_after;
MapAction companion_held_action = MapAction::None;
Clock::time_point companion_find_objective_until;

struct MapDrag {
    float x = 0;
    float y = 0;
    bool touching = false;
};
std::mutex companion_drag_mutex;
MapDrag companion_drag;
using MapPoint = std::array<float, 2>;
struct MapTap {
    MapPoint position;
    float radius;
};
std::optional<MapTap> companion_tap;
struct MissionWaypointRequest {
    u64 id;
    std::string mission;
    bool clear;
    Clock::time_point expires;
};
std::mutex mission_waypoint_mutex;
std::optional<MissionWaypointRequest> mission_waypoint_request;
u64 last_mission_waypoint_request = 0;
int mission_waypoint_result = 0;
struct DistrictView {
    std::optional<MapPoint> pan;
    float zoom;
    Clock::time_point follow_after;
};
std::optional<DistrictView> companion_restore_view;
thread_local bool suppress_map_open_sound = false;

constexpr size_t QuickMenuRows = 5;
constexpr size_t QuickMenuObjectiveRow = 2;
thread_local VAddr companion_reticle;
thread_local std::array<VAddr, QuickMenuRows> companion_quick_clips{};

constexpr VAddr CreatePausePage = 0x12f64d0;
constexpr VAddr RefreshMapMarker = 0x12a9b20;
constexpr VAddr UpdateNavigationMarker = 0x12c0c80;
constexpr VAddr UpdateMapPage = 0x12b30a0;
constexpr VAddr DrawMapPage = 0x12bc6e0;
constexpr VAddr DestroyMapPage = 0x12b3070;
constexpr Hooks::Entry OpenPauseMenu{0x12f6070, 6, Hooks::FramePrologue};
constexpr Hooks::Entry PlayMenuSound{0x14e0ea0, 6, Hooks::FramePrologue};
constexpr u32 MapOpenSound = 0x1608774c;
constexpr VAddr ItemPool = 0x1f21bac;
constexpr VAddr ItemPools = 0x1f21bf0;
constexpr VAddr ItemPoolTaken = 0x1f21c08;
constexpr u64 MenuState = 0x110;
constexpr u32 MenuClosed = 1;
constexpr u64 MapPageState = 0x10c;
constexpr u64 MapPageFlags = 0x108;
constexpr u32 MapPageWorld = 4;
constexpr u32 MapPagePanning = 0x80;
constexpr u32 DistrictMapActive = 3;
constexpr u32 WorldMapActive = 6;
constexpr u32 MapPageClosed = 8;
constexpr u64 MapPageReticle = 0x20;
constexpr u64 MapPageMarkerMenu = 0x50;
constexpr u64 MapMarkerMenuFlags = 0x9c;
constexpr u64 MapPageQuickMenu = 0x90;
constexpr u64 MapQuickMenuState = 0x34;
constexpr u64 QuickMenuEntries = 8;
constexpr u64 QuickMenuRowSize = 0x10;
constexpr float QuickMenuScale = 1.8f;
constexpr float QuickMenuAnchor = -.55f;
constexpr u64 TextCanvasMatrix = 0x90;
constexpr u64 MapPageOrigin = 0xb0;
constexpr u64 DistrictPanLimits = 0xb8;
constexpr u64 DistrictPan = 0xc0;
constexpr u64 WorldPanLimits = 0xd8;
constexpr u64 WorldPan = 0xe0;
constexpr u64 DistrictScale = 0xf4;
constexpr u64 MapPageZoom = 0x100;
constexpr u64 MapPagePlayerMarker = 0x78;
constexpr u64 MapPageMarkersBegin = 0x60;
constexpr u64 MapPageMarkersEnd = 0x68;
constexpr u64 MapPageMissionList = 0x88;
constexpr u64 MissionListNavigationId = 0x20;
constexpr u64 HudMarkerCount = 0x30;
constexpr u64 HudMarkerKeyMethod = 0x138;
constexpr u64 HudNavigationNameMethod = 0x158;
constexpr u64 HudSetNavigationMethod = 0x160;
constexpr u32 EmptyMarkerKey = 0x811c9dc5;
constexpr VAddr HudManager = 0x1eed9e0;
constexpr u64 HudNavigationTarget = 0x278;
constexpr u64 SceneObjectKey = 0x98;
constexpr u64 MapMarkerProjectedPosition = 0x30;
constexpr u64 MapMarkerPosition = 0x50;
constexpr u64 MapMarkerReady = 0x78;
constexpr size_t MapPoolCount = 3;
std::array<std::atomic<u64>, MapPoolCount> companion_map_items{};

using MapPageRoutine = void PS4_SYSV_ABI (*)(VAddr);
using PausePageFactory = VAddr PS4_SYSV_ABI (*)(VAddr, s32);
using MenuSoundRoutine = void PS4_SYSV_ABI (*)(float, u32, u64);
MenuSoundRoutine play_menu_sound = nullptr;
constexpr auto MapBrowseTime = std::chrono::seconds(5);
constexpr float DistrictNormalZoom = 1.4f;
constexpr float DistrictDefaultZoom = 3.90625f;
constexpr float DistrictMaxZoom = 6.4f;
constexpr float MapViewportUnits = 20.0f;

bool ReadGuestBytes(VAddr address, void* result, size_t size) {
    auto* memory = Core::Memory::Instance();
    if (!address || !memory || !memory->IsValidMapping(address)) return false;
    void* end = nullptr;
    u32 protection = 0;
    if (memory->QueryProtection(address, nullptr, &end, &protection) != 0 ||
        !(protection & static_cast<u32>(Core::MemoryProt::CpuRead)) ||
        reinterpret_cast<VAddr>(end) - address < size) return false;
    std::memcpy(result, reinterpret_cast<const void*>(address), size);
    return true;
}

template <typename T>
bool ReadGuest(VAddr address, T& result) {
    return ReadGuestBytes(address, &result, sizeof(T));
}

template <typename T>
bool ReadGlobal(VAddr address, T& result) {
    return ReadGuest(g_base + address - Hooks::CodeBase, result);
}

constexpr VAddr AreaManager = 0x1ec3868;
constexpr VAddr HudMap = 0x1eedf78;
constexpr VAddr PlayerActor = 0x1f30190;

void DestroyCompanionMap() {
    companion_map_seen.store(0, std::memory_order_relaxed);
    companion_map_display.store(0, std::memory_order_relaxed);
    companion_map_action.store(MapAction::None, std::memory_order_relaxed);
    companion_map_can_drag.store(false, std::memory_order_relaxed);
    companion_held_action = MapAction::None;
    companion_find_objective_until = {};
    if (const VAddr page = std::exchange(companion_map_page, 0)) {
        MenuKit::Call<MapPageRoutine>(DestroyMapPage)(page);
    }
    companion_map_manager = 0;
    companion_map_hud = 0;
    companion_map_area = 0;
    companion_pending_area = 0;
    companion_marker_revision = {};
    companion_pending_markers = {};
    companion_restore_view.reset();
    companion_follow_after = {};
    std::lock_guard lock(companion_drag_mutex);
    companion_drag = {};
    companion_tap.reset();
}

void PS4_SYSV_ABI OnOpenPauseMenu(u32, const Hooks::Registers*, u64) {
    if (companion_map_page) DestroyCompanionMap();
}

void PS4_SYSV_ABI PlayCompanionMapSound(float volume, u32 sound, u64 options) {
    if (!suppress_map_open_sound || sound != MapOpenSound) {
        Core::Recompiled::Call(play_menu_sound, volume, sound, options);
    }
}

struct MapInput {
    u32 held = 0;
    std::array<float, 2> stick{};
    std::array<float, 2> triggers{};
};

bool MapMenuOpen(VAddr page) {
    using namespace MenuKit;
    const VAddr quick = Read<VAddr>(page + MapPageQuickMenu);
    const VAddr marker = Read<VAddr>(page + MapPageMarkerMenu);
    return (quick && Read<u32>(quick + MapQuickMenuState) > 1) ||
           (marker && (Read<u32>(marker + MapMarkerMenuFlags) & 1));
}

bool SelectQuickMenuRow(VAddr quick, size_t selected) {
    using namespace MenuKit;
    const VAddr entries = Read<VAddr>(quick + QuickMenuEntries);
    if (!entries || selected >= QuickMenuRows ||
        !Read<u8>(entries + selected * QuickMenuRowSize + 0xd)) return false;
    for (size_t i = 0; i < QuickMenuRows; ++i) {
        Write<u8>(entries + i * QuickMenuRowSize + 0xc, i == selected);
    }
    return true;
}

bool SetMapWaypoint(VAddr hud, u32 key) {
    using namespace MenuKit;
    using SetNavigationRoutine = bool PS4_SYSV_ABI (*)(VAddr, u32);
    const auto set_navigation = Read<SetNavigationRoutine>(Read<VAddr>(hud) + HudSetNavigationMethod);
    const bool changed = Core::Recompiled::Call(set_navigation, hud, key);
    // The game's setter returns false for an empty target, including a successful clear.
    if (!changed && key != EmptyMarkerKey) return false;
    if (companion_map_page) {
        const VAddr missions = Read<VAddr>(companion_map_page + MapPageMissionList);
        if (missions && Read<u32>(missions + MissionListNavigationId) != key) {
            Write(missions + MissionListNavigationId, key);
            Call<MapPageRoutine>(UpdateNavigationMarker)(companion_map_page);
        }
    }
    return true;
}

MapAction HandleMapTap(VAddr page, VAddr hud) {
    using namespace MenuKit;
    std::optional<MapTap> tap;
    {
        std::lock_guard lock(companion_drag_mutex);
        tap = std::exchange(companion_tap, {});
    }
    if (!tap) return MapAction::None;

    const VAddr quick = Read<VAddr>(page + MapPageQuickMenu);
    if (quick && Read<u32>(quick + MapQuickMenuState) == 2) {
        // Undo the scale applied to the v1.11 Quick Menu before testing its rows.
        const float x = QuickMenuAnchor / 2 +
                        (tap->position[0] - QuickMenuAnchor / 2) / QuickMenuScale;
        const float y = tap->position[1] / QuickMenuScale;
        if (x < -.30f || x > -.045f || y < -.073f || y >= .073f) return MapAction::None;
        const size_t selected = static_cast<size_t>((y + .073f) / .0292f);
        return SelectQuickMenuRow(quick, selected) ? MapAction::Select : MapAction::None;
    }

    if (Read<u32>(page + MapPageState) != DistrictMapActive || MapMenuOpen(page)) {
        return MapAction::None;
    }
    const float scale = Read<float>(page + DistrictScale) * Read<float>(page + MapPageZoom) /
                        MapViewportUnits;
    const VAddr begin = Read<VAddr>(page + MapPageMarkersBegin);
    const VAddr end = Read<VAddr>(page + MapPageMarkersEnd);
    if (!begin || end < begin || end - begin > 512 * sizeof(VAddr)) return MapAction::None;
    VAddr nearest = 0;
    float best = tap->radius * tap->radius;
    for (VAddr entry = begin; entry < end; entry += sizeof(VAddr)) {
        const VAddr marker = Read<VAddr>(entry);
        if (!marker || !Read<u8>(marker + 0x77) || Read<u8>(marker + 0x7a) ||
            Read<u8>(marker + 0x7b) ||
            Read<u8>(marker + 0x74) || Read<u8>(marker + 0x75)) continue;
        const auto position = Read<MapPoint>(marker + MapMarkerProjectedPosition);
        const float dx = position[0] * scale - tap->position[0];
        const float dot_y = -position[1] * scale;
        const float dy = std::min(std::abs(dot_y - tap->position[1]),
                                  std::abs(dot_y - .018f - tap->position[1]));
        const float distance = dx * dx + dy * dy;
        if (distance < best) {
            best = distance;
            nearest = marker;
        }
    }
    if (!nearest) return MapAction::None;

    using MarkerKeyRoutine = u32 PS4_SYSV_ABI (*)(VAddr, u32, u32);
    const auto key_for_marker = Read<MarkerKeyRoutine>(Read<VAddr>(hud) + HudMarkerKeyMethod);
    const u32 key = Core::Recompiled::Call(key_for_marker, hud, Read<u32>(nearest + 4),
                                           Read<u32>(nearest + 8));
    if (key != EmptyMarkerKey && SetMapWaypoint(hud, key)) {
        companion_waypoint_set_at.store(Clock::now().time_since_epoch().count(),
                                         std::memory_order_relaxed);
    }
    return MapAction::None;
}

MapInput CompanionMapInput(MapAction action) {
    switch (action) {
    case MapAction::Left: return {.held = 0x2000000, .stick = {-1, 0}};
    case MapAction::Right: return {.held = 0x4000000, .stick = {1, 0}};
    case MapAction::Up: return {.held = 0x800000, .stick = {0, 1}};
    case MapAction::Down: return {.held = 0x1000000, .stick = {0, -1}};
    case MapAction::ZoomOut: return {.held = 0x10, .triggers = {1, 0}};
    case MapAction::ZoomIn: return {.held = 0x20, .triggers = {0, 1}};
    case MapAction::Select: return {.held = MenuKit::ButtonBit(MenuKit::DecideButton)};
    case MapAction::Back: return {.held = MenuKit::ButtonBit(MenuKit::CancelButton)};
    case MapAction::Menu: return {.held = 0x8};
    case MapAction::World: return {.held = 0x1};
    case MapAction::Center:
    case MapAction::FindObjective:
    case MapAction::None: return {};
    }
    return {};
}

MapAction FindMapObjective(VAddr page, MapAction action, Clock::time_point now) {
    using namespace MenuKit;
    if (action == MapAction::FindObjective) {
        if (Read<u32>(page + MapPageState) != DistrictMapActive || MapMenuOpen(page)) {
            return MapAction::None;
        }
        companion_find_objective_until = now + std::chrono::seconds(2);
        return MapAction::Menu;
    }
    if (action != MapAction::None || now >= companion_find_objective_until) {
        companion_find_objective_until = {};
        return action;
    }
    const VAddr quick = Read<VAddr>(page + MapPageQuickMenu);
    if (!quick || Read<u32>(quick + MapQuickMenuState) != 2) return MapAction::None;
    companion_find_objective_until = {};
    return SelectQuickMenuRow(quick, QuickMenuObjectiveRow) ? MapAction::Select : MapAction::Back;
}

void UpdateCompanionMapInput(VAddr input, MapAction tapped_action, Clock::time_point now) {
    using namespace MenuKit;
    const MapAction previous = companion_held_action;
    if (previous == MapAction::None) {
        companion_held_action = tapped_action != MapAction::None ? tapped_action :
            companion_map_action.exchange(MapAction::None, std::memory_order_relaxed);
        const VAddr page = companion_map_page;
        companion_held_action = FindMapObjective(page, companion_held_action, now);
        if (companion_held_action == MapAction::Center) {
            companion_follow_after = {};
            companion_held_action = (Read<u32>(companion_map_page + MapPageFlags) & MapPageWorld)
                                        ? MapAction::Back : MapAction::None;
        } else if (companion_held_action >= MapAction::Left && companion_held_action <= MapAction::Down) {
            companion_follow_after = now + MapBrowseTime;
        } else if (Read<u32>(page + MapPageState) == DistrictMapActive &&
                   !MapMenuOpen(page)) {
            const float zoom = Read<float>(page + MapPageZoom);
            if (companion_held_action == MapAction::ZoomIn && zoom >= DistrictNormalZoom - .001f) {
                Write(page + MapPageZoom, std::min(DistrictMaxZoom, zoom * 1.25f));
                companion_held_action = MapAction::None;
            } else if (companion_held_action == MapAction::ZoomOut && zoom > DistrictNormalZoom) {
                Write(page + MapPageZoom, std::max(DistrictNormalZoom, zoom / 1.25f));
                companion_held_action = MapAction::None;
            }
        }
        companion_press_until = now + std::chrono::milliseconds(140);
    } else if (now >= companion_press_until) {
        companion_held_action = MapAction::None;
    }
    const MapInput control = CompanionMapInput(companion_held_action);
    const u32 old_buttons = CompanionMapInput(previous).held;
    const u32 pressed = control.held & ~old_buttons;
    Write(input + InputPressed, pressed);
    Write(input + InputHeld, control.held);
    Write(input + 0x10, old_buttons & ~control.held);
    Write(input + InputRepeated, pressed);
    Write(input + 0x98, control.triggers);
    const auto [x, y] = control.stick;
    Write(input + 0xe4, std::array{std::max(y, 0.0f), std::max(-y, 0.0f),
                                  std::max(-x, 0.0f), std::max(x, 0.0f)});
    Write(input + 0xf8, std::array{x, y, 0.0f, 0.0f});
    Write<u8>(input + InputEnabled, 1);
}

void UpdateCompanionMapView(VAddr page, VAddr controls, Clock::time_point now) {
    using namespace MenuKit;
    const VAddr marker = Read<VAddr>(page + MapPagePlayerMarker);
    const VAddr actor = Read<VAddr>(Game(PlayerActor));
    if (marker && actor && Read<u16>(actor + 0x80) == 5 &&
        Read<VAddr>(actor + 0x588) == controls && Read<u8>(marker + MapMarkerReady)) {
        Call<MapPageRoutine>(RefreshMapMarker)(marker);
    }

    const u32 state = Read<u32>(page + MapPageState);
    const u32 flags = Read<u32>(page + MapPageFlags);
    const bool world = flags & MapPageWorld;
    const bool menu_open = MapMenuOpen(page);
    const bool can_drag = !menu_open && state == (world ? WorldMapActive : DistrictMapActive);
    companion_map_can_drag.store(can_drag, std::memory_order_relaxed);
    MapDrag drag;
    {
        std::lock_guard lock(companion_drag_mutex);
        drag = std::exchange(companion_drag, {.touching = can_drag && companion_drag.touching});
    }
    if (menu_open) companion_follow_after = now + MapBrowseTime;
    if (!can_drag) return;
    if (!world && companion_restore_view) {
        const auto view = std::exchange(companion_restore_view, {});
        if (view->pan) Write(page + DistrictPan, *view->pan);
        Write(page + MapPageZoom, view->zoom);
        companion_follow_after = view->follow_after;
    } else if (!world && std::exchange(companion_default_zoom_pending, false)) {
        Write(page + MapPageZoom, DistrictDefaultZoom);
    }
    const bool panning = drag.x != 0 || drag.y != 0;
    if (drag.touching || panning) companion_follow_after = now + MapBrowseTime;
    if (!world && marker && Read<u8>(marker + MapMarkerReady) && now >= companion_follow_after) {
        const auto position = Read<MapPoint>(marker + MapMarkerPosition);
        const auto origin = Read<MapPoint>(page + MapPageOrigin);
        Write(page + DistrictPan, MapPoint{-origin[0] - position[0], -origin[1] - position[1]});
    }
    if (!panning) return;

    const float zoom = Read<float>(page + MapPageZoom);
    const float scale = zoom * (world ? 9.0f : Read<float>(page + DistrictScale));
    if (!std::isfinite(scale) || scale <= 0) return;
    // The game projects 20 map units across its 16:9 viewport at unit scale.
    const float units = MapViewportUnits / scale;
    const VAddr pan = page + (world ? WorldPan : DistrictPan);
    const auto offset = Read<MapPoint>(pan);
    const auto limits = Read<MapPoint>(page + (world ? WorldPanLimits : DistrictPanLimits));
    Write(pan, MapPoint{std::clamp(offset[0] + drag.x * units, -limits[0], limits[0]),
                        std::clamp(offset[1] - drag.y * units, -limits[1], limits[1])});
    Write(page + MapPageFlags, flags | MapPagePanning);
}

void DrawCompanionMap(VAddr page) {
    using namespace MenuKit;
    companion_reticle = Read<VAddr>(page + MapPageReticle);
    const VAddr quick = Read<VAddr>(page + MapPageQuickMenu);
    const VAddr entries = quick && Read<u8>(quick + 0x38) ?
                              Read<VAddr>(quick + QuickMenuEntries) : 0;
    if (entries) {
        for (size_t i = 0; i < QuickMenuRows; ++i) {
            companion_quick_clips[i] = Read<VAddr>(entries + i * QuickMenuRowSize);
        }
    }
    Call<MapPageRoutine>(DrawMapPage)(page);
    companion_reticle = 0;
    companion_quick_clips = {};
}

void UpdateCompanionMap(VAddr controls) {
    using namespace MenuKit;
    const bool wanted = companion_active.load(std::memory_order_relaxed) &&
                        companion_map_requested.load(std::memory_order_relaxed);
    if (!wanted && !companion_map_page) return;

    const VAddr menu = Read<VAddr>(Game(PauseMenu));
    const VAddr hud = Read<VAddr>(Game(HudMap));
    const VAddr manager = Read<VAddr>(Game(AreaManager));
    if (!wanted || !menu || !hud || !manager || Read<u32>(menu + MenuState) != MenuClosed ||
        (companion_map_page && (manager != companion_map_manager || hud != companion_map_hud))) {
        DestroyCompanionMap();
        return;
    }
    const auto now = Clock::now();
    const VAddr area = Read<u8>(manager + 0x348) ? 0 : Read<VAddr>(manager + 0x330);
    const MarkerRevision marker_revision{Read<u64>(hud + HudMarkerCount), live_marker_revision};
    // Flight can briefly clear or change the current area while the district is still loaded.
    const VAddr pending = area != companion_map_area ? area : 0;
    if (pending != companion_pending_area) {
        companion_pending_area = pending;
        companion_area_since = now;
    }
    if (marker_revision != companion_pending_markers) {
        companion_pending_markers = marker_revision;
        companion_markers_since = now;
    }
    // Scripts can register or reveal icons after the player and district are already active.
    const bool area_changed = pending && now - companion_area_since >= std::chrono::milliseconds(500);
    const bool markers_changed = area && !pending && marker_revision != companion_marker_revision &&
                                 now - companion_markers_since >= std::chrono::milliseconds(500);
    if ((area_changed || markers_changed) && companion_map_page && !companion_default_zoom_pending &&
        !companion_restore_view &&
        Read<u32>(companion_map_page + MapPageState) == DistrictMapActive &&
        !MapMenuOpen(companion_map_page)) {
        DistrictView view{.zoom = Read<float>(companion_map_page + MapPageZoom)};
        if (!area_changed) {
            view.pan = Read<MapPoint>(companion_map_page + DistrictPan);
            view.follow_after = companion_follow_after;
        }
        DestroyCompanionMap();
        companion_restore_view = view;
    }
    const VAddr input = Read<VAddr>(menu + PauseMenuInput);
    const u32 pool = Read<u32>(Game(ItemPool));
    if (!input || pool >= MapPoolCount) return;

    if (!companion_map_page) {
        if (!area) return;
        const auto refresh = Read<MapPageRoutine>(Read<VAddr>(hud));
        Core::Recompiled::Call(refresh, hud);
        companion_map_page = Call<PausePageFactory>(CreatePausePage)(menu, 1);
        companion_default_zoom_pending = !companion_restore_view.has_value();
        companion_map_manager = manager;
        companion_map_hud = hud;
        companion_map_area = area;
        companion_marker_revision = marker_revision;
        if (!companion_map_page) return;
    }

    // The page uses the pause menu's input object. Restore it before returning to gameplay.
    const auto input_data = Read<std::array<u8, 0x18d>>(input);
    const MapAction tap = companion_held_action == MapAction::None ?
                              HandleMapTap(companion_map_page, hud) : MapAction::None;
    UpdateCompanionMapInput(input, tap, now);
    UpdateCompanionMapView(companion_map_page, controls, now);
    suppress_map_open_sound = companion_restore_view.has_value();
    Call<MapPageRoutine>(UpdateMapPage)(companion_map_page);
    suppress_map_open_sound = false;
    const u32 state = Read<u32>(companion_map_page + MapPageState);
    if (state == MapPageClosed || companion_restore_view) {
        // Keep the last companion frame until the replacement page is ready to draw.
        Write(input, input_data);
        if (state == MapPageClosed) DestroyCompanionMap();
        return;
    }
    const VAddr taken = Game(ItemPoolTaken) + u64{pool} * sizeof(u32);
    const u32 first = Read<u32>(taken);
    DrawCompanionMap(companion_map_page);
    companion_map_items[pool].store(u64{first} << 32 | Read<u32>(taken),
                                    std::memory_order_release);
    Write(input, input_data);
    const bool world = Read<u32>(companion_map_page + MapPageFlags) & MapPageWorld;
    const bool menu_open = MapMenuOpen(companion_map_page);
    const bool district_ready = !world && !menu_open && state == DistrictMapActive;
    const VAddr player = Read<VAddr>(companion_map_page + MapPagePlayerMarker);
    const bool following = district_ready && player && Read<u8>(player + MapMarkerReady) &&
                           now >= companion_follow_after;
    companion_map_display.store(
        (world ? std::to_underlying(MapDisplay::World) : 0) |
        (following ? std::to_underlying(MapDisplay::Following) : 0) |
        (menu_open ? std::to_underlying(MapDisplay::Menu) : 0) |
        (district_ready ? std::to_underlying(MapDisplay::DistrictReady) : 0),
        std::memory_order_relaxed);
    companion_map_seen.store(now.time_since_epoch().count(), std::memory_order_relaxed);
}

bool ValidPosition(float x, float z) {
    return std::isfinite(x) && std::isfinite(z) && std::abs(x) < 10000000 &&
           std::abs(z) < 10000000;
}

std::string ReadAreaName(VAddr node) {
    VAddr data = 0;
    if (!node || !ReadGuest(node + 0x90, data) || !data) return {};
    std::string name;
    for (size_t i = 0; i < 128; ++i) {
        char ch = 0;
        if (!ReadGuest(data + i, ch)) return {};
        if (!ch) return name;
        if (ch < 32 || ch > 126) return {};
        name += ch;
    }
    return {};
}

bool AreaPosition(VAddr area, const std::array<float, 4>& position, float& local_x,
                  float& local_y, float& local_z) {
    std::array<float, 4> rotation{}, translation{};
    if (!ReadGuest(area + 0x2b0, rotation) || !ReadGuest(area + 0x2c0, translation)) return false;
    float norm = 0;
    for (float component : rotation) norm += component * component;
    if (!std::isfinite(norm) || std::abs(norm - 1.0f) > 0.02f) return false;
    const float inverse_length = 1.0f / std::sqrt(norm);
    const float qx = -rotation[0] * inverse_length, qy = -rotation[1] * inverse_length;
    const float qz = -rotation[2] * inverse_length, qw = rotation[3] * inverse_length;
    const float x = position[0] - translation[0], y = position[1] - translation[1];
    const float z = position[2] - translation[2];
    const float tx = 2 * (qy * z - qz * y);
    const float ty = 2 * (qz * x - qx * z);
    const float tz = 2 * (qx * y - qy * x);
    local_x = x + qw * tx + qy * tz - qz * ty;
    local_y = y + qw * ty + qz * tx - qx * tz;
    local_z = z + qw * tz + qx * ty - qy * tx;
    return std::isfinite(local_x) && std::isfinite(local_y) && std::isfinite(local_z) &&
           std::abs(local_x) < 10000000 && std::abs(local_y) < 10000000 &&
           std::abs(local_z) < 10000000;
}

// GameDatabase tables use FNV-1a keys in an unsigned red-black tree. Values are tagged.
u32 DatabaseKey(std::string_view name) {
    u32 hash = 0x811c9dc5;
    for (unsigned char byte : name) hash = (hash ^ byte) * 0x1000193;
    return hash;
}

bool HasTag(VAddr value, u32 tag) {
    u32 flags = 0;
    return ReadGuest(value, flags) && (flags & 7) == tag;
}

VAddr FindKeyNode(VAddr head, u32 key) {
    VAddr node = 0;
    if (!ReadGuest(head + 8, node)) return 0;
    for (int depth = 0; node && node != head && depth < 64; ++depth) {
        u8 sentinel = 0;
        u32 candidate = 0;
        if (!ReadGuest(node + 0x19, sentinel) || sentinel ||
            !ReadGuest(node + 0x20, candidate)) return 0;
        if (candidate == key) return node;
        if (!ReadGuest(node + (key < candidate ? 0 : 0x10), node)) return 0;
    }
    return 0;
}

VAddr DatabaseValue(VAddr table, std::string_view name) {
    VAddr storage = 0, head = 0, value = 0;
    if (!HasTag(table, 0) || !ReadGuest(table + 0x28, storage) || !storage ||
        !ReadGuest(storage + 8, head) || !head) return 0;
    const VAddr node = FindKeyNode(head, DatabaseKey(name));
    return node && ReadGuest(node + 0x28, value) ? value : 0;
}

struct DatabaseNode {
    VAddr left, parent, right;
    u8 color, sentinel;
    u8 padding[6];
    u32 key, alignment;
    VAddr value;
};
static_assert(offsetof(DatabaseNode, value) == 0x28);

template <typename Visitor>
bool VisitTree(VAddr head, Visitor visitor, size_t limit) {
    VAddr root = 0;
    if (!head || !ReadGuest(head + 8, root)) return false;
    std::vector<VAddr> pending{root};
    size_t visited = 0;
    while (!pending.empty()) {
        const VAddr address = pending.back();
        pending.pop_back();
        if (address == head) continue;
        DatabaseNode node{};
        if (++visited > limit || !ReadGuest(address, node) || node.sentinel) return false;
        if (!visitor(address, node)) return false;
        pending.push_back(node.left);
        pending.push_back(node.right);
    }
    return true;
}

template <typename Visitor>
bool VisitDatabase(VAddr table, Visitor visitor, size_t limit) {
    VAddr storage = 0, head = 0;
    if (!HasTag(table, 0) || !ReadGuest(table + 0x28, storage) ||
        !ReadGuest(storage + 8, head)) return false;
    return VisitTree(head, [&](VAddr, const DatabaseNode& node) {
        return visitor(node.key, node.value);
    }, limit);
}

std::string MarkerKey(VAddr address) {
    std::array<char, 64> text{};
    if (!ReadGuest(address, text)) return {};
    std::string_view key(text.begin(), std::ranges::find(text, '\0'));
    if (key.size() == text.size() || key.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyz0123456789_") != std::string_view::npos) return {};
    return std::string(key);
}

bool IsMissionId(std::string_view id) {
    const size_t prefix = id.starts_with("eps") ? 3 : 2;
    return id.size() == prefix + 2 &&
           (id.starts_with("ep") || id.starts_with("sm") || id.starts_with("cm") ||
            id.starts_with("dm")) &&
           id.substr(prefix).find_first_not_of("0123456789") == std::string_view::npos;
}

std::string_view MarkerMission(std::string_view title) {
    constexpr std::string_view prefix = "ui_map_msinfo_main_";
    if (!title.starts_with(prefix)) return {};
    title.remove_prefix(prefix.size());
    return IsMissionId(title) ? title : std::string_view{};
}

std::string RegisteredMission(VAddr node) {
    const std::string title = MarkerKey(node + 0xdc);
    if (auto mission = MarkerMission(title); !mission.empty()) return std::string(mission);
    return std::string(MarkerMission(MarkerKey(node + 0x11c)));
}

std::string SelectedMission(VAddr hud, VAddr hud_state) {
    VAddr target = 0, head = 0;
    u32 key = 0;
    if (!ReadGuest(hud_state + HudNavigationTarget, target) || !target ||
        !ReadGuest(target + SceneObjectKey, key) || !ReadGuest(hud + 0x28, head) || !head) return {};
    const VAddr node = FindKeyNode(head, key);
    return node ? RegisteredMission(node) : std::string{};
}

VAddr ReadHudState() {
    VAddr manager = 0, state = 0;
    return ReadGlobal(HudManager, manager) && ReadGuest(manager + 8, state) ? state : 0;
}

std::optional<MapArea> SampleMapArea(VAddr node, std::string name) {
    std::array<float, 4> rotation{}, translation{};
    if (!ReadGuest(node + 0x2b0, rotation) || !ReadGuest(node + 0x2c0, translation) ||
        !ValidPosition(translation[0], translation[2])) return {};
    const auto [x, y, z, w] = rotation;
    const float norm = x * x + y * y + z * z + w * w;
    if (!std::isfinite(norm) || std::abs(norm - 1.0f) > .02f) return {};
    const float xx = 1 - 2 * (y * y + z * z) / norm;
    const float xz = 2 * (x * z + y * w) / norm;
    const float zx = 2 * (x * z - y * w) / norm;
    const float zz = 1 - 2 * (x * x + y * y) / norm;
    if (std::abs(xx * zz - xz * zx) < .2f) return {};
    return MapArea{std::move(name), translation[0], translation[2], xx, xz, zx, zz};
}

Map SampleMap(const Metrics& player) {
    Map result;
    VAddr manager = 0, current = 0, background = 0;
    u8 unavailable = 1;
    u16 area_type = 0;
    if (!player.position_valid || !ReadGlobal(AreaManager, manager) || !manager ||
        !ReadGuest(manager + 0x348, unavailable) || unavailable ||
        !ReadGuest(manager + 0x330, current) || !ReadGuest(current + 0x80, area_type)) return result;
    ReadGuest(manager + 0x338, background);
    const auto add_area = [&](VAddr object, std::string name) {
        if (!name.empty() && std::ranges::find(result.areas, name, &MapArea::name) == result.areas.end()) {
            if (auto area = SampleMapArea(object, std::move(name))) {
                result.areas.push_back(std::move(*area));
            }
        }
    };
    add_area(current, player.area);
    if (background != current) add_area(background, player.background);
    const size_t primary_areas = result.areas.size();
    const auto map_region = [](std::string_view name) {
        return name.substr(0, name.find('_'));
    };
    const auto is_map_area = [&](std::string_view name) {
        const auto region = map_region(name);
        constexpr std::array<std::string_view, 10> regions{
            "bu", "go", "up", "po", "lo", "mi", "cc", "ed", "dt", "id"};
        return name.find('_') != std::string_view::npos &&
               (region == map_region(player.area) || region == map_region(player.background) ||
                std::ranges::find(regions, region) != regions.end());
    };

    VAddr map = 0, head = 0;
    std::unordered_map<u32, VAddr> marker_nodes;
    bool marker_registry_read = false;
    if (ReadGlobal(HudMap, map) && map && ReadGuest(map + 0x28, head)) {
        // MapMarker registration stores the scene object name and its icon and title keys here.
        marker_registry_read = VisitTree(head, [&](VAddr address, const DatabaseNode& node) {
            marker_nodes.emplace(node.key, address);
            return true;
        }, 512);
        if (!marker_registry_read) marker_nodes.clear();
    }
    std::vector<u32> active_marker_keys;

    // Follow the same child and sibling links as Area.getActiveAreas and the game's map update.
    struct Children { VAddr next, end; };
    std::vector<Children> pending;
    VAddr child = 0;
    if (ReadGuest(manager + 0x1c0, child)) pending.push_back({child, manager + 0x1c8});
    for (size_t visited = 0; !pending.empty() && visited < 8192; ++visited) {
        auto& siblings = pending.back();
        VAddr object = 0;
        if (!siblings.next || siblings.next == siblings.end ||
            !ReadGuest(siblings.next + 0x20, object) || !object) {
            pending.pop_back();
            continue;
        }
        if (!ReadGuest(object + 0x198, siblings.next)) siblings.next = siblings.end;

        u16 type = 0;
        u8 active = 0;
        if (ReadGuest(object + 0x80, type) && type == area_type &&
            ReadGuest(object + 0x59c, active) && active) {
            auto name = ReadAreaName(object);
            if (is_map_area(name)) add_area(object, std::move(name));
        }
        u32 name_hash = 0;
        if (!marker_nodes.empty() && ReadGuest(object + 0x98, name_hash)) {
            auto marker = marker_nodes.find(name_hash);
            if (marker != marker_nodes.end()) {
                // The original map uses this scene flag to decide whether to show the marker.
                u8 flags = 0;
                std::array<float, 4> position{};
                if (ReadGuest(object + 0x74, flags) && (flags & 2) &&
                    ReadGuest(object + 0x2c0, position) && ValidPosition(position[0], position[2])) {
                    active_marker_keys.push_back(name_hash);
                    auto icon = MarkerKey(marker->second + 0x9c);
                    auto title = MarkerKey(marker->second + 0xdc);
                    if (title.empty()) title = MarkerKey(marker->second + 0x11c);
                    if (!icon.empty() || !title.empty()) {
                        result.markers.push_back(
                            {std::move(icon), std::move(title), position[0], position[2], name_hash});
                        marker_nodes.erase(marker);
                    }
                }
            }
        }
        if (pending.size() < 32 && ReadGuest(object + 0x1c0, child) &&
            child && child != object + 0x1c8) {
            pending.push_back({child, object + 0x1c8});
        }
    }
    if (marker_registry_read) {
        std::ranges::sort(active_marker_keys);
        if (active_marker_keys != live_marker_keys) {
            live_marker_keys = std::move(active_marker_keys);
            ++live_marker_revision;
        }
    }
    const auto distance = [&](const auto& item) {
        return std::hypot(item.x - player.world_x, item.z - player.world_z);
    };
    std::ranges::stable_sort(result.areas.begin() + primary_areas, result.areas.end(), {}, distance);
    if (result.areas.size() > 32) result.areas.resize(32);
    std::ranges::stable_sort(result.markers, {}, distance);
    if (result.markers.size() > 64) result.markers.resize(64);
    return result;
}

std::optional<int> DatabaseNumber(VAddr table, std::string_view name) {
    const VAddr value = DatabaseValue(table, name);
    float number = 0;
    if (!HasTag(value, 1) || !ReadGuest(value + 0x24, number) ||
        !std::isfinite(number) || number < 0 || number > 100000000 ||
        std::floor(number) != number) return std::nullopt;
    return static_cast<int>(number);
}

std::optional<std::string> DatabaseString(VAddr table, std::string_view name) {
    const VAddr value = DatabaseValue(table, name);
    u64 size = 0, capacity = 0;
    if (!HasTag(value, 3) || !ReadGuest(value + 0x40, size) ||
        !ReadGuest(value + 0x48, capacity) || size > 128 || size > capacity) return std::nullopt;
    VAddr data = value + 0x30;
    if (capacity >= 16 && !ReadGuest(data, data)) return std::nullopt;
    std::string result;
    for (u64 i = 0; i < size; ++i) {
        char byte = 0;
        if (!ReadGuest(data + i, byte) || byte < 32 || byte > 126) return std::nullopt;
        result += byte;
    }
    return result;
}

int NamedTalismanId(u32 packed) {
    VAddr head = 0, node = 0;
    if (!ReadGlobal(0x1ec3498, head) || !ReadGuest(head + 8, node)) return 0;
    const u32 key = packed & 0x0fffffff;
    for (int depth = 0; node && node != head && depth < 32; ++depth) {
        u8 sentinel = 0;
        u32 candidate = 0;
        if (!ReadGuest(node + 0x19, sentinel) || sentinel ||
            !ReadGuest(node + 0x1c, candidate)) return 0;
        if (candidate == key) {
            int id = 0;
            return ReadGuest(node + 0x20, id) && id >= 16 && id <= 255 ? id : 0;
        }
        if (!ReadGuest(node + (key < candidate ? 0 : 0x10), node)) return 0;
    }
    return 0;
}

const auto& MissionKeys() {
    static const auto keys = [] {
        std::unordered_map<u32, std::string> result;
        for (const char* prefix : {"ep", "eps", "sm", "cm", "dm"}) {
            for (int i = 0; i <= 99; ++i) {
                char name[8];
                std::snprintf(name, sizeof(name), "%s%02d", prefix, i);
                result.emplace(DatabaseKey(name), name);
            }
        }
        return result;
    }();
    return keys;
}

std::vector<std::string> AvailableMissions(VAddr states, VAddr locks, VAddr finished,
                                           int cleared_episodes) {
    std::vector<std::string> available;
    const auto& keys = MissionKeys();
    const bool complete = VisitDatabase(states, [&](u32 key, VAddr value) {
        const auto found = keys.find(key);
        float state = 0;
        // Opening a mission waypoint in the game menu changes its state from 1 to 2.
        if (found == keys.end() || !HasTag(value, 1) || !ReadGuest(value + 0x24, state) ||
            (state != 1.0f && state != 2.0f)) return true;
        const auto& id = found->second;
        const auto done = DatabaseNumber(finished, id);
        if ((done && *done != 0) || (state == 2.0f && !done)) return true;
        if (id.starts_with("ep")) {
            const int episode = (id[id.size() - 2] - '0') * 10 + id.back() - '0';
            if (episode < cleared_episodes) return true;
        }
        const VAddr lock = DatabaseValue(locks, id);
        u8 locked = 0;
        if (HasTag(lock, 4) && ReadGuest(lock + 0x21, locked) && locked == 1) return true;
        available.push_back(id);
        return true;
    }, 256);
    if (!complete) return {};
    std::ranges::sort(available);
    return available;
}

std::string SampleMissionObjective(Core::MemoryManager* memory) {
    // The v1.11 map reads the key stored by HUD:setMainMenuObjectParam and resolves
    // it against the currently loaded text banks, including mission-specific banks.
    constexpr VAddr MenuSystem = 0x1eee178;
    constexpr VAddr TextBanks = 0x1f270a0;
    constexpr VAddr FindTextRecord = 0x15165c0;
    constexpr u64 KeyData = 0x58, KeySize = 0x68, KeyCapacity = 0x70;
    constexpr size_t InlineCapacity = 15;
    constexpr size_t TextHeaderSize = 0x1c;
    std::array<char, 129> key{};
    VAddr banks = 0;
    {
        Core::MemoryManager::GuestCopyScope guest_copy(memory);
        VAddr menu = 0;
        u64 size = 0, capacity = 0;
        if (!ReadGlobal(MenuSystem, menu) || !menu ||
            !ReadGuest(menu + KeySize, size) || !ReadGuest(menu + KeyCapacity, capacity) ||
            size == 0 || size >= key.size() || size > capacity ||
            !ReadGlobal(TextBanks, banks) || !banks) return {};
        VAddr data = menu + KeyData;
        if ((capacity > InlineCapacity && !ReadGuest(data, data)) ||
            !ReadGuestBytes(data, key.data(), size + 1) || key[size] != '\0') return {};
    }
    using FindText = VAddr PS4_SYSV_ABI (*)(VAddr, const char*);
    const VAddr record = MenuKit::Call<FindText>(FindTextRecord)(banks, key.data());
    Core::MemoryManager::GuestCopyScope guest_copy(memory);
    u16 size = 0;
    if (!record || !ReadGuest(record + sizeof(u16), size) || size == 0 || size > 1024) return {};
    std::string objective(size, '\0');
    if (!ReadGuestBytes(record + TextHeaderSize, objective.data(), objective.size())) return {};
    return objective;
}

std::string SampleJournal(std::string objective) {
    using nlohmann::json;
    json result = json::object();
    VAddr database = 0;
    if (!ReadGlobal(0x1ec28d0, database) || !database) return result.dump();
    const VAddr saved = DatabaseValue(database, "Savedata");
    if (!HasTag(saved, 0)) return result.dump();
    const VAddr event = DatabaseValue(saved, "EventManageFlags");
    for (const char* key : {"CurrentMissionName", "CurrentMissionType", "CurrentBgSet",
                            "ReadyMissionName", "ReadyMissionType", "CurrentFreeMode",
                            "EventCheckPoint", "MissionReplay", "ChallengeType"}) {
        if (auto value = DatabaseString(event, key)) result[key] = *value;
    }
    if (!objective.empty()) result["missionObjective"] = std::move(objective);
    for (const char* key : {"CurrentEpisodeNum", "ClearEpisodeNum", "ClearSideNum"}) {
        if (auto value = DatabaseNumber(event, key)) result[key] = *value;
    }
    const VAddr mission_menu = DatabaseValue(saved, "Menu");
    const VAddr mission_states = DatabaseValue(mission_menu, "EventStateFlags");
    if (HasTag(mission_states, 0)) {
        result["availableMissions"] = AvailableMissions(
            mission_states, DatabaseValue(mission_menu, "EventLockFlags"),
            DatabaseValue(saved, "EventFinishedFlags"), result.value("ClearEpisodeNum", 0));
    }
    VAddr hud = 0;
    if (const VAddr state = ReadHudState(); state && ReadGlobal(HudMap, hud) && hud) {
        result["selectedMission"] = SelectedMission(hud, state);
    }
    const VAddr clears = DatabaseValue(saved, "EventClearFlags");
    if (HasTag(clears, 0)) {
        json groups = json::array();
        const auto current = result.value("CurrentMissionName", std::string{});
        const auto current_key = DatabaseKey(current);
        const auto& mission_keys = MissionKeys();
        const bool complete = VisitDatabase(
            clears, [&](u32 group_key, VAddr group) {
                const auto entry = mission_keys.find(group_key);
                if (entry == mission_keys.end()) return true;
                int marked = 0, total = 0;
                std::optional<bool> current_stage_marked;
                const bool stages_read = VisitDatabase(group, [&](u32 key, VAddr value) {
                    float flag = 0;
                    if (!HasTag(value, 1) || !ReadGuest(value + 0x24, flag) ||
                        !std::isfinite(flag)) return false;
                    ++total;
                    if (flag > 0) ++marked;
                    if (!current.empty() && key == current_key) current_stage_marked = flag > 0;
                    return true;
                }, 128);
                if (stages_read && total) {
                    const auto& name = entry->second;
                    groups.push_back({{"id", name}, {"marked", marked}, {"total", total}});
                    if (current_stage_marked.has_value()) {
                        result["activeMissionProgress"] = {{"id", name}, {"marked", marked},
                                                            {"total", total}, {"stageMarked", *current_stage_marked}};
                    }
                }
                return stages_read;
            }, 256);
        if (complete) {
            std::sort(groups.begin(), groups.end(), [](const json& a, const json& b) {
                return a.at("id").get_ref<const std::string&>() <
                       b.at("id").get_ref<const std::string&>();
            });
            result["missionFlags"] = std::move(groups);
        }
    }
    const VAddr player = DatabaseValue(saved, "Player");
    const VAddr levels = DatabaseValue(player, "PowerUp");
    const VAddr caps = DatabaseValue(player, "LevelCap");
    for (const char* key : {"Level", "Experience"}) {
        if (auto value = DatabaseNumber(player, key)) result[key] = *value;
    }
    for (const char* key : {"Combat", "Dodge", "GravityKick", "Grab", "Slider", "SpecialAtk"}) {
        if (auto value = DatabaseNumber(levels, key)) result["upgrades"][key]["level"] = *value;
        if (auto value = DatabaseNumber(caps, key)) result["upgrades"][key]["cap"] = *value;
    }
    const VAddr gems = DatabaseValue(DatabaseValue(saved, "GemInfo"), "PreciousGemNum");
    const auto gems_high = DatabaseNumber(gems, "Hi");
    const auto gems_low = DatabaseNumber(gems, "Lo");
    if (gems_high && gems_low && *gems_high <= 15 && *gems_low <= 65535) {
        result["gems"] = (*gems_high << 16) | *gems_low;
    }
    const VAddr inventory = DatabaseValue(saved, "Talisman");
    const VAddr equipped = DatabaseValue(saved, "TalismanEquipped");
    std::array<int, 3> slots{-1, -1, -1};
    for (int i = 0; i < 3; ++i) {
        const char* key = std::array{"Shape1", "Shape2", "Shape3"}[i];
        if (auto value = DatabaseNumber(equipped, key); value && *value <= 999) slots[i] = *value;
    }
    if (HasTag(equipped, 0)) result["equipped"] = slots;
    if (HasTag(inventory, 0)) {
        json items = json::array();
        int readable = 0;
        std::array<int, 4> loaded_thresholds{};
        std::array<int, 4> rarity_thresholds{20, 45, 65, 90};
        if (ReadGlobal(0x1ec34b0, loaded_thresholds) && loaded_thresholds.front() > 0 &&
            loaded_thresholds.back() <= 255 &&
            std::is_sorted(loaded_thresholds.begin(), loaded_thresholds.end())) {
            rarity_thresholds = loaded_thresholds;
        }
        static const auto slot_keys = [] {
            std::unordered_map<u32, int> keys;
            for (int slot = 1; slot <= 999; ++slot) {
                char name[8];
                std::snprintf(name, sizeof(name), "Slot%03d", slot);
                keys.emplace(DatabaseKey(name), slot);
            }
            return keys;
        }();
        const bool complete = VisitDatabase(inventory, [&](u32 key, VAddr value) {
            const auto found = slot_keys.find(key);
            if (found == slot_keys.end()) return false;
            const int slot = found->second;
            std::array<float, 4> lanes{};
            if (!HasTag(value, 2) || !ReadGuest(value + 0x30, lanes) ||
                !std::isfinite(lanes[0]) || !std::isfinite(lanes[1]) || !std::isfinite(lanes[2]) ||
                lanes[0] < -32768 || lanes[0] > 65535 || lanes[1] < 0 || lanes[1] > 65535 ||
                std::floor(lanes[0]) != lanes[0] || std::floor(lanes[1]) != lanes[1]) return false;
            ++readable;
            const u32 high = static_cast<u16>(static_cast<int>(lanes[0]));
            const u32 packed = (high << 16) | static_cast<u32>(lanes[1]);
            const u32 shape = (packed >> 24) & 15;
            if (!shape) return true;
            const u32 strongest_skill = std::max({(packed >> 16) & 255, (packed >> 8) & 255, packed & 255});
            const int color = static_cast<int>(std::lower_bound(
                rarity_thresholds.begin(), rarity_thresholds.end(), static_cast<int>(strongest_skill)) -
                rarity_thresholds.begin());
            items.push_back({{"slot", slot}, {"shape", shape}, {"nameId", NamedTalismanId(packed)},
                             {"color", color},
                             {"skills", {(packed >> 16) & 255, (packed >> 8) & 255, packed & 255}},
                             {"protected", lanes[2] != 0 || (packed & 0x10000000) != 0},
                             {"equipped", std::find(slots.begin(), slots.end(), slot) != slots.end()}});
            return true;
        }, 999);
        if (complete && readable == 999) {
            std::sort(items.begin(), items.end(), [](const json& a, const json& b) {
                return a["slot"].get<int>() < b["slot"].get<int>();
            });
            result["talismans"] = std::move(items);
        }
    }
    // nativeJournal passes this JSON through JNI's modified UTF-8 API.
    return result.dump(-1, ' ', true, json::error_handler_t::replace);
}

// The game's getEnergy/getEnergyMax Lua bindings read these fields from the active player.
Metrics SampleMetrics(VAddr controls) {
    Metrics result;
    VAddr owner = 0, player = 0;
    u32 scene = 0, owner_scene = 0;
    u16 type = 0;
    if (!ReadGlobal(PlayerActor, owner) || !owner ||
        !ReadGuest(owner + 0x588, player) || !player ||
        !ReadGuest(player + 0x80, type) || type != 5 ||
        !ReadGlobal(0x1f2edfc, scene) || !ReadGuest(owner + 0x28, owner_scene) ||
        (player != controls && (!scene || scene != owner_scene))) return result;

    // The game's area query reads the active actor's translation from this transform.
    std::array<float, 4> position{};
    u16 actor_type = 0;
    if (ReadGuest(owner + 0x80, actor_type) && actor_type == 5 &&
        ReadGuest(owner + 0x2c0, position) &&
        std::all_of(position.begin(), position.begin() + 3, [](float coordinate) {
            return std::isfinite(coordinate) && std::abs(coordinate) < 10000000;
        })) {
        // Match getRecentAreaName/getRecentBgName and the game's inverse area transform.
        VAddr manager = 0, area = 0, background = 0;
        u8 unavailable = 1;
        if (ReadGlobal(AreaManager, manager) && manager &&
            ReadGuest(manager + 0x348, unavailable) && !unavailable &&
            ReadGuest(manager + 0x330, area) && area) {
            result.area = ReadAreaName(area);
            result.position_valid = !result.area.empty() &&
                AreaPosition(area, position, result.x, result.y, result.z);
            result.world_x = position[0];
            result.world_z = position[2];
            if (ReadGuest(manager + 0x338, background)) {
                result.background = ReadAreaName(background);
                float background_y = 0;
                result.background_position_valid = !result.background.empty() &&
                    AreaPosition(background, position, result.background_x, background_y,
                                 result.background_z);
            }
        }
    }

    // Player.getAbility reads this mask. Lunar (Mars internally) and Jupiter are bits 2 and 3.
    u64 abilities = 0;
    if (ReadGuest(player + 0x4910, abilities)) {
        result.styles = 1 | static_cast<u32>((abilities >> 1) & 6);
    }
    float health = 0, maximum = 0, gravity = 0;
    if (ReadGuest(player + 0x4920, health) && ReadGuest(player + 0x4928, maximum)) {
        if (std::isfinite(maximum) && maximum < 1.0f) {
            float base = 0, bonus = 0;
            if (ReadGuest(player + 0x4924, base) && ReadGlobal(0x1ec2864, bonus) &&
                std::isfinite(base) && std::isfinite(bonus)) {
                maximum = std::clamp(base + std::ceil(bonus), 0.0f, 1000.0f);
            } else {
                maximum = 0;
            }
        }
        if (std::isfinite(health) && std::isfinite(maximum) && maximum > 0 &&
            health >= 0 && health <= 1000.0f) {
            result.health = health;
            result.health_max = maximum;
        }
    }
    if (ReadGuest(player + 0x5460, gravity) && std::isfinite(gravity) &&
        gravity >= 0 && gravity <= 100.0f) result.gravity = gravity;

    VAddr energy_config = 0;
    u32 special = 0, special_max = 0;
    if (ReadGuest(player + 0x5364, special) && ReadGlobal(0x1f2ee68, energy_config) &&
        energy_config && ReadGuest(energy_config + 0xeeb8, special_max) &&
        special_max > 0 && special <= special_max) {
        result.special = static_cast<float>(special);
        result.special_max = static_cast<float>(special_max);
    }

    // The precious-gem getter combines two 16-bit values stored as floats.
    VAddr high = 0, low = 0;
    float high_value = 0, low_value = 0;
    if (ReadGlobal(0x1ec33e0, high) && ReadGlobal(0x1ec33f8, low) && high && low &&
        ReadGuest(high + 0x24, high_value) && ReadGuest(low + 0x24, low_value) &&
        std::isfinite(high_value) && std::isfinite(low_value) &&
        high_value >= 0 && high_value <= 15 && low_value >= 0 && low_value <= 65535) {
        const u32 gems = (static_cast<u32>(high_value) << 16) | static_cast<u32>(low_value);
        if (gems <= 999999) result.gems = static_cast<int>(gems);
    }
    return result;
}

void UpdateMetrics(VAddr controls) {
    const auto now = Clock::now();
    std::unique_lock lock(metrics_mutex, std::try_to_lock);
    if (!lock || now - sampled_at < std::chrono::milliseconds(100)) return;
    auto* memory = Core::Memory::Instance();
    if (!memory) return;
    {
        Core::MemoryManager::GuestCopyScope guest_copy(memory);
        metrics = SampleMetrics(controls);
        sampled_at = now;
        if (!metrics.position_valid || now - map_sampled_at >= std::chrono::milliseconds(750)) {
            scene_map = SampleMap(metrics);
            map_sampled_at = now;
        }
    }
    if (now - journal_sampled_at >= std::chrono::seconds(1)) {
        auto objective = companion_active.load(std::memory_order_relaxed) ?
                             SampleMissionObjective(memory) : std::string{};
        Core::MemoryManager::GuestCopyScope guest_copy(memory);
        journal = SampleJournal(std::move(objective));
        journal_sampled_at = now;
    }
}

int ApplyMissionWaypoint(const MissionWaypointRequest& request) {
    using namespace MenuKit;
    VAddr hud = 0;
    const VAddr hud_state = ReadHudState();
    if (!hud_state || !ReadGlobal(HudMap, hud) || !hud) return 0;
    if (request.clear) {
        if (SelectedMission(hud, hud_state) != request.mission) return -1;
        VAddr target = 0;
        return SetMapWaypoint(hud, EmptyMarkerKey) &&
                       ReadGuest(hud_state + HudNavigationTarget, target) && !target
                   ? 1 : -1;
    }
    u32 key = EmptyMarkerKey;
    {
        std::lock_guard lock(metrics_mutex);
        const auto marker = std::ranges::find_if(scene_map.markers, [&](const MapMarker& item) {
            return MarkerMission(item.title) == request.mission;
        });
        if (marker != scene_map.markers.end()) key = marker->key;
    }
    // Resolve the scene object before calling the setter, which clears navigation on an invalid key.
    using NavigationNameRoutine = VAddr PS4_SYSV_ABI (*)(VAddr, u32);
    const auto name = Read<NavigationNameRoutine>(Read<VAddr>(hud) + HudNavigationNameMethod);
    if (key != EmptyMarkerKey && Core::Recompiled::Call(name, hud, key)) {
        return SetMapWaypoint(hud, key) ? 1 : -1;
    }
    VAddr head = 0;
    if (!ReadGuest(hud + 0x28, head) || !head) return 0;
    key = EmptyMarkerKey;
    VisitTree(head, [&](VAddr address, const DatabaseNode& node) {
        if (RegisteredMission(address) != request.mission ||
            !Core::Recompiled::Call(name, hud, node.key)) return true;
        key = node.key;
        return false;
    }, 512);
    return key == EmptyMarkerKey ? 0 : SetMapWaypoint(hud, key) ? 1 : -1;
}

void UpdateMissionWaypoint() {
    std::optional<MissionWaypointRequest> request;
    {
        std::lock_guard lock(mission_waypoint_mutex);
        if (!mission_waypoint_request) return;
        request = mission_waypoint_request;
    }
    const int result = Clock::now() >= request->expires ? -1 : ApplyMissionWaypoint(*request);
    if (result == 0) return;
    {
        std::lock_guard lock(mission_waypoint_mutex);
        if (mission_waypoint_request && mission_waypoint_request->id == request->id) {
            mission_waypoint_request.reset();
            mission_waypoint_result = result;
        }
    }
    if (result > 0) {
        std::lock_guard lock(metrics_mutex);
        journal_sampled_at = {};
    }
}
#endif

void PS4_SYSV_ABI OnControls(u32, const Hooks::Registers* registers, u64) {
    const u32 type = *reinterpret_cast<const u32*>(g_base + ControlType - Hooks::CodeBase);
    const u32 style = *reinterpret_cast<const u32*>(registers->rdi + StyleOffset);
#ifdef __ANDROID__
    if (companion_active.load(std::memory_order_relaxed)) {
        UpdateMetrics(registers->rdi);
        UpdateMissionWaypoint();
    }
    UpdateCompanionMap(registers->rdi);
#endif
    if (type >= Input::GameFunctions::TypeCount || style > 2) {
        return;
    }
    Input::GameFunctions::SetGameState(type, static_cast<Input::GameFunctions::Style>(style));
    if (g_kept_type.exchange(type) != type) {
        Settings::Values values = Settings::Get();
        values.mouse.control_type = type;
        Settings::Set(values);
    }
}

} // namespace

#ifdef __ANDROID__
Metrics ReadMetrics() {
    std::lock_guard lock(metrics_mutex);
    if (Clock::now() - sampled_at > std::chrono::seconds(2)) return {};
    return metrics;
}

Map ReadMap() {
    std::lock_guard lock(metrics_mutex);
    return Clock::now() - map_sampled_at <= std::chrono::seconds(2) ? scene_map : Map{};
}

Journal ReadJournal() {
    std::lock_guard lock(metrics_mutex);
    return {journal.empty() ? "{}" : journal,
            Clock::now() - journal_sampled_at <= std::chrono::seconds(3)};
}

void SetCompanionActive(bool active) {
    companion_active.store(active, std::memory_order_relaxed);
    if (!active) {
        std::lock_guard lock(mission_waypoint_mutex);
        mission_waypoint_request.reset();
        mission_waypoint_result = -1;
    }
}

void SetCompanionMapRequested(bool requested) {
    companion_map_requested.store(requested, std::memory_order_relaxed);
    if (!requested) companion_waypoint_set_at.store(0, std::memory_order_relaxed);
}

bool CompanionMapOpen() {
    const auto seen = companion_map_seen.load(std::memory_order_relaxed);
    return companion_active.load(std::memory_order_relaxed) &&
           companion_map_requested.load(std::memory_order_relaxed) && seen != 0 &&
           Clock::now() - Clock::time_point(Clock::duration(seen)) < std::chrono::seconds(1);
}

u32 CompanionMapDisplay() {
    return companion_map_display.load(std::memory_order_relaxed);
}

bool CompanionWaypointRecentlySet() {
    const auto set_at = companion_waypoint_set_at.load(std::memory_order_relaxed);
    return set_at != 0 && Clock::now() - Clock::time_point(Clock::duration(set_at)) <
                              std::chrono::seconds(2);
}

bool SendCompanionMapAction(MapAction action) {
    auto pending = MapAction::None;
    return CompanionMapOpen() && companion_map_action.compare_exchange_strong(
                                     pending, action, std::memory_order_relaxed);
}

bool DragCompanionMap(float x, float y, bool active) {
    if (!std::isfinite(x) || !std::isfinite(y) || !CompanionMapOpen() ||
        !companion_map_can_drag.load(std::memory_order_relaxed)) return false;
    std::lock_guard lock(companion_drag_mutex);
    companion_drag.x = std::clamp(companion_drag.x + x, -1.0f, 1.0f);
    companion_drag.y = std::clamp(companion_drag.y + y, -1.0f, 1.0f);
    companion_drag.touching = active;
    return true;
}

bool TapCompanionMap(float x, float y, float radius) {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(radius) ||
        std::abs(x) > .5f || std::abs(y) > .5f || radius <= 0 || !CompanionMapOpen()) return false;
    std::lock_guard lock(companion_drag_mutex);
    companion_tap = MapTap{{x, y}, std::min(radius, .06f)};
    return true;
}

u64 RequestMissionWaypoint(std::string mission, bool clear) {
    if (!companion_active.load(std::memory_order_relaxed) || !IsMissionId(mission)) return 0;
    std::lock_guard lock(mission_waypoint_mutex);
    const auto now = Clock::now();
    if (mission_waypoint_request && now < mission_waypoint_request->expires) return 0;
    const u64 id = ++last_mission_waypoint_request;
    mission_waypoint_request = MissionWaypointRequest{id, std::move(mission), clear, now + std::chrono::seconds(3)};
    mission_waypoint_result = 0;
    return id;
}

int MissionWaypointResult(u64 request) {
    std::lock_guard lock(mission_waypoint_mutex);
    return request && request == last_mission_waypoint_request ? mission_waypoint_result : -1;
}

bool DrawCompanionMapClip(VAddr handle, VAddr context, void PS4_SYSV_ABI (*draw)(u64, u64)) {
    using namespace MenuKit;
    if (!handle) return false;
    if (handle == companion_reticle) return true;
    if (!context || std::ranges::find(companion_quick_clips, handle) == companion_quick_clips.end()) {
        return false;
    }

    using Matrix = std::array<float, 16>;
    const auto original = Read<Matrix>(context);
    auto enlarged = original;
    for (size_t i = 0; i < enlarged.size(); i += 4) {
        enlarged[i] = original[i] * QuickMenuScale +
                      original[i + 3] * (1 - QuickMenuScale) * QuickMenuAnchor;
        enlarged[i + 1] = original[i + 1] * QuickMenuScale;
    }

    // Attached labels are drawn separately in 1920x1080 canvas coordinates.
    constexpr float anchor_x = (1.0f + QuickMenuAnchor) * 960.0f;
    constexpr float anchor_y = 540.0f;
    struct TextTransform {
        VAddr matrix;
        Matrix original;
    };
    std::array<TextTransform, 2> labels{};
    const auto* first = Read<const AttachedText*>(handle + HandleFirstText);
    const auto* last = Read<const AttachedText*>(handle + HandleLastText);
    size_t count = 0;
    for (auto* text = first; text != last && count < labels.size(); ++text) {
        if (!text->text) continue;
        const VAddr matrix = text->text + TextCanvasMatrix;
        const auto placement = Read<Matrix>(matrix);
        labels[count++] = {matrix, placement};
        auto scaled = placement;
        for (size_t i = 0; i < 12; i += 4) {
            scaled[i] *= QuickMenuScale;
            scaled[i + 1] *= QuickMenuScale;
        }
        scaled[12] = anchor_x + (placement[12] - anchor_x) * QuickMenuScale;
        scaled[13] = anchor_y + (placement[13] - anchor_y) * QuickMenuScale;
        Write(matrix, scaled);
    }

    Write(context, enlarged);
    Core::Recompiled::Call(draw, handle, context);
    Write(context, original);
    for (size_t i = 0; i < count; ++i) {
        Write(labels[i].matrix, labels[i].original);
    }
    return true;
}

bool IsCompanionMapItem(u32 pool, VAddr item) {
    const u64 range = companion_map_items[pool].load(std::memory_order_acquire);
    if (!range) return false;
    const VAddr base = MenuKit::Read<VAddr>(MenuKit::Game(ItemPools) + u64{pool} * sizeof(VAddr));
    return item >= base + (range >> 32) && item < base + static_cast<u32>(range);
}

void ForgetCompanionMapItems(u32 pool) {
    companion_map_items[pool].store(0, std::memory_order_relaxed);
}

bool NativeMapOpen() {
    if (!companion_active.load(std::memory_order_relaxed) || !g_base) return false;
    auto* memory = Core::Memory::Instance();
    if (!memory) return false;
    Core::MemoryManager::GuestCopyScope guest_copy(memory);
    VAddr menu = 0, current = 0, pending = 0;
    s32 page = -1;
    u32 state = 0;
    // The pause menu's current page, active page object and transition state in v1.11.
    return ReadGlobal(MenuKit::PauseMenu, menu) && menu &&
           ReadGuest(menu + 0xc8, page) && page == 1 &&
           ReadGuest(menu + 0xe0, current) && current &&
           ReadGuest(menu + 0xe8, pending) && !pending &&
           ReadGuest(menu + 0x110, state) && (state & ~1u) == 4;
}

#endif

bool Install(VAddr module_base, Xbyak::CodeGenerator& c, size_t capacity) {
    g_base = module_base;
    const u32 type = Settings::Get().mouse.control_type;
    g_kept_type.store(type);
    Input::GameFunctions::SetControlType(type);
    const Hooks::Result result =
        Hooks::ObserveEntry(module_base, Controls, c, capacity, &OnControls, 0);
    if (!Hooks::Hooked(result)) {
        LOG_ERROR(Render_Vulkan, "GR2port: the player's controls are not the expected code");
        return false;
    }
#ifdef __ANDROID__
    if (!Hooks::Hooked(
            Hooks::ObserveEntry(module_base, OpenPauseMenu, c, capacity, &OnOpenPauseMenu, 0))) {
        LOG_ERROR(Render_Vulkan, "GR2port: the native map's pause entry is not the expected code");
        return false;
    }
    const void* original = nullptr;
    if (!Hooks::Hooked(Hooks::Replace(module_base, PlayMenuSound, c, capacity,
                                      Hooks::HostTarget(&PlayCompanionMapSound), &original))) {
        LOG_ERROR(Render_Vulkan, "GR2port: the native map's sound entry is not the expected code");
        return false;
    }
    play_menu_sound = reinterpret_cast<MenuSoundRoutine>(const_cast<void*>(original));
#endif
    return true;
}

} // namespace Gr2Port::PlayerControl
