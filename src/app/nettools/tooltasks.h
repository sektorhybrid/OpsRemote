// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "icmp.h"

#include <QHostAddress>
#include <QObject>

#include <functional>

class ToolPlace;

// Work the tool pages do in the background; deleting context ends it (its
// answer never comes).
namespace ToolTasks {

void probe(QObject *context, const Icmp::Probe &probe, std::function<void(const Icmp::Reply &)> answer);
// family: 0 either (IPv4 first), 4 or 6.
void resolve(QObject *context, const QString &host, int family, std::function<void(const QHostAddress &, const QString &error)> answer);
void nameOf(QObject *context, const QString &address, std::function<void(const QString &)> answer);
// A program of the server, or of this computer: its lines as they come.
void runProgram(ToolPlace *place, QObject *context, const QStringList &arguments, std::function<void(const QString &)> line,
                std::function<void(int status, const QString &error)> finished);

}
