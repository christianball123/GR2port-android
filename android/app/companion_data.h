// SPDX-FileCopyrightText: Copyright 2026 GR2port
// SPDX-License-Identifier: GPL-2.0-or-later

// The Second Screen Companion's game data and commands, shared by the Android companion (through
// JNI, companion_jni.cpp) and the Linux AArch64 companion on the AYN Thor's lower screen (through
// a local socket, android/linux/companion_server.cpp). Every call is safe from a thread other than
// the game's own threads. An empty result means "no data", as a null array does in Java.

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "common/types.h"

namespace Gr2Port::Companion {

using Bytes = std::vector<u8>;

bool Enabled();
bool Toggle();

int State();
std::string Metrics();
std::string Journal();
void SetActive(bool active);

// The menu art (PNG files) in CompanionPresentation.MenuArt order; a missing picture is empty.
std::optional<std::vector<Bytes>> MenuArt();
std::optional<std::vector<Bytes>> MenuFonts();
Bytes TalismanText();
Bytes MissionText();
Bytes MapTile(std::string_view area);

bool Action(int action);
bool MapDrag(float x, float y, bool active);
bool MapTap(float x, float y, float radius);
u64 RequestMissionWaypoint(std::string mission, bool clear);
int MissionWaypointResult(u64 request);
u64 RequestPreview();
void SetMapRequested(bool requested);
u64 RequestMapFrame();
// Width and height (two little-endian u32) followed by opaque RGBA pixels.
Bytes MapFrame(u64 request);
// A PNG file.
Bytes Preview(u64 request);
Bytes Trophies();

} // namespace Gr2Port::Companion
