<!--
SPDX-FileCopyrightText: 2026 GR2port Android contributors
SPDX-License-Identifier: GPL-2.0-or-later
-->

# GR2port for Android

*Gravity Rush 2* on ARM64 Android, with a Vulkan renderer, handheld graphics presets, and built-in support for the AYN Thor's lower screen.

[Install and launch](#install-and-launch) · [Build the APK](#build-the-debug-apk) · [Development status](#development-status)

![Kat stands on cracked orange ground beneath a luminous sphere in Episode 19](docs/screenshots/thor-episode-19.png)

*Episode 19 running on the AYN Thor.*

## Features

- **FPKG import.** Select your own base game and matching v1.11 update in the Android launcher. GR2port extracts and validates both packages.
- **Graphics settings before you play.** Pick a mobile preset, change resolution and detail, or turn on the FPS counter from the launcher. The title and in-game System menus also offer graphics settings.
- **Adaptive resolution and Snapdragon GSR 2.** Choose between extra headroom in crowded scenes and higher detail. Experimental 2× frame generation is available with a 30 FPS cap and a 60 Hz SDR display.
- **Gamepad and motion controls.** Play with the Thor's built-in controller in Xbox mode or connect a gamepad. GR2port can use the device's gyro and accelerometer when the controller has no gyro.
- **Second Screen Companion.** The Thor's lower display can show the map, mission information, and touch shortcuts. The companion is on by default. During gameplay, tap the top screen with four fingers or use **Graphics Settings → Graphics → Second Screen Companion** to toggle it. [Companion preview](#ayn-thor-second-screen-companion)

FEXCore runs the game's x86-64 code on ARM64. Android shares the native Vulkan renderer with the Windows and Linux port. [Desktop GR2port](https://github.com/junminlee2004/GR2port)

## Screenshots

<p>
  <img width="49%" src="docs/screenshots/thor-episode-16.png" alt="Kat on a rooftop platform overlooking the city in Episode 16">
  <img width="49%" src="docs/screenshots/thor-episode-26.png" alt="Kat faces a towering enemy under a red sky in Episode 26">
</p>

*A rooftop view from Episode 16 and a battle from Episode 26, both captured on the AYN Thor. Gravity Rush 2 imagery © Sony Interactive Entertainment LLC. The project GPL license covers the code.*

### AYN Thor Second Screen Companion

![Four companion UI previews showing the map, mission tracker, talisman inventory, and skill upgrades](docs/screenshots/thor-companion-preview.png)

*Design previews with sample values. Clockwise from top left, the tabs show Map, Missions, Power Up, and Talismans.* [Companion test status](plan.md#thor-second-screen-companion)

## Requirements

- An `arm64-v8a` device running Android 13 (API 33) or newer, with a Vulkan 1.3 driver. The Thor with Turnip is the tested configuration.
- Your own PS4 base game and matching **v1.11 update**, either as repacked PS4 packages (FPKGs) or as extracted folders for developer staging. Official encrypted PlayStation packages are unsupported.
- Free storage for the extracted game and update. Some Android file providers also require temporary space for a copy of the package being imported.

## Install and launch

1. Install the APK on your Android device and open **GR2port**.
2. Select your Gravity Rush 2 base game FPKG and the matching **v1.11 update** FPKG, then press **Install game**. After extraction and validation, the launcher shows **Play**.
3. If you want to tune the game before starting, open **Graphics Settings** and press **Save** when done. Press **Play** to start.

You can also stage an extracted base game and update using ADB and the Python staging script. [Android build guide](android/README.md)

## Mobile graphics presets

All three mobile presets cap game rendering at 30 FPS, use Snapdragon GSR 2 for upscaling, and leave Frame Generation off. For changes made inside the game, choose **Restart Now** when prompted.

| Preset | Internal resolution | Output |
| --- | --- | --- |
| Mobile Balanced (default for new configurations) | Adaptive 480p to 720p | 720p |
| Mobile Performance | Fixed 480p | 720p |
| Mobile Quality | Adaptive 720p to 1080p | 1080p |

**FPS Counter** shows the rendered frame rate in the upper-right corner. With frame generation enabled, it also shows the total rate of frames presented. [Android graphics settings guide](android/README.md#drive-the-ayn-thor-from-adb)

## Development status

Development builds have reached gameplay and reloaded a manual save after a cold restart on the **AYN Thor** (Android 13, Adreno 740, Mesa Turnip). All 29 campaign benchmark routes are defined. A continuous playthrough, campaign-wide 30 FPS at the Steam Deck preset, and runtime testing on devices with 16 KiB memory pages are still pending. [Port plan and device results](plan.md)

End-to-end FPKG import, the companion's touch shortcuts and sleep behavior, and frame generation pacing still need in-game verification. The four-finger companion toggle passed on the Thor. [Import tests](plan.md#in-app-game-import) · [Companion tests](plan.md#thor-second-screen-companion) · [Graphics tests](plan.md#android-upscaling-and-adaptive-resolution)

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
