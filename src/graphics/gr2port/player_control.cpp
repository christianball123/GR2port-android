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
#include <vector>
#include <nlohmann/json.hpp>
#include "core/memory.h"
#endif

#include "common/logging/log.h"
#include "input/game_functions.h"

#include "graphics/gr2port/hooks.h"
#include "graphics/gr2port/player_control.h"
#include "graphics/gr2port/settings.h"

namespace Gr2Port::PlayerControl {

namespace {

// void FUN_008f6430(controls, ...): the player's controls, once a frame.
constexpr Hooks::Entry Controls{0x8f6430, 6, Hooks::FramePrologue};

// The Controls option's control type, an int, 0 to 4 for Type A to Type E.
constexpr VAddr ControlType = 0x1f2cab8;

// The player's gravity style in the controls, a u32: 0 Normal, 1 Lunar, 2 Jupiter.
constexpr u64 StyleOffset = 0x5548;

VAddr g_base = 0;
std::atomic<u32> g_kept_type{0};

#ifdef __ANDROID__
using Clock = std::chrono::steady_clock;
std::mutex metrics_mutex;
Metrics metrics;
Clock::time_point sampled_at;
Clock::time_point journal_sampled_at;
std::string journal;
std::atomic<bool> companion_active{false};

template <typename T>
bool ReadGuest(VAddr address, T& result) {
    auto* memory = Core::Memory::Instance();
    if (!address || !memory || !memory->IsValidMapping(address)) return false;
    void* end = nullptr;
    u32 protection = 0;
    if (memory->QueryProtection(address, nullptr, &end, &protection) != 0 ||
        !(protection & static_cast<u32>(Core::MemoryProt::CpuRead)) ||
        reinterpret_cast<VAddr>(end) - address < sizeof(T)) return false;
    std::memcpy(&result, reinterpret_cast<const void*>(address), sizeof(T));
    return true;
}

template <typename T>
bool ReadGlobal(VAddr address, T& result) {
    return ReadGuest(g_base + address - Hooks::CodeBase, result);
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

VAddr DatabaseValue(VAddr table, std::string_view name) {
    VAddr storage = 0, head = 0, node = 0;
    if (!HasTag(table, 0) || !ReadGuest(table + 0x28, storage) || !storage ||
        !ReadGuest(storage + 8, head) || !head || !ReadGuest(head + 8, node)) return 0;
    const u32 key = DatabaseKey(name);
    for (int depth = 0; node && node != head && depth < 64; ++depth) {
        u8 sentinel = 0;
        u32 candidate = 0;
        if (!ReadGuest(node + 0x19, sentinel) || sentinel ||
            !ReadGuest(node + 0x20, candidate)) return 0;
        if (candidate == key) {
            VAddr value = 0;
            return ReadGuest(node + 0x28, value) ? value : 0;
        }
        if (!ReadGuest(node + (key < candidate ? 0 : 0x10), node)) return 0;
    }
    return 0;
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
bool VisitDatabase(VAddr table, Visitor visitor, size_t limit) {
    VAddr storage = 0, head = 0, root = 0;
    if (!HasTag(table, 0) || !ReadGuest(table + 0x28, storage) || !storage ||
        !ReadGuest(storage + 8, head) || !head || !ReadGuest(head + 8, root)) return false;
    std::vector<VAddr> pending{root};
    size_t visited = 0;
    while (!pending.empty()) {
        const VAddr address = pending.back();
        pending.pop_back();
        if (address == head) continue;
        DatabaseNode node{};
        if (++visited > limit || !ReadGuest(address, node) || node.sentinel) return false;
        if (!visitor(node.key, node.value)) return false;
        pending.push_back(node.left);
        pending.push_back(node.right);
    }
    return true;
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

std::string SampleJournal() {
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
    for (const char* key : {"CurrentEpisodeNum", "ClearEpisodeNum", "ClearSideNum"}) {
        if (auto value = DatabaseNumber(event, key)) result[key] = *value;
    }
    const VAddr clears = DatabaseValue(saved, "EventClearFlags");
    if (HasTag(clears, 0)) {
        json groups = json::array();
        const auto current = result.value("CurrentMissionName", std::string{});
        const auto current_key = DatabaseKey(current);
        static const auto mission_keys = [] {
            std::unordered_map<u32, std::string> keys;
            for (const char* prefix : {"ep", "eps", "sm", "cm", "dm"}) {
                for (int i = 0; i <= 99; ++i) {
                    char name[8];
                    std::snprintf(name, sizeof(name), "%s%02d", prefix, i);
                    keys.emplace(DatabaseKey(name), name);
                }
            }
            return keys;
        }();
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
    return result.dump();
}

// The game's getEnergy/getEnergyMax Lua bindings read these fields from the active player.
Metrics SampleMetrics(VAddr controls) {
    Metrics result;
    VAddr owner = 0, player = 0;
    u32 scene = 0, owner_scene = 0;
    u16 type = 0;
    if (!ReadGlobal(0x1f30190, owner) || !owner ||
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
        if (ReadGlobal(0x1ec3868, manager) && manager &&
            ReadGuest(manager + 0x348, unavailable) && !unavailable &&
            ReadGuest(manager + 0x330, area) && area) {
            result.area = ReadAreaName(area);
            result.position_valid = !result.area.empty() &&
                AreaPosition(area, position, result.x, result.y, result.z);
            if (ReadGuest(manager + 0x338, background)) {
                result.background = ReadAreaName(background);
                float background_y = 0;
                result.background_position_valid = !result.background.empty() &&
                    AreaPosition(background, position, result.background_x, background_y,
                                 result.background_z);
            }
        }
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
    Core::MemoryManager::GuestCopyScope guest_copy(memory);
    metrics = SampleMetrics(controls);
    sampled_at = now;
    if (now - journal_sampled_at >= std::chrono::seconds(1)) {
        journal = SampleJournal();
        journal_sampled_at = now;
    }
}
#endif

void PS4_SYSV_ABI OnControls(u32, const Hooks::Registers* registers, u64) {
    const u32 type = *reinterpret_cast<const u32*>(g_base + ControlType - Hooks::CodeBase);
    const u32 style = *reinterpret_cast<const u32*>(registers->rdi + StyleOffset);
    if (type >= Input::GameFunctions::TypeCount || style > 2) {
        return;
    }
    Input::GameFunctions::SetGameState(type, static_cast<Input::GameFunctions::Style>(style));
#ifdef __ANDROID__
    if (companion_active.load(std::memory_order_relaxed)) UpdateMetrics(registers->rdi);
#endif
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

Journal ReadJournal() {
    std::lock_guard lock(metrics_mutex);
    return {journal.empty() ? "{}" : journal,
            Clock::now() - journal_sampled_at <= std::chrono::seconds(3)};
}

void SetCompanionActive(bool active) {
    companion_active.store(active, std::memory_order_relaxed);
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
    return true;
}

} // namespace Gr2Port::PlayerControl
