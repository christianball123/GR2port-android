<!--
SPDX-FileCopyrightText: 2026 GR2port Android contributors
SPDX-License-Identifier: GPL-2.0-or-later
-->

# ARM64 guest and Vulkan probe

This debug APK makes one interpreted x86-64 call into a native Android app, checks that control returns to the guest, and reports the system Vulkan loader and GPU. It contains no game data. `bbcpu` at the revision below exposes an ARM64 host-call bridge, but its ARM64 JIT is Apple-specific and its API differs from GR2port's experimental recompiled path. A pass here does not establish performance or full guest compatibility.

From the repository root, with the Zydis submodule initialized, clone [bbcpu](https://github.com/bloodborne-native/bbcpu) at `3f9b6c1a11d5a443ee2e556a0d1f3aec4a73f0ca` into `out/reference/bbcpu`. Point `ANDROID_NDK_HOME` and `ANDROID_HOME` to NDK r30 and an SDK with Platform 36 and Build Tools 36.0.0. Put CMake, Ninja, Python 3 and a JDK on `PATH`, or set `JAVA_HOME` for the JDK.

```sh
cmake -S android/probe -B out/android-probe -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=26 -DCMAKE_BUILD_TYPE=Release \
  -DBBCPU_DIR="$PWD/out/reference/bbcpu"
cmake --build out/android-probe
python android/probe/package.py --sdk "$ANDROID_HOME" \
  --library out/android-probe/libgr2_guest_probe.so --output out/android-probe/gr2-probe.apk
```

Install the APK on the AYN Thor and open **GR2 Android Probe** from the app drawer. The activity runs once per process, then closes. Look for the results with `adb logcat -d -s GR2Probe`. Expected CPU output: `Guest returned 42; host calls: 1`. Record the page size and GPU/API along with the result. The Vulkan probe enumerates devices; it does not present frames or certify that the game renderer's feature requirements are met.

To test Turnip separately, clone [libadrenotools](https://github.com/bylaws/libadrenotools) at `8fae8ce254dfc1344527e05301e43f37dea2df80` with its submodule. Run the same configure and build in `out/android-turnip-probe`, with `ANDROID_PLATFORM=33`, `CMAKE_CXX_STANDARD=20`, and `ADRENOTOOLS_DIR` set to the absolute checkout path. Supply an Android ARM64 Turnip `libvulkan_freedreno.so` and the built hooks:

```sh
python android/probe/package.py --sdk "$ANDROID_HOME" \
  --library out/android-turnip-probe/libgr2_guest_probe.so \
  --turnip-driver /path/to/libvulkan_freedreno.so \
  --hooks-dir out/android-turnip-probe/adrenotools/src/hook \
  --output out/android-probe/gr2-turnip-probe.apk
```

Open **GR2 Turnip Probe**. A pass requires the device to report Mesa Turnip as the actual driver, Vulkan 1.3 or later, and `shaderInt64`. The driver only loads into this diagnostic app.
