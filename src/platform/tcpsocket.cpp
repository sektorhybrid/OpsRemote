// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "tcpsocket.h"
#include "tcpsocket_p.h"

#include <QDeadlineTimer>

#include <algorithm>

namespace TcpSocket {

Handle connectTo(const QString &host, quint16 port, int milliseconds, QString *error)
{
    const auto addresses = Native::lookUp(host, port);
    if (addresses.isEmpty()) {
        *error = QStringLiteral("Host not found");
        return Invalid;
    }
    // An address that does not answer leaves time for the ones after it.
    constexpr qint64 LeastPerAddress = 3000;
    const QDeadlineTimer deadline(milliseconds);
    for (qsizetype index = 0; index < addresses.size(); ++index) {
        const qint64 left = deadline.remainingTime();
        if (index > 0 && left == 0)
            break;
        const qint64 share = std::min(left, std::max(left / (addresses.size() - index), LeastPerAddress));
        const Handle socket = Native::connectOne(addresses.at(index), int(share), error);
        if (socket == Invalid)
            continue;
        if (setBlocking(socket, true))
            return socket;
        *error = QStringLiteral("Could not prepare the connection");
        close(socket);
    }
    return Invalid;
}

}
