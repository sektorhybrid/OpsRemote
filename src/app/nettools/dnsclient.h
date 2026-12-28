// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "dnsmessage.h"

#include <QObject>

#include <functional>

class ToolPlace;

namespace Dns {

struct Question
{
    QString server; // an address or a name, with :port if not the usual one
    QString name;
    quint16 type = A;
    QString transport; // udp (TCP when the answer is too long), tcp, tls
    bool recursion = true;
    bool chaos = false;
};

struct Outcome
{
    Message message; // valid: the server answered
    QString error;
    QString transport; // as it was in the end: UDP, TCP, TLS
    QString note;      // TLS: whether the certificate is trusted
    double milliseconds = 0;
};

// Asks once (UDP: again after two seconds, twice). From a server's place
// always over a connection. Deleting context ends it.
void ask(ToolPlace *place, QObject *context, const Question &question, std::function<void(const Outcome &)> answer);
// The first DNS server of the place; empty: none known.
QString systemServer(const ToolPlace *place);
QString lifeText(quint32 seconds);

}
