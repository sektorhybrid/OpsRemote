// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "tcpsocket_p.h"

#include <QDeadlineTimer>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace TcpSocket {

bool setBlocking(Handle socket, bool blocking)
{
    const int flags = fcntl(int(socket), F_GETFL);
    return flags >= 0
           && fcntl(int(socket), F_SETFL, blocking ? flags & ~O_NONBLOCK : flags | O_NONBLOCK) == 0;
}

void close(Handle socket)
{
    ::close(int(socket));
}

namespace Native {

QList<QByteArray> lookUp(const QString &host, quint16 port)
{
    addrinfo hints {};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    addrinfo *found = nullptr;
    QList<QByteArray> addresses;
    if (getaddrinfo(host.toUtf8().constData(), QByteArray::number(port).constData(), &hints, &found) != 0)
        return addresses;
    for (auto *entry = found; entry; entry = entry->ai_next)
        addresses.append(QByteArray(reinterpret_cast<const char *>(entry->ai_addr), entry->ai_addrlen));
    freeaddrinfo(found);
    return addresses;
}

static QString reason(int code)
{
    return code == ECONNREFUSED ? refusedText() : code == ETIMEDOUT ? timedOutText() : qt_error_string(code);
}

Handle connectOne(const QByteArray &address, int milliseconds, QString *error)
{
    sockaddr_storage target {};
    memcpy(&target, address.constData(), size_t(address.size()));
    const int socket = ::socket(target.ss_family, SOCK_STREAM, IPPROTO_TCP);
    if (socket < 0) {
        *error = reason(errno);
        return Invalid;
    }
    const auto fail = [&](int code) {
        *error = reason(code);
        ::close(socket);
        return Invalid;
    };
    // Kept from programs started meanwhile (a local shell): their copy would
    // hold the connection open after it was closed here.
    if (fcntl(socket, F_SETFD, FD_CLOEXEC) != 0 || !setBlocking(socket, false))
        return fail(errno);
    if (::connect(socket, reinterpret_cast<const sockaddr *>(&target), socklen_t(address.size())) == 0)
        return socket;
    if (errno != EINPROGRESS && errno != EINTR)
        return fail(errno);
    const QDeadlineTimer deadline(milliseconds);
    pollfd wait {socket, POLLOUT, 0};
    int ready;
    do {
        ready = ::poll(&wait, 1, int(deadline.remainingTime()));
    } while (ready < 0 && errno == EINTR);
    if (ready < 0)
        return fail(errno);
    if (ready == 0)
        return fail(ETIMEDOUT);
    int code = 0;
    socklen_t length = sizeof code;
    if (getsockopt(socket, SOL_SOCKET, SO_ERROR, &code, &length) != 0)
        return fail(errno);
    return code == 0 ? Handle(socket) : fail(code);
}

}
}
