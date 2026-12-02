#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 GR2port Android contributors
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Packages a Linux AArch64 GR2port build into GR2port-Thor-aarch64.AppImage.
# Usage: armada/package-appimage.sh BUILD_DIR OUTPUT_DIR
set -euo pipefail

BUILD_DIR="$(cd "${1:?usage: $0 BUILD_DIR OUTPUT_DIR}" && pwd)"
OUT_DIR="$(mkdir -p "${2:?usage: $0 BUILD_DIR OUTPUT_DIR}" && cd "$2" && pwd)"
SRC="$(cd "$(dirname "$0")/.." && pwd)"
ARMADA="$SRC/armada"
ARCH="$(uname -m)"
OUT_NAME="${OUT_NAME:-GR2port-Thor-aarch64.AppImage}"
test "$ARCH" = aarch64
test -x "$BUILD_DIR/gr2port"
file "$BUILD_DIR/gr2port" | grep -q "ARM aarch64"

tools="${RUNNER_TEMP:-/tmp}/linuxdeploy-$ARCH"
mkdir -p "$tools"
need() {
	local name="$1" url="$2"
	if [ ! -x "$tools/$name" ]; then
		curl -fsSL --retry 5 -o "$tools/$name" "$url"
		chmod +x "$tools/$name"
	fi
}
need "linuxdeploy-$ARCH.AppImage" \
	"https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-$ARCH.AppImage"
need "linuxdeploy-plugin-qt-$ARCH.AppImage" \
	"https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-$ARCH.AppImage"
need "appimagetool-$ARCH.AppImage" \
	"https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-$ARCH.AppImage"

WORK="$(mktemp -d)"
APPDIR="$WORK/AppDir"
mkdir -p "$WORK/bin"
cp "$BUILD_DIR/gr2port" "$WORK/bin/gr2port"
strip "$WORK/bin/gr2port"

export APPIMAGE_EXTRACT_AND_RUN=1
export QMAKE="${QMAKE:-/usr/bin/qmake6}"
export EXTRA_QT_MODULES="waylandcompositor"
export EXTRA_PLATFORM_PLUGINS="libqwayland-egl.so;libqwayland-generic.so"
export ARCH

# The system's Vulkan loader finds ArmadaOS's Turnip; the session's own Wayland, udev, D-Bus and
# systemd libraries must match the running system.
exclude=()
for lib in 'libvulkan.so*' 'libudev.so*' 'libsystemd.so*' 'libdbus-1.so*' \
           'libwayland-client.so*' 'libwayland-cursor.so*' 'libwayland-egl.so*' \
           'libasound.so*' 'libpulse*.so*' 'libpipewire*.so*' 'libdrm.so*' 'libgbm.so*'; do
	exclude+=(--exclude-library "$lib")
done

"$tools/linuxdeploy-$ARCH.AppImage" --appdir "$APPDIR" \
	--executable "$WORK/bin/gr2port" \
	--desktop-file "$SRC/src/dist/gr2port.desktop" \
	--icon-file "$SRC/src/dist/gr2port.png" \
	--custom-apprun "$ARMADA/AppRun" \
	--plugin qt "${exclude[@]}"

install -m 755 "$ARMADA/gr2port-maxclock.sh" "$ARMADA/gr2port-maxclock-setup.sh" "$APPDIR/usr/bin/"
install -m 755 "$ARMADA/AppRun" "$APPDIR/AppRun"
mkdir -p "$APPDIR/usr/share/doc/gr2port"
cp "$SRC/LICENSE" "$APPDIR/usr/share/doc/gr2port/"
# The Second Screen Companion's font: DejaVu Sans has every symbol its tabs and rows use.
mkdir -p "$APPDIR/usr/share/gr2port/fonts"
for font in DejaVuSans.ttf DejaVuSans-Bold.ttf; do
	install -m 644 "/usr/share/fonts/truetype/dejavu/$font" "$APPDIR/usr/share/gr2port/fonts/"
done
cp /usr/share/doc/fonts-dejavu-core/copyright "$APPDIR/usr/share/doc/gr2port/DejaVu-LICENSE" || true

# Nothing x86-64 may slip in.
if find "$APPDIR" -type f \( -name '*.so*' -o -perm -u+x \) -exec file {} + | grep -q "x86-64"; then
	echo "x86-64 file found in AppDir" >&2
	exit 1
fi

export VERSION="${VERSION:-thor-${GITHUB_SHA:-local}}"
"$tools/appimagetool-$ARCH.AppImage" "$APPDIR" "$OUT_DIR/$OUT_NAME"
test -s "$OUT_DIR/$OUT_NAME"
ls -la "$OUT_DIR/$OUT_NAME"
