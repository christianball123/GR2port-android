// SPDX-FileCopyrightText: Copyright 2026 GR2port
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <memory>
#include <vector>
#include <SDL3/SDL_timer.h>
#include "core/libraries/pad/pad.h"
#include "graphics/gr2port/photo_ui.h"
#include "graphics/gr2port/player_control.h"
#include "graphics/gr2port/settings.h"
#include "input/controller.h"
#include "input/game_functions.h"
#include <jni.h>
#include <SDL3/SDL_init.h>
#include "graphics/gr2port/screenshot.h"
#include "common/stb.h"
#include <nlohmann/json.hpp>
#include "common/singleton.h"
#include "core/game_check/trophy_list.h"
#include "core/language/language.h"
#include "core/prompt_packs/prompt_packs.h"
#include "core/prompt_packs/gnf.h"

namespace {

using Input::GameController;
using Input::GameFunctions::Style;
using Button = Libraries::Pad::OrbisPadButtonDataOffset;
using Gr2Port::PlayerControl::MapAction;

std::atomic<bool> companion_busy{false};

enum class CompanionAction : int {
    Normal, Lunar, Jupiter, Map, Menu, Camera, HideUi, Collection, PictureRoll, Capture,
    MapLeft, MapRight, MapUp, MapDown, MapZoomOut, MapZoomIn, MapSelect, MapBack,
    MapMenu, MapWorld, MapCenter, MapFindObjective
};
static_assert(static_cast<int>(CompanionAction::MapFindObjective) -
                  static_cast<int>(CompanionAction::MapLeft) + 1 ==
              static_cast<int>(MapAction::FindObjective));

bool IsStyle(CompanionAction action) {
    return action <= CompanionAction::Jupiter;
}

Button ActionButton(CompanionAction action) {
    switch (action) {
    case CompanionAction::Map: return Button::Right;
    case CompanionAction::Menu: return Button::Options;
    case CompanionAction::Camera: return Button::Up;
    case CompanionAction::MapZoomOut: return Button::L2;
    case CompanionAction::MapZoomIn: return Button::R2;
    case CompanionAction::MapSelect: return Button::Cross;
    case CompanionAction::MapBack: return Button::Circle;
    case CompanionAction::MapMenu: return Button::Square;
    case CompanionAction::MapWorld: return Button::Triangle;
    default: return Button::None;
    }
}

struct CompanionPress {
    GameController* controller;
    CompanionAction action;
};

void ApplyCompanionPress(const CompanionPress& press, bool down) {
    using namespace Input::GameFunctions;
    auto* controller = press.controller;
    if (press.action >= CompanionAction::MapLeft && press.action <= CompanionAction::MapDown) {
        const bool horizontal = press.action <= CompanionAction::MapRight;
        const bool negative = press.action == CompanionAction::MapLeft ||
                              press.action == CompanionAction::MapUp;
        const auto axis = horizontal ? Input::Axis::LeftX : Input::Axis::LeftY;
        const int value = negative ? 0 : 255;
        if (down || controller->ReadState().axes[std::to_underlying(axis)] == value)
            controller->Axis(axis, down ? value : 128, false);
    } else if (press.action == CompanionAction::MapZoomOut ||
               press.action == CompanionAction::MapZoomIn) {
        const auto axis = press.action == CompanionAction::MapZoomOut
                              ? Input::Axis::TriggerLeft : Input::Axis::TriggerRight;
        controller->Axis(axis, down ? 255 : 0, false);
        controller->Button(ActionButton(press.action), down);
    } else if (IsStyle(press.action)) {
        const auto state = controller->ReadState();
        ChangeStyle(controller, static_cast<Style>(press.action), down,
                    static_cast<s16>(state.axes[1] - 128),
                    static_cast<s16>(state.axes[3] - 128));
    } else if (press.action == CompanionAction::Collection ||
               press.action == CompanionAction::PictureRoll) {
        PhotoCorner(controller, press.action == CompanionAction::PictureRoll, down);
    } else {
        controller->Button(ActionButton(press.action), down);
    }
}

u32 SDLCALL ReleaseCompanionPress(void* userdata, SDL_TimerID, u32) {
    std::unique_ptr<CompanionPress> press(static_cast<CompanionPress*>(userdata));
    ApplyCompanionPress(*press, false);
    companion_busy.store(false);
    return 0;
}

void SDLCALL StartCompanionPress(void* userdata) {
    std::unique_ptr<CompanionAction> action(static_cast<CompanionAction*>(userdata));
    auto finish = [] { companion_busy.store(false); };
    if (!Input::GameFunctions::HasObservedStyle()) {
        finish();
        return;
    }
    const bool camera = Gr2Port::PhotoUi::CameraOut();
    if (*action == CompanionAction::Capture) {
        Gr2Port::Screenshot::Request();
        finish();
        return;
    }
    if (*action == CompanionAction::HideUi) {
        if (camera) Gr2Port::PhotoUi::ToggleHidden();
        finish();
        return;
    }
    const bool map_action = *action >= CompanionAction::MapLeft;
    if ((map_action && !Gr2Port::PlayerControl::NativeMapOpen()) ||
        (!map_action && *action >= CompanionAction::Collection && !camera) ||
        (IsStyle(*action) && camera)) {
        finish();
        return;
    }
    auto* controller = (*Common::Singleton<Input::GameControllers>::Instance())[0];
    const auto state = controller->ReadState();
    if (state.buttonsState != Button::None || state.touchpad[0].state || state.touchpad[1].state ||
        state.axes[4] > 16 || state.axes[5] > 16) {
        finish();
        return;
    }
    if (IsStyle(*action) &&
        (std::abs(state.axes[1] - 128) > 30 || std::abs(state.axes[3] - 128) > 30)) {
        finish();
        return;
    }
    if (map_action && (std::abs(state.axes[0] - 128) > 16 ||
                       std::abs(state.axes[1] - 128) > 16 ||
                       std::abs(state.axes[2] - 128) > 16 ||
                       std::abs(state.axes[3] - 128) > 16)) {
        finish();
        return;
    }
    auto press = std::make_unique<CompanionPress>(CompanionPress{controller, *action});
    ApplyCompanionPress(*press, true);
    const u32 delay = IsStyle(*action) && Input::GameFunctions::ControlType() == 1 ? 550 : 140;
    if (SDL_AddTimer(delay, ReleaseCompanionPress, press.get())) {
        press.release();
    } else {
        ApplyCompanionPress(*press, false);
        finish();
    }
}

} // namespace

extern "C" JNIEXPORT jboolean JNICALL
Java_org_gr2port_android_GameActivity_nativeCompanionEnabled(JNIEnv*, jclass) {
    return Gr2Port::Settings::Get().display.second_screen_companion;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_gr2port_android_GameActivity_nativeToggleCompanion(JNIEnv*, jclass) {
    return Gr2Port::Settings::Update([](Gr2Port::Settings::Values& values) {
        values.display.second_screen_companion = !values.display.second_screen_companion;
    });
}

extern "C" JNIEXPORT jint JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeState(JNIEnv*, jclass) {
    const int style = Input::GameFunctions::ObservedStyle();
    if (style < 0) return -1;
    const bool companion_map = Gr2Port::PlayerControl::CompanionMapOpen();
    return style | (Gr2Port::PhotoUi::CameraOut() ? 4 : 0) |
           (Gr2Port::PhotoUi::Hidden() ? 8 : 0) | (companion_busy.load() ? 16 : 0) |
           ((companion_map || Gr2Port::PlayerControl::NativeMapOpen()) ? 32 : 0) |
           (companion_map ? 64 : 0) |
           ((companion_map && Gr2Port::PlayerControl::CompanionWaypointRecentlySet()) ? 128 : 0) |
           (companion_map ? Gr2Port::PlayerControl::CompanionMapDisplay() << 8 : 0);
}

extern "C" JNIEXPORT jstring JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMetrics(JNIEnv* env, jclass) {
    const auto metrics = Gr2Port::PlayerControl::ReadMetrics();
    const auto map = Gr2Port::PlayerControl::ReadMap();
    auto areas = nlohmann::json::array();
    for (const auto& area : map.areas) {
        areas.push_back({area.name, area.x, area.z, area.xx, area.xz, area.zx, area.zz});
    }
    auto markers = nlohmann::json::array();
    for (const auto& marker : map.markers) {
        markers.push_back({marker.icon, marker.title, marker.x, marker.z});
    }
    const auto payload = nlohmann::json{
        {"area", metrics.area}, {"background", metrics.background},
        {"worldPosition", metrics.position_valid
            ? nlohmann::json::array({metrics.world_x, metrics.world_z})
            : nlohmann::json(nullptr)},
        {"mapAreas", std::move(areas)}, {"mapMarkers", std::move(markers)},
        {"values", {metrics.health, metrics.health_max, metrics.gravity, metrics.special,
                    metrics.special_max, metrics.gems, metrics.position_valid ? 1 : 0,
                    metrics.x, metrics.y, metrics.z}},
        {"backgroundPosition", metrics.background_position_valid
            ? nlohmann::json::array({metrics.background_x, metrics.background_z})
            : nlohmann::json(nullptr)}
    }.dump();
    return env->NewStringUTF(payload.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeJournal(JNIEnv* env, jclass) {
    const auto journal = Gr2Port::PlayerControl::ReadJournal();
    const std::string payload = (journal.live ? "1" : "0") + journal.data;
    return env->NewStringUTF(payload.c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeSetActive(JNIEnv*, jclass, jboolean active) {
    Gr2Port::PlayerControl::SetCompanionActive(active);
}

namespace {

u32 ReadWord(std::span<const u8> bytes, size_t offset) {
    u32 value = 0;
    if (offset <= bytes.size() && bytes.size() - offset >= sizeof(value)) {
        std::memcpy(&value, bytes.data() + offset, sizeof(value));
    }
    return value;
}

std::string TxbText(std::span<const u8> bytes, std::string_view key) {
    if (bytes.size() < 40 || std::memcmp(bytes.data(), "txbL", 4) != 0) return {};
    const size_t count = ReadWord(bytes, 12);
    if (count > (bytes.size() - 40) / 8) return {};
    u32 hash = 2166136261u;
    for (unsigned char c : key) hash = (hash ^ c) * 16777619u;
    for (size_t i = 0; i < count; ++i) {
        if (ReadWord(bytes, 40 + i * 4) != hash) continue;
        const size_t base = 40 + count * 8;
        const size_t offset = ReadWord(bytes, 40 + count * 4 + i * 4);
        if (offset > bytes.size() - base || bytes.size() - base - offset < 28) return {};
        const size_t record = base + offset;
        const size_t length = ReadWord(bytes, record) & 0xffffu;
        if (length > bytes.size() - record - 28) return {};
        return {reinterpret_cast<const char*>(bytes.data() + record + 28), length};
    }
    return {};
}

jbyteArray ByteArray(JNIEnv* env, std::span<const u8> bytes) {
    if (bytes.empty()) return nullptr;
    auto data = env->NewByteArray(static_cast<jsize>(bytes.size()));
    if (data) env->SetByteArrayRegion(data, 0, static_cast<jsize>(bytes.size()),
                                    reinterpret_cast<const jbyte*>(bytes.data()));
    return data;
}

bool EncodeTexture(std::span<const u8> gnf, std::vector<u8>& png) {
    const auto texture = PromptPacks::Gnf::Parse(gnf);
    if (!texture || texture->width > 2048 || texture->height > 2048) return false;
    const auto pixels = PromptPacks::Gnf::Decode(gnf, *texture);
    return stbi_write_png_to_func([](void* context, void* data, int size) {
        auto& output = *static_cast<std::vector<u8>*>(context);
        const auto* start = static_cast<const u8*>(data);
        output.insert(output.end(), start, start + size);
    }, &png, texture->width, texture->height, 4, pixels.data(), texture->width * 4) != 0;
}

// These scene containers hold texture data in file order, separate from their animation records.
std::span<const u8> FindMenuTexture(std::span<const u8> data, int index) {
    for (size_t offset = 0; offset + 256 <= data.size(); offset += 4) {
        if (std::memcmp(data.data() + offset, "GNF ", 4) != 0) continue;
        const size_t length = ReadWord(data, offset + 12);
        if (length < 256 || length > data.size() - offset) continue;
        const auto gnf = data.subspan(offset, length);
        if (index-- == 0) return gnf;
        offset += length - 4;
    }
    return {};
}

struct MapTile {
    std::array<float, 4> bounds;
    std::span<const u8> gnf;
};

std::optional<MapTile> FindMapTile(std::span<const u8> layout, std::span<const u8> data,
                                   std::string_view area) {
    if (layout.size() < 16 || std::memcmp(layout.data(), "gcdL", 4) != 0) return {};
    const size_t texture_base = ReadWord(layout, 8);
    const size_t count = ReadWord(layout, 12);
    if (texture_base > data.size() || count > (layout.size() - 16) / 16) return {};
    u32 name = 2166136261u;
    for (unsigned char character : area) name = (name ^ character) * 16777619u;

    auto find = [&](u32 type, size_t size, auto match) -> std::span<const u8> {
        for (size_t i = 0; i < count; ++i) {
            const auto entry = layout.subspan(16 + i * 16, 16);
            if (ReadWord(entry, 0) != type || ReadWord(entry, 8) < size) continue;
            const size_t offset = ReadWord(entry, 4);
            if (offset > layout.size() || size > layout.size() - offset) continue;
            const auto record = layout.subspan(offset, size);
            if (match(record)) return record;
        }
        return {};
    };
    // The GCD node names are the scene area names. Only the surface mesh carries the map artwork.
    const auto node = find(0, 0x4c, [&](auto record) {
        return ReadWord(record, 0x14) == name && ReadWord(record, 0x40) == 1 &&
               ReadWord(record, 0x44) == 2;
    });
    if (node.empty()) return {};
    const auto mesh = find(2, 0x54, [&](auto record) {
        return ReadWord(record, 8) == ReadWord(node, 0x48) &&
               ReadWord(record, 0x10) == ReadWord(node, 8);
    });
    if (mesh.empty() || !ReadWord(mesh, 0x18)) return {};
    const auto texture = find(4, 0x38, [&](auto record) {
        return ReadWord(record, 8) == ReadWord(mesh, 0x18) - 1 && ReadWord(record, 0x34) == 1;
    });
    if (texture.empty()) return {};
    const size_t offset = ReadWord(texture, 0x24), size = ReadWord(texture, 0x28);
    if (offset > data.size() - texture_base || size > data.size() - texture_base - offset) {
        return {};
    }
    MapTile tile{{}, data.subspan(texture_base + offset, size)};
    std::memcpy(tile.bounds.data(), mesh.data() + 0x3c, sizeof(tile.bounds));
    const auto [left, right, bottom, top] = tile.bounds;
    if (!std::all_of(tile.bounds.begin(), tile.bounds.end(), [](float v) { return std::isfinite(v); }) ||
        right <= left || top <= bottom) return {};
    return tile;
}

} // namespace

extern "C" JNIEXPORT jobjectArray JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMenuArt(JNIEnv* env, jclass) {
    try {
        // Order shared with CompanionPresentation.MenuArt. Upgrade sprites are in menu order.
        constexpr std::array upgrade_sprites{6, 3, 0, 4, 5, 7};
        constexpr int stone_count = 15;
        const auto byte_array = env->FindClass("[B");
        if (!byte_array) return nullptr;
        constexpr int ribbon_offset = 2 + stone_count + upgrade_sprites.size();
        constexpr int backdrop_offset = ribbon_offset + 2;
        constexpr int command_offset = backdrop_offset + 2;
        const auto result = env->NewObjectArray(command_offset + 2, byte_array, nullptr);
        if (!result) return nullptr;
        auto write = [&](int slot, std::span<const u8> texture) {
            std::vector<u8> png;
            if (!EncodeTexture(texture, png)) return;
            const auto bytes = ByteArray(env, png);
            if (!bytes) return;
            env->SetObjectArrayElement(result, slot, bytes);
            env->DeleteLocalRef(bytes);
        };
        if (const auto chart = PromptPacks::ReadGameResource("gcd/map_background.gcdv")) {
            write(0, FindMenuTexture(*chart, 0));
        }
        if (const auto pointer = PromptPacks::ReadGameResource("gcd/map_pointer.gcdv")) {
            write(1, FindMenuTexture(*pointer, 0));
        }
        for (int i = 0; i < stone_count; ++i) {
            char path[40];
            std::snprintf(path, sizeof(path), "gcd/talisman_color_%d_%d.gnf", i / 5 + 1, i % 5 + 1);
            if (const auto stone = PromptPacks::ReadGameResource(path)) {
                write(2 + i, *stone);
            }
        }
        if (const auto upgrades = PromptPacks::ReadGameResource("gcd/power_up_category.gcdv")) {
            for (size_t i = 0; i < upgrade_sprites.size(); ++i) {
                write(2 + stone_count + static_cast<int>(i), FindMenuTexture(*upgrades, upgrade_sprites[i]));
            }
        }
        if (const auto ribbons = PromptPacks::ReadGameResource("gcd/top_menu_button.gcdv")) {
            write(ribbon_offset, FindMenuTexture(*ribbons, 1));
            write(ribbon_offset + 1, FindMenuTexture(*ribbons, 4));
        }
        if (const auto backdrop = PromptPacks::ReadGameResource("gcd/top_menu_bg.gcdv")) {
            write(backdrop_offset, FindMenuTexture(*backdrop, 4));
            write(backdrop_offset + 1, FindMenuTexture(*backdrop, 8));
        }
        if (const auto plate = PromptPacks::ReadGameResource("gcd/common_text_g_base_44.gnf")) {
            write(command_offset, *plate);
        }
        if (const auto plate = PromptPacks::ReadGameResource("gcd/common_text_g_base.gnf")) {
            write(command_offset + 1, *plate);
        }
        return result;
    } catch (...) {
        return nullptr;
    }
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMenuFonts(JNIEnv* env, jclass) {
    try {
        constexpr std::array paths{"font/DINRoundOffcPro.ttf", "font/DINRoundOffcPro-Bold.ttf",
                                   "font/GillSansStd-UltraBold.otf"};
        const auto byte_array = env->FindClass("[B");
        if (!byte_array) return nullptr;
        const auto result = env->NewObjectArray(static_cast<jsize>(paths.size()), byte_array, nullptr);
        if (!result) return nullptr;
        for (size_t i = 0; i < paths.size(); ++i) {
            if (const auto font = PromptPacks::ReadGameResource(paths[i])) {
                const auto bytes = ByteArray(env, *font);
                if (!bytes) return nullptr;
                env->SetObjectArrayElement(result, static_cast<jsize>(i), bytes);
                env->DeleteLocalRef(bytes);
                if (env->ExceptionCheck()) return nullptr;
            }
        }
        return result;
    } catch (...) {
        return nullptr;
    }
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeTalismanText(JNIEnv* env, jclass) {
    try {
        auto resource = PromptPacks::ReadGameResource("txb/talisman_EN.txb");
        if (!resource) return nullptr;
        auto skills = nlohmann::json::object();
        auto names = nlohmann::json::object();
        for (int skill = 1; skill <= 255; ++skill) {
            char key[64];
            std::snprintf(key, sizeof(key), "ui_talisman_spec_name_%03d", skill);
            if (auto name = TxbText(*resource, key); !name.empty()) {
                names[std::to_string(skill)] = std::move(name);
            }
            std::snprintf(key, sizeof(key), "ui_talisman_list_skill_%03d", skill);
            auto name = TxbText(*resource, key);
            if (name.empty()) continue;
            std::snprintf(key, sizeof(key), "ui_talisman_spec_skill_cnt_%03d", skill);
            skills[std::to_string(skill)] = {{"name", std::move(name)}, {"detail", TxbText(*resource, key)}};
        }
        if (skills.empty() && names.empty()) return nullptr;
        const auto result = nlohmann::json{{"skills", std::move(skills)}, {"names", std::move(names)}};
        const auto json = result.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        return ByteArray(env, {reinterpret_cast<const u8*>(json.data()), json.size()});
    } catch (...) {
        return nullptr;
    }
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMissionText(JNIEnv* env, jclass) {
    try {
        auto resource = PromptPacks::ReadGameResource("txb/UI_EN.txb");
        if (!resource) return nullptr;
        auto result = nlohmann::json::object();
        for (const char* prefix : {"ep", "eps", "sm", "cm", "dm"}) {
            for (int number = 0; number <= 99; ++number) {
                char id[8], key[64];
                std::snprintf(id, sizeof(id), "%s%02d", prefix, number);
                std::snprintf(key, sizeof(key), "ui_map_msinfo_main_%s", id);
                auto name = TxbText(*resource, key);
                if (!name.empty()) result[id] = std::move(name);
            }
        }
        constexpr std::pair<const char*, const char*> map_labels[]{
            {"bu", "ui_map_header_bu_01"}, {"go", "ui_map_header_area_21"},
            {"up", "ui_map_header_area_22"}, {"po", "ui_map_header_area_23"},
            {"lo", "ui_map_header_area_24"}, {"mi", "ui_map_header_gp_06"},
            {"cc", "ui_map_header_area_31"}, {"ed", "ui_map_header_area_32"},
            {"dt", "ui_map_header_area_33"}, {"id", "ui_map_header_area_34"}};
        for (const auto& [code, key] : map_labels) {
            if (auto label = TxbText(*resource, key); !label.empty()) {
                result[std::string("area.") + code] = std::move(label);
            }
        }
        if (result.empty()) return nullptr;
        const auto json = result.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        return ByteArray(env, {reinterpret_cast<const u8*>(json.data()), json.size()});
    } catch (...) {
        return nullptr;
    }
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMapTile(JNIEnv* env, jclass, jstring area) {
    if (!area) return nullptr;
    const char* chars = env->GetStringUTFChars(area, nullptr);
    if (!chars) return nullptr;
    const std::string name(chars);
    env->ReleaseStringUTFChars(area, chars);
    const auto code = name.substr(0, name.find('_'));
    if (code.size() < 2 || code.size() > 3 || name.size() > 128 ||
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos) {
        return nullptr;
    }
    try {
        const std::string path = "gcd/map_" + code;
        const auto layout = PromptPacks::ReadGameResource(path + ".gcdm");
        const auto data = PromptPacks::ReadGameResource(path + ".gcdv");
        if (!layout || !data) return nullptr;
        const auto tile = FindMapTile(*layout, *data, name);
        if (!tile) return nullptr;
        std::vector<u8> png(sizeof(tile->bounds));
        std::memcpy(png.data(), tile->bounds.data(), png.size());
        if (!EncodeTexture(tile->gnf, png)) return nullptr;
        return ByteArray(env, png);
    } catch (...) {
        return nullptr;
    }
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeAction(JNIEnv*, jclass, jint action) {
    if (action < 0 || action > static_cast<int>(CompanionAction::MapFindObjective)) return JNI_FALSE;
    const int first_map_action = static_cast<int>(CompanionAction::MapLeft);
    if (action >= first_map_action && Gr2Port::PlayerControl::CompanionMapOpen()) {
        return Gr2Port::PlayerControl::SendCompanionMapAction(
            static_cast<MapAction>(action - first_map_action + 1));
    }
    if (action >= static_cast<int>(CompanionAction::MapCenter) ||
        (action >= first_map_action && !Gr2Port::PlayerControl::NativeMapOpen()) ||
        !Input::GameFunctions::HasObservedStyle() || companion_busy.exchange(true)) {
        return JNI_FALSE;
    }
    auto request = std::make_unique<CompanionAction>(static_cast<CompanionAction>(action));
    if (!SDL_RunOnMainThread(StartCompanionPress, request.get(), false)) {
        companion_busy.store(false);
        return JNI_FALSE;
    }
    request.release();
    return JNI_TRUE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMapDrag(JNIEnv*, jclass, jfloat x, jfloat y,
                                                            jboolean active) {
    return Gr2Port::PlayerControl::DragCompanionMap(x, y, active);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMapTap(JNIEnv*, jclass, jfloat x, jfloat y,
                                                           jfloat radius) {
    return Gr2Port::PlayerControl::TapCompanionMap(x, y, radius);
}

extern "C" JNIEXPORT jlong JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeRequestMissionWaypoint(JNIEnv* env, jclass,
                                                                          jstring mission, jboolean clear) {
    if (!mission) return 0;
    const char* code = env->GetStringUTFChars(mission, nullptr);
    if (!code) return 0;
    std::string id(code);
    env->ReleaseStringUTFChars(mission, code);
    return static_cast<jlong>(Gr2Port::PlayerControl::RequestMissionWaypoint(std::move(id), clear));
}

extern "C" JNIEXPORT jint JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMissionWaypointResult(JNIEnv*, jclass, jlong request) {
    return Gr2Port::PlayerControl::MissionWaypointResult(static_cast<u64>(request));
}

extern "C" JNIEXPORT jlong JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeRequestPreview(JNIEnv*, jclass) {
    return Input::GameFunctions::HasObservedStyle() ? Gr2Port::Screenshot::RequestPreview() : 0;
}

extern "C" JNIEXPORT void JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeSetMapRequested(JNIEnv*, jclass, jboolean requested) {
    Gr2Port::PlayerControl::SetCompanionMapRequested(requested);
}

extern "C" JNIEXPORT jlong JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeRequestMapFrame(JNIEnv*, jclass) {
    if (Gr2Port::PlayerControl::CompanionMapOpen()) return Gr2Port::Screenshot::RequestMapPreview();
    return Gr2Port::PlayerControl::NativeMapOpen() ? Gr2Port::Screenshot::RequestPreview() : 0;
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeMapFrame(JNIEnv* env, jclass, jlong request) {
    auto frame = Gr2Port::Screenshot::TakePreview(static_cast<u64>(request));
    if (!frame || (!Gr2Port::PlayerControl::CompanionMapOpen() &&
                   !Gr2Port::PlayerControl::NativeMapOpen())) return nullptr;
    const size_t count = frame->rgba.size();
    if (!frame->width || !frame->height || count != u64{frame->width} * frame->height * 4 ||
        count > 64 * 1024 * 1024) return nullptr;
    for (size_t i = 3; i < count; i += 4) frame->rgba[i] = 255;
    const std::array<u32, 2> extent{frame->width, frame->height};
    auto data = env->NewByteArray(static_cast<jsize>(sizeof(extent) + count));
    if (data) {
        env->SetByteArrayRegion(data, 0, sizeof(extent),
                                reinterpret_cast<const jbyte*>(extent.data()));
        env->SetByteArrayRegion(data, sizeof(extent), static_cast<jsize>(count),
                                reinterpret_cast<const jbyte*>(frame->rgba.data()));
    }
    return data;
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_org_gr2port_android_CompanionPresentation_nativePreview(JNIEnv* env, jclass, jlong request) {
    auto frame = Gr2Port::Screenshot::TakePreview(static_cast<u64>(request));
    if (!frame) return nullptr;
    for (size_t i = 3; i < frame->rgba.size(); i += 4) {
        frame->rgba[i] = 255;
    }
    std::vector<u8> png;
    stbi_write_png_to_func(
        [](void* context, void* data, int size) {
            auto& output = *static_cast<std::vector<u8>*>(context);
            auto* bytes = static_cast<const u8*>(data);
            output.insert(output.end(), bytes, bytes + size);
        },
        &png, static_cast<int>(frame->width), static_cast<int>(frame->height), 4,
        frame->rgba.data(), static_cast<int>(frame->width * 4));
    if (png.empty()) return nullptr;
    auto data = env->NewByteArray(static_cast<jsize>(png.size()));
    if (data) env->SetByteArrayRegion(data, 0, static_cast<jsize>(png.size()),
                                    reinterpret_cast<const jbyte*>(png.data()));
    return data;
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_org_gr2port_android_CompanionPresentation_nativeTrophies(JNIEnv* env, jclass) {
    if (!Input::GameFunctions::HasObservedStyle()) return nullptr;
    try {
        auto result = nlohmann::json::array();
        for (const auto& list : Gr2Port::Trophies::Read(Gr2Port::Language::Current())) {
            for (const auto& trophy : list.trophies) {
                result.push_back({
                    {"name", trophy.hidden && !trophy.earned ? "Hidden trophy" : trophy.name},
                    {"detail", trophy.hidden && !trophy.earned ? "" : trophy.detail},
                    {"grade", std::string(1, trophy.grade)},
                    {"earned", trophy.earned}
                });
            }
        }
        const auto json = result.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        auto data = env->NewByteArray(static_cast<jsize>(json.size()));
        if (data) env->SetByteArrayRegion(data, 0, static_cast<jsize>(json.size()),
                                        reinterpret_cast<const jbyte*>(json.data()));
        return data;
    } catch (...) {
        return nullptr;
    }
}
