// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

// Windows: a pin made from a running window starts the package's launcher
// (OpsRemote.exe beside settings/), not the program file in runtime/, which
// knows no settings folder and changes with every version. Call once, before
// the first window is shown. Nothing on other systems.
void pinStartsLauncher();
