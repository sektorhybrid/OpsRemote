// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QAbstractSocket>
#include <QObject>
#include <QPointer>

#include <utility>

#ifdef Q_OS_MACOS
#include <cerrno>
#include <sys/socket.h>
#endif

// Use these instead of QTcpSocket::connected and waitForConnected(). On macOS
// Qt reports a refused connection as connected first: it asks for the result
// with a second connect(), which macOS answers with "already connected" (Qt
// 6.8.5, macOS 15.8; not on Linux or Windows). A closed port looked open:
// green dots, "open" in the port scan, "answers" in SSH Tunnels. In a program
// with windows the reason is then lost too (the system's event loop reads it
// first), and Telnet said "The server closed the connection".

namespace TcpConnected {

// Whether a socket that says it is connected is: a refused one has no peer.
inline bool really([[maybe_unused]] const QAbstractSocket *socket)
{
#ifdef Q_OS_MACOS
    return socket->peerPort() != 0;
#else
    return true;
#endif
}

// Gives a socket that is not really connected the error it should have had.
inline void setRefused([[maybe_unused]] QAbstractSocket *socket)
{
#ifdef Q_OS_MACOS
    // Both setters are protected in Qt.
    struct Setters : QAbstractSocket
    {
        using QAbstractSocket::setSocketError;
        using QIODevice::setErrorString;
    };
    int error = 0;
    socklen_t length = sizeof error;
    if (getsockopt(int(socket->socketDescriptor()), SOL_SOCKET, SO_ERROR, &error, &length) != 0 || error == 0)
        error = ECONNREFUSED;
    (socket->*(&Setters::setSocketError))(error == ECONNREFUSED ? QAbstractSocket::ConnectionRefusedError
                                                                : QAbstractSocket::NetworkError);
    (socket->*(&Setters::setErrorString))(qt_error_string(error));
#endif
}

} // namespace TcpConnected

// Calls `connected` once the connection stands; a refused one only emits
// errorOccurred, as on the other systems. Once per socket.
template<typename Function>
QMetaObject::Connection onTcpConnected(QAbstractSocket *socket, const QObject *context, Function connected)
{
    return QObject::connect(socket, &QAbstractSocket::connected, context,
                            [socket, connected = std::move(connected)]() mutable {
                                if (TcpConnected::really(socket)) {
                                    connected();
                                    return;
                                }
                                TcpConnected::setRefused(socket);
                                const QPointer<QAbstractSocket> alive(socket);
                                emit socket->errorOccurred(socket->error());
                                if (alive)
                                    alive->abort();
                            });
}

// waitForConnected(); false also for a refused one, with its errorString().
inline bool waitForTcpConnected(QAbstractSocket *socket, int milliseconds)
{
    if (!socket->waitForConnected(milliseconds))
        return false;
    if (TcpConnected::really(socket))
        return true;
    TcpConnected::setRefused(socket);
    return false;
}
