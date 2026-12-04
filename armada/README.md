<!--
SPDX-FileCopyrightText: 2026 GR2port Android contributors
SPDX-License-Identifier: GPL-2.0-or-later
-->

# GR2port for ArmadaOS (AYN Thor)

A Linux ARM64 AppImage of GR2port for ArmadaOS on the AYN Thor. It uses the desktop launcher and Vulkan renderer with the Android port's FEXCore backend, which runs the game's x86-64 code on ARM64. Vulkan comes from ArmadaOS's own Mesa Turnip driver.

## What you need

- Your own Gravity Rush 2 base game and the matching **v1.11 update**, already extracted from their PKGs: the game folder and the update folder side by side (for example `CUSA04934` and `CUSA04934-patch`), as folders or `.zar` archives.
- About 28 GB of free space for the extracted game.

## Install

1. Download `GR2port-Thor-aarch64.AppImage` from the **thor-latest** release of this repository.
2. Put it in `~/AppImages` (for example `/var/home/armada/AppImages`).
3. Make it executable: right-click it → Properties → Permissions → **Is executable**, or run
   `chmod +x ~/AppImages/GR2port-Thor-aarch64.AppImage`.

## First start (do this in Desktop Mode)

1. Open the AppImage.
2. It asks for your password once. That sets up **max clocks**: the CPU and GPU stay at full speed while the game runs and go back to normal when it closes. Afterwards it never asks again.
3. The GR2port launcher opens. Choose the folder that holds your game and update folders.
4. Press **Play**.

Your saves, settings and logs go in a `userdata` folder next to the AppImage.

## Game Mode

Add the AppImage to Steam as a non-Steam game and start it from Game Mode. Keep Steam running so the Thor's built-in controller works. Do the first start in Desktop Mode, because Game Mode can't show the password prompt for max clocks.

## Second Screen Companion

The companion from the Android version runs on the Thor's lower screen: **Map**, **Missions**, **Gear** and **Camera**, with touch to drag, tap and pinch the map. It starts with the game and closes with it. Turn it on or off with **Second Screen Companion** in the in-game graphics settings.

The game starts it through ArmadaOS's `armada-run-bottom`, which works in Game Mode and Desktop Mode. Without `armada-run-bottom` (another Linux), it opens full screen on the second display, if there is one. Its messages go to `userdata/log/companion.log`.

## Options

| Setting | How |
| --- | --- |
| Turn off max clocks | Launch with `GR2PORT_MAX_CLOCKS=0` |
| Ask for max clocks again | Launch with `GR2PORT_SETUP_CLOCKS=1` |
| Remove max clocks | `sudo rm /etc/sudoers.d/gr2port-maxclock /etc/gr2port/gr2port-maxclock` |
| Force the companion's size | Launch with `GR2PORT_COMPANION_SIZE=1240x1080` (it normally fills the lower screen by itself) |
| Turn off the companion | Launch with `GR2PORT_COMPANION=off`, or turn off **Second Screen Companion** in the game |
| Check FEX without the game | `./GR2port-Thor-aarch64.AppImage --fex-import-smoke` should end with `GR2_FEX_SNPRINTF_OK` |

## Build

The [ArmadaOS workflow](../.github/workflows/armada.yml) builds on GitHub's `ubuntu-24.04-arm` runners. It builds the pinned FEXCore with the same patches as the APK ([build-fexcore-linux.sh](build-fexcore-linux.sh)), builds `gr2port` with `GR2_ANDROID_FEX=ON`, runs the FEX import smoke test on the runner, and packages the AppImage ([package-appimage.sh](package-appimage.sh)).
