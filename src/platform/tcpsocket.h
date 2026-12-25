// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QString>

// A plain TCP connection for a library that takes over the socket (libssh):
// opened the same way on every system, directly, to a proxy or to a jump
// host's local port. libssh's own way misses a refused connection on Windows
// (it says "Timeout" once the whole time is up) and keeps only one address of
// a name. Code that keeps its connection uses QTcpSocket (tcpconnected.h).
namespace TcpSocket {

using Handle = qintptr;   // SOCKET on Windows, a file descriptor elsewhere
inline constexpr Handle Invalid = -1;

// A connected, blocking socket, or Invalid with the reason in *error (worded
// as Qt does, the same for every protocol). Tries every address of the host,
// all of them together within the time given. Blocks: for worker threads.
Handle connectTo(const QString &host, quint16 port, int milliseconds, QString *error);
bool setBlocking(Handle socket, bool blocking);
void close(Handle socket);

}
