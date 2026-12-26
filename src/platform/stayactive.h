// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QObject>

// While one exists, macOS does not slow the program down when its windows are
// hidden or behind others (App Nap: timers up to 10 s late, so keepalives,
// tunnels and reconnecting). The Mac may still go to sleep. Nothing elsewhere.
class StayActive
{
public:
    StayActive();
    ~StayActive();
    StayActive(const StayActive &) = delete;
    StayActive &operator=(const StayActive &) = delete;
};

// The same for as long as owner exists.
class StayActiveFor final : public QObject
{
public:
    explicit StayActiveFor(QObject *owner) : QObject(owner) {}

private:
    StayActive m_active;
};
