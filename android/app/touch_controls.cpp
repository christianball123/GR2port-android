// SPDX-FileCopyrightText: 2026 GR2port Android contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <SDL3/SDL_init.h>
#include <jni.h>
#include "common/singleton.h"
#include "input/controller.h"
#include "touch_controls.h"

namespace {

using Button = Libraries::Pad::OrbisPadButtonDataOffset;
using Input::Axis;

// The indices match TouchControls.java. Stick and touch coordinates are unsigned bytes.
constexpr std::array buttons{Button::L3, Button::R3, Button::Options, Button::Up,
                             Button::Right, Button::Down, Button::Left, Button::L2,
                             Button::R2, Button::L1, Button::R1, Button::Triangle,
                             Button::Circle, Button::Cross, Button::Square, Button::TouchPad};
constexpr int touch_click = 15;
constexpr int left_stick = 16;
constexpr int right_stick = 17;
constexpr int first_touch = 18;
std::atomic<bool> physical_controller_present{};
std::atomic<bool> physical_controller_needs_touchpad{};

struct ControlInput {
    int control;
    int x;
    int y;
    bool down;
    bool touchpad_only;
};

void SDLCALL ApplyInput(void* userdata) {
    const std::unique_ptr<ControlInput> input(static_cast<ControlInput*>(userdata));
    auto* player = (*Common::Singleton<Input::GameControllers>::Instance())[0];
    SDL_Gamepad* pad = player->m_sdl_gamepad;
    if (!player->ReadState().connected || (pad != nullptr) != input->touchpad_only) {
        return;
    }
    const auto [control, x, y, down, touchpad_only] = *input;
    if (touchpad_only && SDL_GetNumGamepadTouchpads(pad) != 0) return;
    if (control < static_cast<int>(buttons.size())) {
        const auto button = buttons[control];
        if (button == Button::L2 || button == Button::R2) {
            player->Axis(button == Button::L2 ? Axis::TriggerLeft : Axis::TriggerRight,
                         down ? 255 : 0, false);
        }
        player->Button(button, down);
    } else if (control == left_stick || control == right_stick) {
        player->Axis(control == left_stick ? Axis::LeftX : Axis::RightX, down ? x : 128, false);
        player->Axis(control == left_stick ? Axis::LeftY : Axis::RightY, down ? y : 128, false);
    } else {
        player->SetTouchpadState(control - first_touch, down, x / 255.0f, y / 255.0f);
    }
}

} // namespace

void AndroidTouchControls::SetPhysicalControllerPresent(bool present, bool needs_touchpad) {
    physical_controller_present.store(present, std::memory_order_relaxed);
    physical_controller_needs_touchpad.store(needs_touchpad, std::memory_order_relaxed);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_gr2port_android_GameActivity_nativePhysicalControllerNeedsTouchpad(JNIEnv*, jclass) {
    return physical_controller_needs_touchpad.load(std::memory_order_relaxed);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_gr2port_android_GameActivity_nativePhysicalControllerPresent(JNIEnv*, jclass) {
    return physical_controller_present.load(std::memory_order_relaxed);
}

extern "C" JNIEXPORT void JNICALL
Java_org_gr2port_android_TouchControls_nativeInput(JNIEnv*, jclass, jint control, jint x, jint y,
                                                 jboolean down, jboolean touchpad_only) {
    if (control < 0 || control > first_touch + 1 ||
        (touchpad_only && control < first_touch && control != touch_click) ||
        !SDL_WasInit(SDL_INIT_GAMEPAD)) {
        return;
    }
    auto input = std::make_unique<ControlInput>(ControlInput{
        control, std::clamp<int>(x, 0, 255), std::clamp<int>(y, 0, 255), down != JNI_FALSE,
        touchpad_only != JNI_FALSE});
    if (SDL_RunOnMainThread(ApplyInput, input.get(), false)) {
        input.release();
    }
}
