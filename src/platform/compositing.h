// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

// Whether the desktop blends windows with what is behind them. Wayland always
// does; on X11 a compositor has to run (GNOME's and KDE's do), else a
// see-through window is black. Linux only.
namespace Compositing {

bool available();

}
