// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <array>
#include <chrono>
#include <cmath>
#include <numbers>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_video.h>
#include <SDL3/SDL_timer.h>
#include <android/log.h>

#include "android/app/renderer_smoke.h"
#include "common/logging/log.h"
#include "common/path_util.h"
#include "core/emulator_settings.h"
#include "core/libraries/audio/audioout.h"
#include "core/libraries/kernel/time.h"
#include "graphics/gr2port/device.h"

namespace Gr2Port::Android {

int RunRendererSmoke() {
    constexpr const char* Tag = "GR2portSmoke";
    const auto user_path = Common::FS::GetUserPath(Common::FS::PathType::UserDir).string();
    __android_log_print(ANDROID_LOG_INFO, Tag, "GR2_APP_ENTRY user=%s", user_path.c_str());
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        __android_log_print(ANDROID_LOG_ERROR, Tag, "SDL video: %s", SDL_GetError());
        return 1;
    }
    SDL_Window* window = SDL_CreateWindow("GR2port", 960, 540,
                                          SDL_WINDOW_VULKAN | SDL_WINDOW_FULLSCREEN);
    if (!window) {
        __android_log_print(ANDROID_LOG_ERROR, Tag, "SDL window: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    Device d{};
    const bool ready = CreateDevice(window, d);
    if (ready) {
        const auto driver = d.gpu.getProperties2<vk::PhysicalDeviceProperties2,
                                                  vk::PhysicalDeviceDriverProperties>(d.dispatch)
                                .get<vk::PhysicalDeviceDriverProperties>();
        __android_log_print(ANDROID_LOG_INFO, Tag, "GR2_RENDERER_DEVICE_OK driver=%s (%s)",
                            driver.driverName.data(), driver.driverInfo.data());
    } else {
        __android_log_print(ANDROID_LOG_ERROR, Tag, "GR2_RENDERER_DEVICE_FAILED (see log.txt)");
    }
    if (d.device) {
        if (d.pipeline_cache) {
            d.device.destroyPipelineCache(d.pipeline_cache, nullptr, d.dispatch);
        }
        d.device.destroy(nullptr, d.dispatch);
    }
    if (d.surface) {
        d.instance.destroySurfaceKHR(d.surface, nullptr, d.dispatch);
    }
    if (d.instance) {
        d.instance.destroy(nullptr, d.dispatch);
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
    return ready ? 0 : 1;
}

int RunAudioSmoke() {
    using namespace Libraries::AudioOut;
    constexpr const char* Tag = "GR2portSmoke";
    constexpr u32 frames = 256;
    constexpr u32 rate = 48000;
    constexpr u32 blocks = 1152;
    // This audio-only diagnostic must run even if the Activity is obscured by the lock screen.
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "0");
    if (!SDL_Init(SDL_INIT_AUDIO | SDL_INIT_EVENTS)) {
        __android_log_print(ANDROID_LOG_ERROR, Tag, "GR2_AUDIO_SMOKE_FAILED SDL: %s", SDL_GetError());
        return 1;
    }
    Libraries::Kernel::InitializeTime();
    EmulatorSettings.SetAudioBackend(AudioBackend::SDL);
    EmulatorSettings.SetSDLMainOutputDevice("Default Device");
    EmulatorSettings.SetSDLPadSpkOutputDevice("Default Device");
    EmulatorSettings.SetVolumeSlider(100);

    const std::array types{OrbisAudioOutPort::Main, OrbisAudioOutPort::Bgm,
                           OrbisAudioOutPort::Audio3d, OrbisAudioOutPort::PadSpk};
    const std::array formats{OrbisAudioOutParamFormat::Float_8CH,
                             OrbisAudioOutParamFormat::Float_8CH,
                             OrbisAudioOutParamFormat::S16Stereo,
                             OrbisAudioOutParamFormat::FloatMono};
    std::array<float, frames * 8> main{}, bgm{};
    std::array<s16, frames * 2> spatial{};
    std::array<float, frames> pad{};
    std::array<OrbisAudioOutOutputParam, 4> ports{{
        {-1, main.data()}, {-1, bgm.data()}, {-1, spatial.data()}, {-1, pad.data()}}};

    bool passed = sceAudioOutInit() == 0;
    for (size_t i = 0; passed && i < ports.size(); ++i) {
        OrbisAudioOutParamExtendedInformation format{};
        format.data_format.Assign(formats[i]);
        ports[i].handle = sceAudioOutOpen(Libraries::UserService::ORBIS_USER_SERVICE_USER_ID_SYSTEM,
                                          types[i], 0, frames, rate, format);
        passed = ports[i].handle >= 0;
        if (!passed) {
            __android_log_print(ANDROID_LOG_ERROR, Tag, "Audio port %zu open failed: %#x", i,
                                static_cast<unsigned>(ports[i].handle));
        }
    }

    SDL_PumpEvents();
    LOG_INFO(Lib_AudioOut, "Android audio smoke: starting {} blocks", blocks);
    const auto start = std::chrono::steady_clock::now();
    for (u32 block = 0; passed && block < blocks; ++block) {
        for (u32 frame = 0; frame < frames; ++frame) {
            const double seconds = static_cast<double>(block * frames + frame) / rate;
            const auto tone = [seconds](double frequency) {
                return static_cast<float>(0.025 * std::sin(2 * std::numbers::pi * frequency * seconds));
            };
            for (u32 ch = 0; ch < 8; ++ch) {
                main[frame * 8 + ch] = tone(220 + 35 * ch);
                bgm[frame * 8 + ch] = tone(520 + 35 * ch);
            }
            spatial[frame * 2] = static_cast<s16>(32767 * tone(880));
            spatial[frame * 2 + 1] = static_cast<s16>(32767 * tone(990));
            pad[frame] = tone(1100);
        }
        const s32 result = sceAudioOutOutputs(ports.data(), static_cast<u32>(ports.size()));
        if (result != frames) {
            __android_log_print(ANDROID_LOG_ERROR, Tag, "Audio block %u failed: %#x", block,
                                static_cast<unsigned>(result));
            passed = false;
        }
        if ((block + 1) % 256 == 0) {
            LOG_INFO(Lib_AudioOut, "Android audio smoke: {} blocks accepted", block + 1);
        }
    }

    const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start);
    SDL_Delay(200); // Let the worker submit the final block before checking and closing ports.
    for (const auto& port : ports) {
        if (port.handle < 0) {
            continue;
        }
        const u64 submitted = GetAndroidSubmittedBlocks(port.handle);
        u64 last_output = 0;
        const bool port_passed = submitted == blocks &&
                                 sceAudioOutGetLastOutputTime(port.handle, &last_output) == 0 &&
                                 last_output != 0;
        LOG_INFO(Lib_AudioOut, "Android audio smoke: port {:#x}, {}/{} SDL blocks, last={} us",
                 port.handle, submitted, blocks, last_output);
        __android_log_print(ANDROID_LOG_INFO, Tag, "Audio port %#x: %llu/%u SDL blocks, last=%llu us",
                            static_cast<unsigned>(port.handle), static_cast<unsigned long long>(submitted),
                            blocks, static_cast<unsigned long long>(last_output));
        passed = sceAudioOutClose(port.handle) == 0 && port_passed && passed;
    }
    SDL_Quit();
    const double expected = static_cast<double>(blocks * frames) / rate;
    passed = passed && elapsed.count() >= expected * 0.9 && elapsed.count() <= expected * 2.0;
    LOG_INFO(Lib_AudioOut, "{} elapsed={:.3f}s expected={:.3f}s",
             passed ? "GR2_AUDIO_SMOKE_OK" : "GR2_AUDIO_SMOKE_FAILED", elapsed.count(), expected);
    __android_log_print(passed ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, Tag,
                        "%s elapsed=%.3fs expected=%.3fs", passed ? "GR2_AUDIO_SMOKE_OK" :
                        "GR2_AUDIO_SMOKE_FAILED", elapsed.count(), expected);
    return passed ? 0 : 1;
}

} // namespace Gr2Port::Android
