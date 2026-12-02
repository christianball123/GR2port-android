// SPDX-FileCopyrightText: Copyright 2026 GR2port
// SPDX-License-Identifier: GPL-2.0-or-later

// The local socket between the game and its Second Screen Companion process on Linux (the AYN
// Thor's lower screen under ArmadaOS). A request is a u32 operation, a u32 payload size and the
// payload; the answer is a u32 size and its payload. Numbers are little-endian, as on the Thor.

#pragma once

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>
#include <sys/socket.h>
#include <unistd.h>

namespace Gr2Port::CompanionLink {

constexpr const char* CompanionOption = "--thor-companion";
// Larger than the biggest map frame (64 MiB of pixels) plus its header.
constexpr std::uint32_t MaxMessage = 72u * 1024 * 1024;

enum class Op : std::uint32_t {
    Enabled = 1,
    State,
    Metrics,
    Journal,
    SetActive,
    MenuArt,
    TalismanText,
    MissionText,
    MapTile,
    Action,
    MapDrag,
    MapTap,
    RequestMissionWaypoint,
    MissionWaypointResult,
    RequestPreview,
    SetMapRequested,
    RequestMapFrame,
    MapFrame,
    Preview,
};

inline bool WriteAll(int fd, const void* data, size_t size) {
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    while (size > 0) {
        const ssize_t written = ::send(fd, bytes, size, MSG_NOSIGNAL);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return false;
        bytes += written;
        size -= static_cast<size_t>(written);
    }
    return true;
}

inline bool ReadAll(int fd, void* data, size_t size) {
    auto* bytes = static_cast<std::uint8_t*>(data);
    while (size > 0) {
        const ssize_t got = ::recv(fd, bytes, size, 0);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) return false;
        bytes += got;
        size -= static_cast<size_t>(got);
    }
    return true;
}

// Builds and reads payloads.
class Writer {
public:
    template <typename T>
    Writer& Put(T value) {
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(&value);
        data.insert(data.end(), bytes, bytes + sizeof(T));
        return *this;
    }
    Writer& PutBytes(std::string_view bytes) {
        Put(static_cast<std::uint32_t>(bytes.size()));
        data.insert(data.end(), bytes.begin(), bytes.end());
        return *this;
    }
    Writer& PutBytes(const std::vector<std::uint8_t>& bytes) {
        return PutBytes(std::string_view{reinterpret_cast<const char*>(bytes.data()), bytes.size()});
    }
    std::vector<std::uint8_t> data;
};

class Reader {
public:
    explicit Reader(const std::vector<std::uint8_t>& source) : data{source} {}
    template <typename T>
    T Get() {
        T value{};
        if (data.size() - offset >= sizeof(T)) {
            std::memcpy(&value, data.data() + offset, sizeof(T));
            offset += sizeof(T);
        } else {
            offset = data.size();
            failed = true;
        }
        return value;
    }
    std::vector<std::uint8_t> GetBytes() {
        const auto size = Get<std::uint32_t>();
        if (failed || size > data.size() - offset) {
            failed = true;
            offset = data.size();
            return {};
        }
        std::vector<std::uint8_t> bytes(data.begin() + offset, data.begin() + offset + size);
        offset += size;
        return bytes;
    }
    std::string GetString() {
        const auto bytes = GetBytes();
        return {bytes.begin(), bytes.end()};
    }
    bool Failed() const {
        return failed;
    }

private:
    const std::vector<std::uint8_t>& data;
    size_t offset = 0;
    bool failed = false;
};

} // namespace Gr2Port::CompanionLink
