// SPDX-FileCopyrightText: Copyright 2026 GR2port
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

namespace Gr2Port::CompanionServer {

// Linux AArch64 (ArmadaOS on the AYN Thor): serves the companion's game data on a local socket
// and keeps the companion process running on the lower screen while the in-game "Second Screen
// Companion" setting is on. GR2PORT_COMPANION=off leaves it out.
void Start(const char* executable);
void Stop();

} // namespace Gr2Port::CompanionServer
