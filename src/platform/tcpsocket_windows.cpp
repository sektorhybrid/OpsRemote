// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "tcpsocket_p.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <cstring>

namespace TcpSocket {

bool setBlocking(Handle socket, bool blocking)
{
    u_long nonBlocking = blocking ? 0 : 1;
    return ioctlsocket(SOCKET(socket), FIONBIO, &nonBlocking) == 0;
}

void close(Handle socket)
{
    closesocket(SOCKET(socket));
}

namespace Native {

QList<QByteArray> lookUp(const QString &host, quint16 port)
{
    // Counted by Windows; kept for the program's life, as Qt and libssh do.
    static const bool started = [] {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    QList<QByteArray> addresses;
    ADDRINFOW hints {};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    ADDRINFOW *found = nullptr;
    const QString service = QString::number(port);
    if (!started
        || GetAddrInfoW(reinterpret_cast<const wchar_t *>(host.utf16()),
                        reinterpret_cast<const wchar_t *>(service.utf16()), &hints, &found) != 0)
        return addresses;
    for (auto *entry = found; entry; entry = entry->ai_next)
        addresses.append(QByteArray(reinterpret_cast<const char *>(entry->ai_addr), qsizetype(entry->ai_addrlen)));
    FreeAddrInfoW(found);
    return addresses;
}

static QString reason(int code)
{
    return code == WSAECONNREFUSED ? refusedText() : code == WSAETIMEDOUT ? timedOutText() : qt_error_string(code);
}

Handle connectOne(const QByteArray &address, int milliseconds, QString *error)
{
    sockaddr_storage target {};
    memcpy(&target, address.constData(), size_t(address.size()));
    const SOCKET socket = ::socket(target.ss_family, SOCK_STREAM, IPPROTO_TCP);
    if (socket == INVALID_SOCKET) {
        *error = reason(WSAGetLastError());
        return Invalid;
    }
    const auto fail = [&](int code) {
        *error = reason(code);
        closesocket(socket);
        return Invalid;
    };
    // Kept from programs started meanwhile: their copy would hold the
    // connection open after it was closed here.
    if (!SetHandleInformation(HANDLE(socket), HANDLE_FLAG_INHERIT, 0))
        return fail(int(GetLastError()));
    if (!setBlocking(Handle(socket), false))
        return fail(WSAGetLastError());
    if (::connect(socket, reinterpret_cast<const sockaddr *>(&target), int(address.size())) == 0)
        return Handle(socket);
    if (WSAGetLastError() != WSAEWOULDBLOCK)
        return fail(WSAGetLastError());
    // Windows reports success in the second list and a failure only in the
    // third one: without it a refused connection looks like no answer.
    fd_set connected, failed;
    FD_ZERO(&connected);
    FD_ZERO(&failed);
    FD_SET(socket, &connected);
    FD_SET(socket, &failed);
    const timeval limit {milliseconds / 1000, (milliseconds % 1000) * 1000};
    const int ready = select(0, nullptr, &connected, &failed, &limit);
    if (ready == SOCKET_ERROR)
        return fail(WSAGetLastError());
    if (ready == 0)
        return fail(WSAETIMEDOUT);
    int code = 0;
    int length = sizeof code;
    if (getsockopt(socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&code), &length) != 0)
        return fail(WSAGetLastError());
    return code == 0 && FD_ISSET(socket, &connected) ? Handle(socket) : fail(code ? code : WSAECONNREFUSED);
}

}
}
