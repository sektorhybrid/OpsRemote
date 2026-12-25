// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "tcpsocket.h"

#include <QByteArray>
#include <QList>

// What tcpsocket.cpp needs from each system (tcpsocket_unix.cpp,
// tcpsocket_windows.cpp).
namespace TcpSocket::Native {

// The host's addresses with the port, each a sockaddr; empty when not found.
QList<QByteArray> lookUp(const QString &host, quint16 port);
// A connected socket (not blocking), or Invalid with the reason.
Handle connectOne(const QByteArray &address, int milliseconds, QString *error);

inline QString refusedText() { return QStringLiteral("Connection refused"); }
inline QString timedOutText() { return QStringLiteral("Connection timed out"); }

}
