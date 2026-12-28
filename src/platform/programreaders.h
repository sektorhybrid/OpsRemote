// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "networktables.h"

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

// Reading what the programs on a server print (Linux: iputils, BusyBox, mtr,
// traceroute, iproute2, net-tools), for the tools that run there.
namespace ProgramOutput {

struct PingLine
{
    enum class Kind { Other, Answer, Lost, Problem } kind = Kind::Other;
    int sequence = -1;
    QString from;
    double milliseconds = -1;
    int ttl = -1;
    int mtu = 0; // "Frag needed (mtu = 1400)"
    QString text;
};
PingLine readPing(const QString &line);

struct Hop
{
    int number = 0; // from 1
    QString address; // empty: did not answer
    QString name;
    double milliseconds = -1;
    int pathMtu = 0; // tracepath's "pmtu"
};
// A line of traceroute or tracepath; number 0: something else.
Hop readTraceroute(const QString &line);

// `ss -H -tunap` or `netstat -tunap`.
QList<SocketEntry> readSockets(const QString &text);
// /proc/net/tcp, tcp6, udp, udp6, each after a line "== NAME".
QList<SocketEntry> readProcSockets(const QString &text);
QList<NeighbourEntry> readNeighbours(const QString &text);     // ip neigh
QList<NeighbourEntry> readProcArp(const QString &text);        // /proc/net/arp
QList<RouteEntry> readRoutes(const QString &text);             // ip route, ip -6 route
QList<RouteEntry> readProcRoutes(const QString &text);         // /proc/net/route
QList<InterfaceEntry> readInterfaces(const QString &text);     // ip -o addr, then ip -o link

}
