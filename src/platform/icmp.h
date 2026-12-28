// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QHostAddress>
#include <QString>

// One echo request ("ping") and what came back, without administrator
// rights: Linux and macOS have ICMP sockets for users, Windows a call.
// Blocks until the answer or the time limit: for worker threads.
namespace Icmp {

struct Probe
{
    QHostAddress to;
    int size = 56;       // bytes after the ICMP header
    int hops = 0;        // time to live; 0: the system's
    bool whole = false;  // never in pieces (don't fragment)
    bool udp = false;    // a UDP packet to a closed port instead (Linux)
    int timeoutMs = 1000;
};

struct Reply
{
    enum class Kind {
        Answer,      // the host itself
        Expired,     // a router on the way: the hops were used up
        TooBig,      // does not fit whole
        Unreachable, // someone on the way says so (text)
        Lost,        // nothing came
        Problem      // could not be sent (text)
    } kind = Kind::Lost;
    QString from;
    double milliseconds = 0;
    int hops = -1; // left in the answer
    int mtu = 0;   // TooBig: what fits, when told
    QString text;
};

// Whether this user may send ICMP here; *problem says why not.
bool allowed(QString *problem);
bool udpPossible();
Reply send(const Probe &probe);

}
