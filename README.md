<!--
SPDX-FileCopyrightText: 2026 GR2port Android contributors
SPDX-License-Identifier: GPL-2.0-or-later
-->

# GR2port for Android

*Gravity Rush 2* on ARM64 Android, with a Vulkan renderer, handheld graphics presets, and built-in support for the AYN Thor's lower screen.

[![Add to Obtainium](https://img.shields.io/badge/Add%20to-Obtainium-2563eb)](https://apps.obtainium.imranr.dev/redirect?r=obtainium%3A%2F%2Fadd%2Fhttps%3A%2F%2Fgithub.com%2Fgabew100%2FGR2port-android)

[Install and launch](#install-and-launch) · [Build the APK](#build-the-debug-apk)

![Kat stands on cracked orange ground beneath a luminous sphere in Episode 19](docs/screenshots/thor-episode-19.png)

*Episode 19 running on the AYN Thor.*

## Features

- **FPKG import.** Select your own base game and matching v1.11 update in the Android launcher. GR2port extracts and validates both packages.
- **Graphics settings before you play.** Pick a mobile preset, change resolution and detail, or turn on the FPS counter from the launcher. The title and in-game System menus also offer graphics settings.
- **Adaptive resolution and Snapdragon GSR 2.** Choose between extra headroom in crowded scenes and higher detail. Experimental 2× frame generation is available with a 30 FPS cap and a 60 Hz SDR display.
- **Gamepad, touchscreen and motion controls.** Play with the Thor's built-in controller in Xbox mode, connect a gamepad, or use the on-screen controller. GR2port can use the device's gyro and accelerometer when the controller has no gyro. [Controls](#controls)
- **Second Screen Companion.** Use the Thor's lower display for the interactive map, mission tracker, gear and camera. The companion is on by default. During gameplay, tap the top screen with four fingers or use **Graphics Settings → Graphics → Second Screen Companion** to toggle it. [Companion preview](#ayn-thor-second-screen-companion)

FEXCore runs the game's x86-64 code on ARM64. Android shares the native Vulkan renderer with the Windows and Linux port. [Desktop GR2port](https://github.com/junminlee2004/GR2port)

## Screenshots

<p>
  <img width="49%" src="docs/screenshots/thor-episode-16.png" alt="Kat on a rooftop platform overlooking the city in Episode 16">
  <img width="49%" src="docs/screenshots/thor-episode-26.png" alt="Kat faces a towering enemy under a red sky in Episode 26">
</p>

<p>
  <img width="49%" src="docs/screenshots/thor-episode-09.jpg" alt="Gameplay in Episode 9 on the AYN Thor">
  <img width="49%" src="docs/screenshots/thor-episode-24.jpg" alt="Gameplay in Episode 24 on the AYN Thor">
</p>

*Gameplay captures from Episodes 16, 26, 9 and 24 on the AYN Thor. Gravity Rush 2 imagery © Sony Interactive Entertainment LLC. The project GPL license covers the code.*

### AYN Thor Second Screen Companion

<p>
  <img width="49%" src="docs/screenshots/thor-companion-map.png" alt="Second Screen Companion Map tab">
  <img width="49%" src="docs/screenshots/thor-companion-missions.png" alt="Second Screen Companion Missions tab">
</p>
<p>
  <img width="49%" src="docs/screenshots/thor-companion-gear.png" alt="Second Screen Companion Gear tab">
  <img width="49%" src="docs/screenshots/thor-companion-camera.png" alt="Second Screen Companion Camera tab">
</p>

*Android layout-test captures with simulated game data. [Companion test status](plan.md#thor-second-screen-companion)*

- **Map.** Browse the district or world map, drag and pinch to zoom, center on Kat, and tap map markers to set a waypoint on the gameplay HUD.
- **Missions.** View current and available missions, track checkpoints, set or clear a waypoint, and use Find Objective.
- **Gear.** View equipped talismans and Power Up skill levels.
- **Camera.** Preview the camera and access photo mode, the viewfinder, screenshots and the picture roll on the top screen.

All four tabs show health, gravity, special attack and gem counts during gameplay.

## Requirements

- An `arm64-v8a` device running Android 13 (API 33) or newer, with a Vulkan 1.3 driver.
- Your own PS4 base game and matching **v1.11 update**, either as repacked PS4 packages (FPKGs) or as extracted folders for developer staging. Official encrypted PlayStation packages are unsupported.
- About 28 GB (26 GiB) of free storage for the extracted base game and update, plus space for your original packages if you keep them on the device. Some Android file providers also require temporary space for a copy of the package being imported.

We tested gameplay on the AYN Thor (Android 13, Snapdragon 8 Gen 2, Adreno 740) with bundled Mesa Turnip. The bundled driver also recognizes GPUs such as the Adreno 750 and 830, where GR2port gameplay remains unverified. [Port plan and device results](plan.md) · [GPU driver guide](android/README.md#drive-the-ayn-thor-from-adb)

## Install and launch

1. Install the APK on your Android device and open **GR2port**.
2. Select your Gravity Rush 2 base game FPKG and the matching **v1.11 update** FPKG, then press **Install game**. After extraction and validation, the launcher shows **Play**.
3. If you want to tune the game before starting, open **Graphics Settings** and press **Save** when done. Press **Play** to start.

You can also stage an extracted base game and update using ADB and the Python staging script. [Android build guide](android/README.md)

## Controls

With no physical gamepad connected, the game displays a translucent touchscreen controller with both analog sticks, L3/R3, directional and face buttons, shoulder buttons, triggers, Options and a two-finger touchpad. Multi-touch lets you move the sticks while holding other buttons.

When a connected gamepad has no built-in touchpad, the gameplay touchscreen acts as the PS4 touchpad. Tap to click, hold for a sustained click, or swipe for touch gestures. With Type A controls, swipe up to switch to Lunar style or down to switch to Jupiter style after unlocking them. On the Thor, use the top screen for these gestures. A four-finger tap toggles the companion. With the touchscreen controller visible, tap outside its buttons for that shortcut.

## Mobile graphics presets

All three mobile presets cap game rendering at 30 FPS, use Snapdragon GSR 2 for upscaling, and leave Frame Generation off. For changes made inside the game, choose **Restart Now** when prompted.

| Preset | Internal resolution | Output |
| --- | --- | --- |
| Mobile Balanced (default for new configurations) | Adaptive 480p to 720p | 720p |
| Mobile Performance | Fixed 480p | 720p |
| Mobile Quality | Adaptive 720p to 1080p | 1080p |

![Graphics Settings on the AYN Thor](docs/screenshots/thor-graphics-settings.jpg)

You can also adjust render resolution, adaptive resolution, environment detail, shadows, upscale sharpening and the FPS cap. Experimental 2× Frame Generation works with a 30 FPS cap and a 60 Hz SDR display. The game requests a 60 Hz mode at the current display resolution when available. Frame Generation is off by default and requires a restart.

**FPS Counter** shows the rendered frame rate in the upper-right corner. With frame generation enabled, it also shows the total rate of frames presented. [Android graphics settings guide](android/README.md#drive-the-ayn-thor-from-adb)

## Build the debug APK

Clone the Android fork's `main` branch and initialize its pinned submodules.

```sh
git clone --recurse-submodules https://github.com/gabew100/GR2port-android.git
cd GR2port-android
```

The build uses CMake, Ninja, Android NDK r30, JDK 17, Android SDK Platform 36, Build Tools 36.0.0, and Python 3 for packaging. The build guide covers the host tools, Android FFmpeg and FEXCore builds, the ARM64 package extractor, and both Turnip and system Vulkan driver packaging. [Android build guide](android/README.md)

## Contributing

Include the commit or APK build, device model, Android version, Vulkan driver, and steps to reproduce when reporting a problem. Keep game dumps, saves, and signing material out of Git. Use the Android build guide for smoke tests and benchmark commands. [Repository instructions](AGENTS.md) | [Upstream sync guide](docs/upstream.md)

## Credits and licenses

- Junmin Lee and the desktop GR2port contributors developed the port and Vulkan renderer used here. The desktop project credits shadPS4 and GR2fork for its codebase and research tools. [Desktop GR2port and controls](https://github.com/junminlee2004/GR2port) · [shadPS4](https://github.com/shadps4-emu/shadps4) · [GR2fork](https://github.com/junminlee2004/GR2fork)
- FEXCore runs the game's x86-64 code on ARM64. Uncharted Android supplied the Android build patches, and shadPS4 ARM64 supplied the reference FEXCore smoke test. [FEX](https://github.com/FEX-Emu/FEX) · [Uncharted Android](https://github.com/revvv991/uncharted-android) · [shadPS4 ARM64](https://github.com/zenithblue-oss/shadps4-arm64)
- The Android build uses SDL and FFmpeg. Turnip builds use Mesa's Vulkan driver and libadrenotools to load it. [SDL](https://www.libsdl.org/) · [FFmpeg](https://ffmpeg.org/) · [Mesa](https://mesa3d.org/) · [libadrenotools](https://github.com/bylaws/libadrenotools)
- The FPKG importer uses ps4-pkg-tool. Its byte-progress and 64-bit offset changes are based on Bloodborne-Android's package tool patch. [ps4-pkg-tool](https://github.com/xXJSONDeruloXx/ps4-pkg-tools) · [Bloodborne-Android](https://github.com/ducvd89/Bloodborne-Android) · [Package tool notice](android/app/ps4-pkg-tool-license.txt)
- The Snapdragon GSR 2 shaders are adapted from Qualcomm Innovation Center's reference implementation. [Snapdragon GSR](https://github.com/SnapdragonStudios/snapdragon-gsr) · [GSR 2 license](android/app/gsr2-license.txt)

GR2port is licensed under GPL-2.0-or-later. [License](LICENSE)
