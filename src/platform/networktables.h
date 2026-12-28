// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// What this computer's network looks like now, from the system itself: open
// ports, neighbours (ARP and IPv6), routes, DNS servers.
struct SocketEntry
{
    QString protocol; // tcp, tcp6, udp, udp6
    QString address;
    quint16 port = 0;
    QString remote;   // empty: listening
    quint16 remotePort = 0;
    QString state;    // LISTEN, ESTABLISHED…; udp: empty
    QString program;  // empty: not ours to see
    qint64 pid = 0;
};

struct NeighbourEntry
{
    QString address;
    QString mac; // empty: did not answer
    QString card;
    QString state;
};

struct RouteEntry
{
    QString destination; // "default" or address/prefix
    QString gateway;     // empty: directly
    QString card;
    int metric = 0;
};

struct InterfaceEntry
{
    QString name;
    QString address;
    int prefix = 0;
    QString mac;
    QString kind;  // global, link, host
    int mtu = 0;
    bool up = false;
};

namespace NetworkTables {

QList<SocketEntry> sockets(QString *problem);
QList<NeighbourEntry> neighbours(QString *problem);
QList<RouteEntry> routes(QString *problem);
QStringList dnsServers();

}
