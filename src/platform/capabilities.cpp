// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "capabilities.h"

#ifdef Q_OS_WIN
#include "conpty.h"
#endif
#ifdef Q_OS_LINUX
#include "compositing.h"
#endif

namespace Platform {

QString problem(Feature feature)
{
    switch (feature) {
    case Feature::LocalTerminals:
    case Feature::AdministratorTerminals:
#ifdef Q_OS_WIN
        if (!ConPtyConnection::isAvailable())
            return QStringLiteral("Local terminals need Windows 10 version 1809 or newer");
#endif
        return {};
    case Feature::PkexecElevation:
#ifdef Q_OS_LINUX
        return {};
#else
        return QStringLiteral("pkexec (polkit) is a Linux program.");
#endif
    case Feature::LocalFileDrop:
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
        return {};
#else
        return QStringLiteral("The folder of a local terminal is known only on Linux and macOS.");
#endif
    case Feature::LocalScripts:
#ifdef Q_OS_WIN
        return QStringLiteral("Saved scripts run on SSH servers; local terminals on Windows are not "
                              "supported yet.");
#else
        return {};
#endif
    case Feature::WslSessions:
#ifdef Q_OS_WIN
        return {};
#else
        return QStringLiteral("WSL sessions are for Windows.");
#endif
    case Feature::PageantAgent:
#ifdef Q_OS_WIN
        return {};
#else
        return QStringLiteral("Pageant is a Windows program.");
#endif
    case Feature::WaylandActivation:
#ifdef Q_OS_LINUX
        return {};
#else
        return QStringLiteral("Only Wayland desktops need it.");
#endif
    case Feature::SeeThroughWindows:
#if defined(Q_OS_WIN)
        // Qt gives a window with a title bar no alpha channel there.
        return QStringLiteral("Not available on Windows yet.");
#elif defined(Q_OS_LINUX)
        if (!Compositing::available())
            return QStringLiteral("This desktop does not blend windows (no compositor is running).");
        return {};
#else
        return {};
#endif
    case Feature::DesktopEntry:
#ifdef Q_OS_LINUX
        return {};
#else
        return QStringLiteral("Only Linux desktops take an app's icon from a desktop file.");
#endif
    case Feature::SelectionClipboard:
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
        return QStringLiteral("This system has no selection clipboard.");
#else
        return {};
#endif
    }
    return {};
}

}
