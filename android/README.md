<!--
SPDX-FileCopyrightText: 2026 GR2port Android contributors
SPDX-License-Identifier: GPL-2.0-or-later
-->

# Android build bring-up

The [ARM64 probe](probe/README.md) checks guest execution and Vulkan without a game dump. The game APK has reached gameplay on the AYN Thor using FEXCore and Turnip. See the [port plan](../plan.md) for verified checkpoints and open issues.

## GitHub Actions builds

The [Android ARM64 workflow](../.github/workflows/android.yml) builds the pinned host tools, Android dependencies, native game library, import smoke executable and package extractor on Ubuntu. It runs on branch pushes, pull requests and manual dispatches. Download `gr2port-android-arm64-<commit>` from the successful run's Artifacts section. The archive contains stock Vulkan and Turnip debug APKs, the ARM64 import smoke executable and SHA-256 checksums, retained for 14 days.

The workflow validates benchmark manifests and checks APK signatures, 16 KiB native library and ZIP alignment, and the absence of game assets. The import smoke executable still needs an ARM64 Android device to run. Each CI run generates its own debug signing key, so upgrading an APK from another run may require uninstalling it first. Back up saves before uninstalling. Both APKs from the same run share a signing key.

On a dual-screen device with **Second Screen Companion** enabled, the **Map** tab opens the game's native map during gameplay. Tap a marker to set a waypoint in the gameplay HUD and see **Waypoint set** on the companion. The district map opens at about 3.91× zoom. Drag to browse, pinch or use **+** and **−** to zoom up to 6.4×, and use **Center on Kat** to resume following. Switch to the **World** map from the heading, or tap a row in the **Quick menu** to run a game map command.

The bottom bar stays available on the map. **Missions** shows the current mission and checkpoint, plus unstarted missions available in the game's Missions menu. **Set waypoint** and **Clear waypoint** update the game's HUD waypoint. A mission stays available after you clear its waypoint. **Show objective on map** runs the game's Find Objective command. **Gear** shows equipped talismans and Power Up levels. **Camera** previews the game view and provides photo mode, viewfinder and screenshot controls. The game's picture roll opens on the main screen.

The game build runs generators on the build machine and links libraries compiled for Android. Configure the root CMake project with an Android NDK toolchain for `arm64-v8a` and pass these paths:

| CMake argument | What it points to |
| --- | --- |
| `GR2_HOST_PROTOC` | A host `protoc` built from `externals/protobuf`. Its revision must match the target protobuf library. |
| `GR2_HOST_GLSLANG` | A host `glslang` built from `externals/glslang`. The shader build uses Vulkan 1.3 code generation. |
| `GR2_HOST_SPIRV_OPT` | A host `spirv-opt` built from `externals/spirv-tools` and the pinned SPIR-V headers. |
| `GR2_HOST_FONT_EMBED` | A host executable built from `externals/imgui/misc/fonts/binary_to_compressed_c.cpp`. |
| `GR2_ANDROID_FFMPEG_DIR` | The install prefix of FFmpeg 7.1 built for ARM64 Android with static, position-independent libraries. Desktop Linux FFmpeg is incompatible with Android. |

The Android target skips the desktop launcher and its Qt dependency, and skips the optional desktop upscalers. Keep path overrides and generated files under the ignored `out/` directory.

Build the four host tools from the pinned submodules with a native C/C++ compiler. The Ninja build puts them in `out/android-host-tools/bin`:

```sh
cmake -S android/host-tools -B out/android-host-tools -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/android-host-tools --target gr2-android-host-tools
```

On Linux or macOS, cross-compile [FFmpeg 7.1.5](https://ffmpeg.org/download.html#release_7.1) from source commit `3a0867c2bfda4a4d4309ca1a8cbdc6175e67f587`. Use the same Android API for FFmpeg and the game library:

```sh
bash android/scripts/build-ffmpeg.sh /path/to/ffmpeg "$ANDROID_NDK_HOME" out/android-ffmpeg
```

Pass the resulting `out/android-ffmpeg/install` path as `GR2_ANDROID_FFMPEG_DIR`. When building the game from another OS, copy the entire install prefix with both headers and archives.

[Uncharted Android](https://github.com/revvv991/uncharted-android/tree/aa151a51852be858e0a66e18a8c67c814c56fa97) pins FEXCore at `f2b679f6028ce1c38875233aecfcf5d3f8ebecec` and carries its Android build patches. The [shadPS4 ARM64 source](https://github.com/zenithblue-oss/shadps4-arm64/tree/be6bc2e9c60799e071dd2fafa6216e8d80ec619c) supplies the reference FEXCore smoke test.

Build FEXCore on a Linux build host with Git, CMake, Ninja, Python 3, and Android NDK r30. Use the revisions above and initialize the FEX submodules before applying the Uncharted Android patches. Keep the patched FEX checkout and its build tree outside tracked paths.

```sh
for patch in "$UNCHARTED_SOURCE"/android/scripts/port-arm64/patches/fex-*.patch; do
    git -C "$FEX_SOURCE" apply "$patch"
done
bash android/scripts/build-fexcore.sh "$FEX_SOURCE" "$UNCHARTED_SOURCE" \
    "$ANDROID_NDK_HOME" out/fex-android
```

To test embedding, configure the separate smoke target with the same NDK and API used to build FEXCore. Set `SHADPS4_SOURCE` to the pinned shadPS4 ARM64 checkout. This builds the reference smoke into `libgr2_fex_smoke.so`, reached through a small Android executable. It needs no Gravity Rush 2 files.

```sh
cmake -S android/fex-smoke -B out/android-fex-shared -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=33 -DANDROID_STL=c++_shared \
    -DCMAKE_BUILD_TYPE=Release -DGR2_FEX_SOURCE_DIR="$FEX_SOURCE" \
    -DGR2_FEX_BUILD_DIR="$PWD/out/fex-android" \
    -DGR2_FEX_SMOKE_SOURCE="$SHADPS4_SOURCE/runtime/probes/fexcore-smoke.cpp"
cmake --build out/android-fex-shared
```

Copy `gr2-fex-smoke`, `libgr2_fex_smoke.so`, and the NDK's ARM64 `libc++_shared.so` into the same test directory under `/data/local/tmp/`. Run `LD_LIBRARY_PATH=. ./gr2-fex-smoke` from that directory in `adb shell`. Expect `FEXCORE_SMOKE_OK`; the test covers integer and floating-point state, stack use, threads, TLS, callbacks, and code invalidation. It does not use GR2port's loader or launch the game.

The same CMake build produces `gr2-fex-bridge-smoke`. Copy it to that directory and run `LD_LIBRARY_PATH=. ./gr2-fex-bridge-smoke`. Expect `GR2_FEX_BRIDGE_OK`. This uses GR2port's `GuestRegisters` to enter x86-64 code, dispatch through an import veneer to native ARM64 code, call back into a guest function on the same thread, and return integer and floating-point results. It also checks stack arguments, FS-based TLS, the PS4 process-entry stack, and invalidation of a translated function after its code changes.

Configure the game build from the repository root with the NDK r30 toolchain. Set `FEX_SOURCE` to the patched checkout, `FEX_BUILD` to its Android build directory, `FFMPEG_INSTALL` to the Android FFmpeg install prefix, and `ADRENOTOOLS_SOURCE` to the libadrenotools checkout. For Turnip, use libadrenotools at `8fae8ce254dfc1344527e05301e43f37dea2df80` with its submodules initialized. On Windows, use the `.exe` paths for the four host tools.

```sh
host_tools="$PWD/out/android-host-tools/bin"
cmake -S . -B out/android-game-configure -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=33 -DANDROID_STL=c++_static \
    -DCMAKE_BUILD_TYPE=Release \
    -DGR2_HOST_PROTOC="$host_tools/protoc" -DGR2_HOST_GLSLANG="$host_tools/glslang" \
    -DGR2_HOST_SPIRV_OPT="$host_tools/spirv-opt" -DGR2_HOST_FONT_EMBED="$host_tools/gr2-font-embed" \
    -DGR2_ANDROID_FFMPEG_DIR="$FFMPEG_INSTALL" -DGR2_ANDROID_FEX=ON \
    -DGR2_FEX_SOURCE_DIR="$FEX_SOURCE" -DGR2_FEX_BUILD_DIR="$FEX_BUILD" \
    -DGR2_ANDROID_ADRENOTOOLS_DIR="$ADRENOTOOLS_SOURCE"
cmake --build out/android-game-configure --target gr2port gr2-fex-import-smoke \
    main_hook file_redirect_hook gsl_alloc_hook hook_impl
```

Build `gr2-fex-import-smoke` from that root build and copy it and `libgr2port.so` into the same test directory on the device. Run `LD_LIBRARY_PATH=. ./gr2-fex-import-smoke` and expect `GR2_FEX_GAME_IMPORT_OK`, `GR2_FEX_FIBER_OK`, `GR2_FEX_FIBER_MIGRATION_OK`, `GR2_FEX_UNALIGNED_OK`, `GR2_FEX_CALLRET_OK`, `GR2_FEX_TSC_OK`, `GR2_FEX_SNPRINTF_OK`, and exit status zero. The test covers typed imports and renderer callbacks, `snprintf` argument passing, 512-byte fiber stacks, floating-point control and TLS across a fiber handoff, an unaligned x86 atomic instruction, return-prediction stack recovery, and agreement between translated `RDTSC` and the native counter used by kernel time imports.

The Android debug app uses the Java sources from the pinned SDL submodule and the `SDL_main` in `libgr2port.so`. To package it, use Git, JDK 17, Android SDK Platform 36 and Build Tools 36.0.0. The packager applies the Android joystick lock patch to a temporary copy of SDL's Java sources. On the Thor, the renderer uses Turnip for the Vulkan instance and Android window surface.

Build the bundled PS4 package extractor once per tool or NDK revision. These commands start from a fresh checkout in `out/`.

```sh
git clone https://github.com/xXJSONDeruloXx/ps4-pkg-tools out/ps4-pkg-tools
git -C out/ps4-pkg-tools checkout --detach 45baedaa29b8da42b3c6fe912800d2fa4119834b
git -C out/ps4-pkg-tools submodule update --init --depth 1 -- \
    externals/cryptopp externals/cryptopp-cmake externals/zlib
git -C out/ps4-pkg-tools apply ../../android/patches/ps4-pkg-tool.patch
cmake -S out/ps4-pkg-tools -B out/android-pkg-tool -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-33 -DANDROID_STL=c++_static \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_PKG_QT_GUI=OFF \
    -DCMAKE_EXE_LINKER_FLAGS="-Wl,-z,max-page-size=16384"
cmake --build out/android-pkg-tool --target ps4-pkg-tool
```

```sh
python android/scripts/package_game.py --sdk "$ANDROID_SDK_ROOT" --jdk "$JAVA_HOME" \
    --library out/android-game-configure/libgr2port.so \
    --pkg-tool out/android-pkg-tool/ps4-pkg-tool \
    --turnip-driver /path/to/libvulkan_freedreno.so \
    --hooks-dir out/android-game-configure/adrenotools/src/hook \
    --output out/android-app/gr2port-debug.apk
```

Omit `--turnip-driver` to start with System Vulkan. Include `--hooks-dir` and build with `GR2_ANDROID_ADRENOTOOLS_DIR` to keep ZIP import available in that APK. Omit both packaging flags for a system-only APK. Packaging checks that each native library is AArch64 and has 16 KiB-aligned ELF load segments, then verifies the signed APK and its ZIP alignment. Runtime checks on a 16 KiB device are still pending.

Install the APK and open **GR2port**. On a new install, choose the base game FPKG and matching 1.11 update FPKG from your own dump, then press **Install game**. The app extracts the packages under its external files directory and shows **Play** after validation. Leave space for the extracted files alongside the source packages. File providers that cannot offer direct file access may require a temporary copy of the package being extracted. The importer supports repacked PS4 FPKGs. Official encrypted PlayStation packages are unsupported. The APK contains no game files. Keep the debug signing key and APK under ignored `out/`.

For developer staging, open **GR2port** once to create `/sdcard/Android/data/org.gr2port.android/files/game`. `python android/scripts/stage_game.py --serial DEVICE --title-id CUSAXXXXX --base BASE_DIR --update UPDATE_DIR` copies extracted folders to that directory through the app's Android user and checks their file sizes. The script requires a debuggable install and preserves existing dump folders. Pass `--adb-shell` on devices where the ADB shell can access external app storage and `run-as` cannot. Saves, logs, and caches live in the app's internal `files/GR2port` directory.

With `--adb-shell`, the script uses ADB's file sync service and verifies the files after the push completes. After a disconnected transfer, rerun the staging command with `--resume`. It checks the relative paths and file sizes of existing game directories and temporary staging copies, reuses complete copies, and leaves incomplete temporary copies in place. An existing destination that fails verification still stops the transfer. Verification checks file sizes, not hashes.

To test the renderer without a dump, run `adb shell run-as org.gr2port.android touch files/renderer-smoke` before opening **GR2port**. The app consumes the marker, attempts Vulkan device creation through the real renderer, records the result under the `GR2portSmoke` logcat tag, and exits. Check the app log if it reports `GR2_RENDERER_DEVICE_FAILED`.

## Drive the AYN Thor from ADB

Open **Graphics Settings** in the Android launcher, select your settings, and press **Save** before pressing **Play**. The game reads those settings on startup. The in-game title and System menus also offer Graphics Settings. In those menus, press Back to save and restart when prompted.

In the launcher, open **Graphics Settings → GPU Driver** to choose **System Vulkan**, **Bundled Turnip** if included in the APK, or **Import and use driver ZIP**. Use an Android ARM64 AdrenoTools package with `meta.json` and its `libraryName` `.so` at the root of the ZIP. GR2port keeps one imported driver in private storage and replaces it only after the new package passes validation. Driver choices save when selected and apply at the next game launch. If a driver fails or renders incorrectly, reopen the launcher and choose **System Vulkan** or **Bundled Turnip**. The `GR2port: renderer device` line in the app log identifies the driver the renderer actually used.

Turn on **FPS Counter** in Graphics Settings to show the rendered frame rate in the upper-right
corner. It updates twice a second and applies when you save. With Frame Generation enabled,
the separate FG FPS value includes both rendered and successfully generated frames.

**Upscale Sharpening** adjusts the filter used when the SDR gameplay image is enlarged to fit the screen. Off uses the original bilinear filter. Use **Render Resolution** to choose the scene size.

**Adaptive 720p** and **Adaptive 1080p** start at their full resolution, fall to 480p and 720p respectively when GPU frame time approaches the frame cap, and return to full resolution after sustained headroom. Restart the app to enable them. Switching scene size can cause a brief hitch.

**Snapdragon GSR 2** reconstructs the world before the HUD is drawn. At fixed 1080p it reconstructs from
968×544. The **720p (480p internal)** setting reconstructs from approximately 854×480. With an adaptive resolution it keeps the output at the selected resolution and reconstructs from whichever tier is active. Upscale Sharpening controls the reconstructed world.

**Frame Generation** offers an experimental 2× mode for a 30 FPS cap and a 60 Hz SDR display.
The game requests a 60 Hz mode at the display's current resolution when that mode is available.
It interpolates gameplay using camera motion and retains the current HUD. It skips UI-only frames,
camera cuts and frames without GPU headroom or a free presentation image. The **FPS Counter**
shows the rendered rate and total presentation rate separately (for example, `30 FPS | 60 FG FPS`). Frame Generation is off by
default. Both features require a restart.

The Android **Preset** menu offers three mobile profiles. **Custom** appears when your settings
do not match one of them.

- **Mobile Balanced (Default)** applies to new configurations. It uses adaptive 480p–720p with 720p output and 50% Near Environment LOD.
- **Mobile Performance** uses fixed 480p with 720p output and 25% Near Environment LOD for more headroom in crowded scenes.
- **Mobile Quality** targets Snapdragon 8 Elite devices such as the AYN Odin 3. It uses adaptive 720p–1080p with 1080p output, 75% Near Environment LOD and 75% Shadow Draw Distance. Performance on that hardware has not been verified.

All three use 16:9, a 30 FPS cap, GSR 2, Frame Generation off, Low shadows, full-resolution particles, and 100% Upscale Sharpening. Balanced and Performance use 50% Shadow Draw Distance. Restart after choosing a profile so the render resolution and detail settings take effect. Existing configurations retain their saved settings until a preset is selected, although the lower tier of Adaptive 720p is now 480p.

Player one can use the Android device's built-in gyro and accelerometer when the connected gamepad has no gyro. A gamepad gyro takes priority. The device sensors follow the existing motion control setting and stop when the app goes into the background.

When no physical gamepad is connected, the game displays a translucent touchscreen controller with both analog sticks, L3/R3, directional and face buttons, shoulders, triggers, Options, and a two-finger touchpad. Drag the sticks or touchpad and hold buttons together using multiple fingers. Touching the overlay's pad also presses its click button.

With a controller that lacks a built-in touchpad, the gameplay touchscreen acts as the PS4 touchpad. On Thor this is the top screen. Tap to click, hold for a sustained click, or swipe for touch gestures. With Type A controls, swipe up for Lunar and down for Jupiter after unlocking them. A four-finger tap still toggles the companion. When the touchscreen controller is visible, use an area outside its buttons for that shortcut.

With GR2port in the foreground and the built-in controller in Xbox mode, use the Thor's serial from `adb devices -l`. Run these commands from the repository root:

```sh
python android/scripts/thor_input.py --serial SERIAL a
python android/scripts/thor_input.py --serial SERIAL look-right --hold 2
python android/scripts/thor_input.py --serial SERIAL move-up --hold 3
```

`a` is Cross in Gravity Rush 2. The script finds the controller's current `/dev/input/event*` node and sends a press and release through it. This uses the registered Android gamepad that SDL reads and requires the stock Thor firmware's ADB shell access to its input device. Use `--adb` to select a recent Android Platform Tools executable and `--port` if the ADB server uses a port other than 5037. Use `--help` to list all inputs.

## Native 720p on the AYN Thor

Earlier Episode 0 worksite benchmarks held 30 drawn FPS with the former Low preset, shadows off,
native 1280×720, and a 30 FPS cap. Later chapters still need performance checks at those settings.

Enabling **Anti-Aliasing** while keeping **Anisotropic Filtering** at **2×** also held 30 FPS in the Episode 0 worksite benchmark. With anti-aliasing and 4× filtering together, the same benchmark skipped frames.

## Benchmark story checkpoints on the Thor

Use a debuggable app with renderer info logging enabled. Cold-start GR2port with the graphics settings to measure, keep the Thor awake, and start at the menu state expected by the scenario. The Episode 0 example starts at **Press Any Button** and expects the local Episode 0 worksite save in manual slot 1, selected by default in **Load Game**. Adapt the setup and its save-open marker to match your own save.

```sh
python android/scripts/thor_benchmark.py android/benchmarks/thor-episode-00.json \
    --serial SERIAL --output out/thor-episode-00.json
```

Use `--adb` and `--port` if your test device uses a different ADB client or server. The runner checks the setup log marker, waits for warmup and a renderer report boundary, and drives the route with the same inputs on each run. The JSON report records the graphics settings, device, driver, drawn FPS, slowest reporting window, skipped frames, and GPU time. A gameplay scenario requires scene draw calls, so a menu-only run cannot satisfy it. Use `--evidence-dir out/thor-evidence` to save per-checkpoint logs and screenshots after measurement. For a seeded gameplay route, the runner also opens the pause menu to capture the active mission, then resumes gameplay. Review the images to confirm the intended mission and scene.

For full-story coverage, list every required checkpoint ID in `expected_checkpoints` and add a scenario for each. Keep one save per selected workload and define controller steps for loading it and traversing the measured route. Include both traversal and combat in busy areas, and cases for large effects, transitions, and cutscenes. Run a single checkpoint with `--only ID` if its setup starts in a particular menu. A scenario can require a `setup_log_marker` and a `route_log_marker` to verify that the game reached the intended save and destination. The report lists missing checkpoints, and `--require-complete` fails the run if any are missing. Use `workload: "presentation"` for routes that intentionally include non-3D frames. The stock renderer reports in 600-frame windows, so short stalls and short cutscenes need a separate per-frame trace.

The [main-story manifest](benchmarks/thor-main-story.json) requires Episodes 00–27 and the ending credits. Add verified episode routes to `scenario_files` as they become available. Keep save binaries and run reports out of Git. Run each route against the same build, driver and graphics settings, then merge the JSON reports to check campaign coverage:

```sh
python android/scripts/thor_benchmark.py android/benchmarks/thor-main-story.json \
    --merge out/episode-00.json --output out/main-story-coverage.json --require-complete
```

Add more report paths after `--merge` as episodes are measured. The merge checks that the runs used the same configuration and writes the coverage report even if `--require-complete` fails. Use `--min-fps` to flag an episode whose slowest measured window falls below the target.

For comparison with the older 30 FPS Steam Deck tests, use the `STEAM_DECK_16_9` settings in [the benchmark script](scripts/thor_benchmark.py). Restart to apply the display settings. Use `--steam-deck-16-9 --require-precise-timing --min-fps 30 --no-skips --max-present-p99-ms 36 --max-present-gap-ms 50` for both live acceptance runs and the campaign merge. The settings check requires the Thor, native 1280x720, the preset's graphical effects and disabled pass timing instrumentation. Precise timing requires the updated renderer's six-decimal duration and failed-presentation count. FPS excludes failed present calls, and any failed present is reported by the gate. Present gaps measure the renderer's calls to Vulkan presentation, so visual and physical display checks remain necessary. Older logs can be evaluated without `--require-precise-timing` for historical comparisons. The gate reports every failing measured window even if campaign coverage is incomplete. Strict mode also retains zero-draw and missing-scene reporting windows so they cannot be silently omitted, requires the scenario workload and sample count from the manifest, and requires valid pacing evidence even without explicit pacing limits. Live runs verify the installed APK's SHA-256 at each checkpoint, and merges require matching valid hashes. Rerun reports that lack the hash before merging them. Mission-start coverage still requires additional traversal and combat routes to establish full-game performance.

For detailed GPU attribution on the isolated Apollo worksite test profile, run:

```sh
python android/scripts/thor_profile.py --serial SERIAL --output-dir out/worksite-profile
```

This copies the original backed-up worksite save into the disposable autosave slot, enables `GR2port.pass_times` for the run and restores the exact original configuration on exit. The output includes the benchmark, screenshots, log and per-pass timings. Each renderer window includes scene draw and index counts when available, to help compare workloads between builds. Timestamp instrumentation can affect GPU performance, so keep these diagnostic reports separate from acceptance runs. If the device disconnects before restoration, reconnect it and run `python android/scripts/thor_profile.py --serial SERIAL --restore-config` before running another benchmark.

Add `--verify` to run the same worksite route with the strict Steam Deck 16:9 gates and GPU pass timing disabled. Apply the requested preset, aspect and cap before starting that run.

Use `thor_profile.py --probe-route` for a short worksite performance check. For generated story saves, run `thor_benchmark.py MANIFEST --serial SERIAL --story-seeds out/story-seeds --probe-route --evidence-dir out/route-evidence --output out/route-probe.json`. The story probe runs only the setup inputs and captures the game and active mission for review. The renderer uses 120-frame windows in both probes. Probe reports cannot enter campaign acceptance, which requires two 600-frame windows per checkpoint.

Once the routes are verified, run the full batch on one installed APK:

```sh
python android/scripts/thor_benchmark.py android/benchmarks/thor-main-story.json \
    --serial SERIAL --story-seeds out/story-seeds --output out/steam-deck-campaign.json \
    --steam-deck-16-9 --require-complete --require-precise-timing --min-fps 30 \
    --no-skips --max-present-p99-ms 36 --max-present-gap-ms 50
```

The report is saved after each checkpoint. Add `--resume` to the same command after an interruption to reuse completed checkpoints on the same device and APK with the same routes.

Apollo's public save database provides a decrypted [completed Gravity Rush 2 save](https://bucanero.github.io/apollo-saves/PS4/CUSA04943/saves.txt). The `CUSA04943` slot loaded on the Thor in the `CUSA03694` v1.11 build using an isolated save directory and unchanged save metadata. In Auldnoir, enter the **Pipe House** and choose **Replay Missions → Story Missions**. The pause menu's **Missions** list is a separate screen. For the Episode 1 benchmark, replay **Sad Angel** and reach the first controllable Banga Settlement platform after the opening comic before running the scenario with `--only episode-01`.

### Generate direct episode checkpoints

Extract `lua/Game/Event2/Table/MissionTable.lua` from your own v1.11 patch's first PSARC archive and disassemble it with Lua 5.2 `luac -l -p`. Save the listing as UTF-8. The checkpoint generator reads each episode's first gameplay row and writes one copy of a completed `ggdL` save per episode with the mission, map and replay state set. It leaves the source save intact.

```sh
python android/scripts/make_story_seeds.py --save PATH_TO_DECRYPTED_GAME_SAVE \
    --mission-table PATH_TO_MISSION_TABLE_LISTING --output out/story-seeds
```

The full generator also writes `credits.bin` for the Episode 27 staff credits mission. Use `--credits-only` to add this file to an existing episode seed directory without replacing the existing episode saves. The campaign runner loads it automatically for the credits presentation checkpoint when `--story-seeds` is supplied.

Use a disposable app save tree to stage a generated payload under the source slot's filename, alongside its original `sce_sys/param.sfo`. Open that slot, or use **Continue** when it is the only slot, then start the episode's route from the first controllable scene. In the isolated copy, keep each generated save separate from autosaves from the previous run. Episodes 1 and 27 have been checked on the Thor. The other files are candidate starting points. Samples record actual frames and GPU time, plus present-time median, p99 and longest interval when the renderer reports them.

On the existing isolated Apollo test profile, pass `--story-seeds out/story-seeds` to cold-load scenarios with a `seed_setup` route. The runner checks for the original save tree and Apollo payload backups before replacing the test profile's manual and autosave payloads. It verifies the mission in the local seed, checks both installed hashes, then opens the game and follows the scenario's title-screen inputs. The campaign's Episode 00 route loads the backed-up worksite save through Continue. Other scenarios without automatic save setup start at their documented menu or gameplay state. Named route variants may specify `seed_episode` as an integer from 0 to 27 with their own `seed_setup`; the legacy `episode-NN` IDs infer the seed when this field is absent.
