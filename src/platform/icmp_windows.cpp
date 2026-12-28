// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "icmp.h"

#include <QElapsedTimer>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>

#include <cstring>

namespace Icmp {

namespace {

QString statusText(DWORD status)
{
    switch (status) {
    case IP_DEST_NET_UNREACHABLE: return QStringLiteral("network unreachable");
    case IP_DEST_HOST_UNREACHABLE: return QStringLiteral("the host does not answer its router");
    case IP_DEST_PORT_UNREACHABLE: return QStringLiteral("port closed");
    case IP_DEST_PROT_UNREACHABLE: return QStringLiteral("forbidden by a firewall");
    default: return qt_error_string(int(status));
    }
}

void setStatus(Reply *reply, DWORD status)
{
    using Kind = Reply::Kind;
    switch (status) {
    case IP_SUCCESS: reply->kind = Kind::Answer; break;
    case IP_TTL_EXPIRED_TRANSIT:
    case IP_TTL_EXPIRED_REASSEM: reply->kind = Kind::Expired; break;
    case IP_PACKET_TOO_BIG: reply->kind = Kind::TooBig; break;
    case IP_REQ_TIMED_OUT: reply->kind = Kind::Lost; break;
    default:
        reply->kind = status >= IP_DEST_NET_UNREACHABLE && status <= IP_DEST_PORT_UNREACHABLE ? Kind::Unreachable : Kind::Problem;
        reply->text = statusText(status);
    }
}

}

bool allowed(QString *)
{
    return true;
}

bool udpPossible()
{
    return false;
}

Reply send(const Probe &probe)
{
    Reply reply;
    const bool v6 = probe.to.protocol() == QAbstractSocket::IPv6Protocol;
    const HANDLE handle = v6 ? Icmp6CreateFile() : IcmpCreateFile();
    if (handle == INVALID_HANDLE_VALUE) {
        reply.kind = Reply::Kind::Problem;
        reply.text = qt_error_string(int(GetLastError()));
        return reply;
    }
    QByteArray data;
    for (int i = 0; i < probe.size; ++i)
        data.append(char('a' + i % 23));
    IP_OPTION_INFORMATION options{};
    options.Ttl = UCHAR(probe.hops > 0 ? probe.hops : 128);
    options.Flags = probe.whole ? IP_FLAG_DF : 0;
    QByteArray buffer(int(sizeof(ICMPV6_ECHO_REPLY) + sizeof(ICMP_ECHO_REPLY)) + probe.size + 8 + 64, '\0');
    QElapsedTimer clock;
    clock.start();
    DWORD count = 0;
    if (v6) {
        sockaddr_in6 from{}, to{};
        from.sin6_family = to.sin6_family = AF_INET6;
        const auto bytes = probe.to.toIPv6Address();
        std::memcpy(&to.sin6_addr, &bytes, 16);
        to.sin6_scope_id = probe.to.scopeId().toUInt();
        count = Icmp6SendEcho2(handle, nullptr, nullptr, nullptr, &from, &to, data.data(), WORD(data.size()), &options,
                               buffer.data(), DWORD(buffer.size()), DWORD(probe.timeoutMs));
    } else {
        count = IcmpSendEcho(handle, htonl(probe.to.toIPv4Address()), data.data(), WORD(data.size()), &options,
                             buffer.data(), DWORD(buffer.size()), DWORD(probe.timeoutMs));
    }
    const DWORD error = count == 0 ? GetLastError() : 0;
    const double took = double(clock.nsecsElapsed()) / 1e6;
    IcmpCloseHandle(handle);
    if (count == 0) {
        setStatus(&reply, error);
        return reply;
    }
    reply.milliseconds = took;
    if (v6) {
        const auto *answer = reinterpret_cast<const ICMPV6_ECHO_REPLY *>(buffer.constData());
        Q_IPV6ADDR bytes;
        std::memcpy(&bytes, answer->Address.sin6_addr, 16);
        reply.from = QHostAddress(bytes).toString();
        setStatus(&reply, answer->Status);
    } else {
        const auto *answer = reinterpret_cast<const ICMP_ECHO_REPLY *>(buffer.constData());
        reply.from = QHostAddress(ntohl(answer->Address)).toString();
        reply.hops = answer->Status == IP_SUCCESS ? answer->Options.Ttl : -1;
        setStatus(&reply, answer->Status);
    }
    return reply;
}

}
