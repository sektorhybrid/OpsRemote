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

namespace {

// Nothing to repair: the option belongs to another system.
[[maybe_unused]] QString only(const char *systems)
{
#if defined(Q_OS_WIN)
    const char *here = "Windows";
#elif defined(Q_OS_MACOS)
    const char *here = "macOS";
#else
    const char *here = "Linux";
#endif
    return QStringLiteral("Not available on %1. Only on %2.").arg(QLatin1String(here), QLatin1String(systems));
}

}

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
        return only("Windows");
#endif
    case Feature::PageantAgent:
    case Feature::Windows11Theme:
#ifdef Q_OS_WIN
        return {};
#else
        return only("Windows");
#endif
    case Feature::WaylandActivation:
#ifdef Q_OS_LINUX
        return {};
#else
        return only("Linux");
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
        return only("Linux");
#endif
    case Feature::SelectionClipboard:
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
        return only("Linux");
#else
        return {};
#endif
    }
    return {};
}

}
