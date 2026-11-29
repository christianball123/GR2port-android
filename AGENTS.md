<!--
SPDX-FileCopyrightText: 2026 GR2port Android contributors
SPDX-License-Identifier: GPL-2.0-or-later
-->

# Working on GR2port for Android

The goal is a playable `arm64-v8a` Android port of Gravity Rush 2 that can keep taking fixes from desktop GR2port. Read [plan.md](plan.md) for the current milestone and the [upstream guide](docs/upstream.md) before importing changes.

## Keep the port close to upstream

- `origin` is this fork; `upstream` is `junminlee2004/GR2port`. Work on a topic branch and keep Android patches separate from upstream imports and shared fixes. Import individual fixes with `git cherry-pick -x` and use a reviewable merge for larger syncs.
- Put Android app and JNI glue under `android/`. Prefer small platform entry points in shared C++ over a second copy of the renderer, loader, or game patches. Guard OS behavior by platform and instruction or ABI behavior by architecture. Android's Bionic libc is not desktop Linux's glibc.
- Match the existing C++23 and CMake style. Avoid broad renames, formatting churn, and opportunistic submodule bumps. Keep desktop behavior intact; propose fixes that apply to both platforms as small standalone patches.
- Keep game dumps, keys, saves, generated game code, local tool paths, and signing material out of Git and CI. The app must work with a user's own supported v1.11 dump.

## Verify what changed

- Use [the desktop CI workflow](.github/workflows/build.yml) as the baseline for Windows and Linux builds. Initialize submodules at their pinned commits. Build the affected desktop target after shared changes.
- As Android targets become available, check the ARM64 build and debug APK. Use a physical Vulkan device for guest execution, rendering, audio, and input claims. A successful compile or splash screen does not count as running the game.
- Record the commit, commands, device/Android version (for on-device checks), and result in the change notes. Call out checks that could not run. Update [plan.md](plan.md) when a milestone or a blocker changes.
