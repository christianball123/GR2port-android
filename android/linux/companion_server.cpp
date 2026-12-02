// SPDX-FileCopyrightText: Copyright 2026 GR2port
// SPDX-License-Identifier: GPL-2.0-or-later

#include "companion_server.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../app/companion_data.h"
#include "common/logging/log.h"
#include "common/path_util.h"
#include "companion_protocol.h"

extern char** environ;

namespace Gr2Port::CompanionServer {

namespace {

namespace Data = Gr2Port::Companion;
using namespace Gr2Port::CompanionLink;
using Clock = std::chrono::steady_clock;

constexpr const char* ArmadaRunBottom = "/usr/bin/armada-run-bottom";

std::atomic<bool> running{false};
std::atomic<int> clients{0};
int listen_fd = -1;
std::string socket_path;
std::string executable_path;
std::thread accept_thread;
std::thread monitor_thread;
std::mutex client_mutex;
std::vector<int> client_fds;

std::vector<std::uint8_t> Handle(Op op, const std::vector<std::uint8_t>& payload) {
    Reader in{payload};
    Writer out;
    switch (op) {
    case Op::Enabled:
        out.Put<std::uint8_t>(Data::Enabled());
        break;
    case Op::State:
        out.Put<std::int32_t>(Data::State());
        break;
    case Op::Metrics:
        out.PutBytes(Data::Metrics());
        break;
    case Op::Journal:
        out.PutBytes(Data::Journal());
        break;
    case Op::SetActive:
        Data::SetActive(in.Get<std::uint8_t>() != 0);
        break;
    case Op::MenuArt: {
        const auto art = Data::MenuArt();
        out.Put<std::uint8_t>(art.has_value());
        out.Put<std::uint32_t>(art ? static_cast<std::uint32_t>(art->size()) : 0);
        if (art) {
            for (const auto& picture : *art) out.PutBytes(picture);
        }
        break;
    }
    case Op::TalismanText:
        out.PutBytes(Data::TalismanText());
        break;
    case Op::MissionText:
        out.PutBytes(Data::MissionText());
        break;
    case Op::MapTile:
        out.PutBytes(Data::MapTile(in.GetString()));
        break;
    case Op::Action:
        out.Put<std::uint8_t>(Data::Action(in.Get<std::int32_t>()));
        break;
    case Op::MapDrag: {
        const float x = in.Get<float>(), y = in.Get<float>();
        const bool active = in.Get<std::uint8_t>() != 0;
        out.Put<std::uint8_t>(!in.Failed() && Data::MapDrag(x, y, active));
        break;
    }
    case Op::MapTap: {
        const float x = in.Get<float>(), y = in.Get<float>(), radius = in.Get<float>();
        out.Put<std::uint8_t>(!in.Failed() && Data::MapTap(x, y, radius));
        break;
    }
    case Op::RequestMissionWaypoint: {
        const bool clear = in.Get<std::uint8_t>() != 0;
        auto mission = in.GetString();
        out.Put<std::uint64_t>(in.Failed() ? 0 : Data::RequestMissionWaypoint(std::move(mission), clear));
        break;
    }
    case Op::MissionWaypointResult:
        out.Put<std::int32_t>(Data::MissionWaypointResult(in.Get<std::uint64_t>()));
        break;
    case Op::RequestPreview:
        out.Put<std::uint64_t>(Data::RequestPreview());
        break;
    case Op::SetMapRequested:
        Data::SetMapRequested(in.Get<std::uint8_t>() != 0);
        break;
    case Op::RequestMapFrame:
        out.Put<std::uint64_t>(Data::RequestMapFrame());
        break;
    case Op::MapFrame:
        out.PutBytes(Data::MapFrame(in.Get<std::uint64_t>()));
        break;
    case Op::Preview:
        out.PutBytes(Data::Preview(in.Get<std::uint64_t>()));
        break;
    }
    return std::move(out.data);
}

void Serve(int fd) {
    clients.fetch_add(1);
    for (;;) {
        std::uint32_t header[2];
        if (!ReadAll(fd, header, sizeof(header)) || header[1] > MaxMessage) break;
        std::vector<std::uint8_t> payload(header[1]);
        if (!ReadAll(fd, payload.data(), payload.size())) break;
        std::vector<std::uint8_t> answer;
        try {
            answer = Handle(static_cast<Op>(header[0]), payload);
        } catch (...) {
            answer.clear();
        }
        const auto size = static_cast<std::uint32_t>(answer.size());
        if (!WriteAll(fd, &size, sizeof(size)) || !WriteAll(fd, answer.data(), answer.size())) break;
    }
    {
        std::scoped_lock lock(client_mutex);
        std::erase(client_fds, fd);
    }
    ::close(fd);
    // The companion closed or crashed: the game stops preparing its map and previews.
    if (clients.fetch_sub(1) == 1) {
        Data::SetMapRequested(false);
        Data::SetActive(false);
    }
}

void AcceptLoop() {
    while (running.load()) {
        const int fd = ::accept4(listen_fd, nullptr, nullptr, SOCK_CLOEXEC);
        if (fd < 0) {
            if (errno == EINTR) continue;
            if (!running.load()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }
        {
            std::scoped_lock lock(client_mutex);
            client_fds.push_back(fd);
        }
        std::thread(Serve, fd).detach();
    }
}

bool Disabled() {
    const char* value = std::getenv("GR2PORT_COMPANION");
    return value && (std::strcmp(value, "off") == 0 || std::strcmp(value, "0") == 0 ||
                     std::strcmp(value, "false") == 0);
}

pid_t Launch() {
    const bool armada = ::access(ArmadaRunBottom, X_OK) == 0;
    std::vector<std::string> args;
    if (armada) {
        // ArmadaOS starts the command on the lower screen's display.
        args = {ArmadaRunBottom, "--"};
    }
    args.insert(args.end(), {executable_path, CompanionOption, socket_path});
    std::vector<char*> argv;
    for (auto& arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);

    // The Steam overlay's preload is no use to the companion.
    std::vector<std::string> env_storage;
    for (char** entry = environ; entry && *entry; ++entry) {
        if (std::strncmp(*entry, "LD_PRELOAD=", 11) != 0) env_storage.emplace_back(*entry);
    }
    std::vector<char*> envp;
    for (auto& entry : env_storage) envp.push_back(entry.data());
    envp.push_back(nullptr);

    const auto log = (Common::FS::GetUserPath(Common::FS::PathType::LogDir) / "companion.log").string();
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, log.c_str(),
                                     O_WRONLY | O_CREAT | O_TRUNC, 0644);
    posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO);
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSID);
    pid_t pid = -1;
    const int error = posix_spawn(&pid, argv[0], &actions, &attributes, argv.data(), envp.data());
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    if (error != 0) {
        LOG_ERROR(Frontend, "Companion: could not start {}: {}", args[0], std::strerror(error));
        return -1;
    }
    LOG_INFO(Frontend, "Companion: started on the {} (pid {}, log {})",
             armada ? "lower screen through armada-run-bottom" : "second display", pid, log);
    return pid;
}

void Monitor() {
    pid_t helper = -1;
    Clock::time_point started{};
    int quick_exits = 0;
    bool was_enabled = false;
    while (running.load()) {
        if (helper > 0) {
            int status = 0;
            if (::waitpid(helper, &status, WNOHANG) == helper) {
                LOG_INFO(Frontend, "Companion: process {} ended (status {:#x})", helper, status);
                helper = -1;
                quick_exits = Clock::now() - started < std::chrono::seconds(10) ? quick_exits + 1 : 0;
            }
        }
        const bool enabled = Data::Enabled();
        if (enabled && !was_enabled) quick_exits = 0;
        was_enabled = enabled;
        if (enabled && helper < 0 && quick_exits < 3) {
            if (quick_exits > 0) std::this_thread::sleep_for(std::chrono::seconds(2));
            helper = Launch();
            started = Clock::now();
            if (helper < 0) quick_exits = 3;
            else if (quick_exits == 2) {
                LOG_WARNING(Frontend, "Companion: it closed twice at start; this is the last try");
            }
        } else if (!enabled && helper > 0) {
            ::kill(helper, SIGTERM);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    if (helper > 0) {
        ::kill(helper, SIGTERM);
        for (int i = 0; i < 20 && ::waitpid(helper, nullptr, WNOHANG) == 0; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }
}

} // namespace

void Start(const char* executable) {
    if (running.load()) return;
    if (Disabled()) {
        LOG_INFO(Frontend, "Companion: off (GR2PORT_COMPANION)");
        return;
    }
    std::error_code ec;
    const auto self = std::filesystem::read_symlink("/proc/self/exe", ec);
    executable_path = ec ? std::string(executable) : self.string();

    const char* runtime = std::getenv("XDG_RUNTIME_DIR");
    const std::string folder = runtime && *runtime ? runtime : "/tmp";
    socket_path = folder + "/gr2port-companion-" + std::to_string(::getpid()) + ".sock";
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (socket_path.size() >= sizeof(address.sun_path)) {
        LOG_ERROR(Frontend, "Companion: socket path too long: {}", socket_path);
        return;
    }
    std::memcpy(address.sun_path, socket_path.c_str(), socket_path.size() + 1);
    ::unlink(socket_path.c_str());
    listen_fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    const mode_t old_mask = ::umask(0077);
    const bool bound = listen_fd >= 0 &&
                       ::bind(listen_fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0;
    ::umask(old_mask);
    if (!bound || ::listen(listen_fd, 4) != 0) {
        LOG_ERROR(Frontend, "Companion: cannot listen on {}: {}", socket_path, std::strerror(errno));
        if (listen_fd >= 0) ::close(listen_fd);
        listen_fd = -1;
        return;
    }
    running.store(true);
    accept_thread = std::thread(AcceptLoop);
    monitor_thread = std::thread(Monitor);
    std::atexit(Stop);
}

void Stop() {
    if (!running.exchange(false)) return;
    if (listen_fd >= 0) {
        ::shutdown(listen_fd, SHUT_RDWR);
        ::close(listen_fd);
        listen_fd = -1;
    }
    {
        std::scoped_lock lock(client_mutex);
        for (const int fd : client_fds) ::shutdown(fd, SHUT_RDWR);
    }
    if (accept_thread.joinable()) accept_thread.join();
    if (monitor_thread.joinable()) monitor_thread.join();
    ::unlink(socket_path.c_str());
}

} // namespace Gr2Port::CompanionServer
