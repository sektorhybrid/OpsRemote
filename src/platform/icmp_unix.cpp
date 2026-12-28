// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// macOS names IPV6_RECVHOPLIMIT, IPV6_DONTFRAG and IPV6_HOPLIMIT only when
// asked to, before its headers are read; other systems ignore this.
#define __APPLE_USE_RFC_3542

#include "icmp.h"

#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QtEndian>

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netinet/icmp6.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <netinet/ip_icmp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#ifdef Q_OS_LINUX
#include <linux/errqueue.h>
#endif

namespace Icmp {

namespace {

constexpr int V6Header = 40;

socklen_t toNative(const QHostAddress &address, quint16 port, sockaddr_storage *storage)
{
    std::memset(storage, 0, sizeof *storage);
    if (address.protocol() == QAbstractSocket::IPv6Protocol) {
        auto *native = reinterpret_cast<sockaddr_in6 *>(storage);
        native->sin6_family = AF_INET6;
        native->sin6_port = htons(port);
        const auto bytes = address.toIPv6Address();
        std::memcpy(&native->sin6_addr, &bytes, 16);
        native->sin6_scope_id = address.scopeId().toUInt();
        return sizeof(sockaddr_in6);
    }
    auto *native = reinterpret_cast<sockaddr_in *>(storage);
    native->sin_family = AF_INET;
    native->sin_port = htons(port);
    native->sin_addr.s_addr = htonl(address.toIPv4Address());
    return sizeof(sockaddr_in);
}

QString toText(const void *address)
{
    return QHostAddress(static_cast<const sockaddr *>(address)).toString();
}

quint16 checksum(const QByteArray &data)
{
    quint32 sum = 0;
    for (qsizetype i = 0; i < data.size(); i += 2)
        sum += quint32(quint8(data.at(i))) << 8 | (i + 1 < data.size() ? quint8(data.at(i + 1)) : 0);
    while (sum >> 16)
        sum = (sum & 0xffff) + (sum >> 16);
    return quint16(~sum);
}

void set(int socket, int level, int option, int value)
{
    setsockopt(socket, level, option, &value, sizeof value);
}

QString unreachableText(bool v6, int code)
{
    if (v6) {
        switch (code) {
        case 0: return QStringLiteral("no route to it");
        case 1: return QStringLiteral("forbidden by a firewall");
        case 3: return QStringLiteral("the host does not answer its router");
        case 4: return QStringLiteral("port closed");
        }
    } else {
        switch (code) {
        case 0: return QStringLiteral("network unreachable");
        case 1: return QStringLiteral("the host does not answer its router");
        case 3: return QStringLiteral("port closed");
        case 9:
        case 10:
        case 13: return QStringLiteral("forbidden by a firewall");
        }
    }
    return QStringLiteral("unreachable (code %1)").arg(code);
}

// What an ICMP error means for the probe it is about.
void setError(Reply *reply, bool v6, int type, int code, int mtu, bool udp)
{
    const bool expired = v6 ? type == ICMP6_TIME_EXCEEDED : type == ICMP_TIMXCEED;
    const bool tooBig = v6 ? type == ICMP6_PACKET_TOO_BIG : type == ICMP_UNREACH && code == ICMP_UNREACH_NEEDFRAG;
    const bool closed = code == (v6 ? ICMP6_DST_UNREACH_NOPORT : ICMP_UNREACH_PORT) && type == (v6 ? ICMP6_DST_UNREACH : ICMP_UNREACH);
    if (expired) {
        reply->kind = Reply::Kind::Expired;
    } else if (tooBig) {
        reply->kind = Reply::Kind::TooBig;
        reply->mtu = mtu;
    } else if (udp && closed) {
        reply->kind = Reply::Kind::Answer;
    } else {
        reply->kind = Reply::Kind::Unreachable;
        reply->text = unreachableText(v6, code);
    }
}

}

bool allowed(QString *problem)
{
    const int handle = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_ICMP);
    if (handle >= 0) {
        ::close(handle);
        return true;
    }
    *problem = QStringLiteral("This system does not let programs of normal users send pings (net.ipv4.ping_group_range).");
    return false;
}

bool udpPossible()
{
#ifdef Q_OS_LINUX
    return true;
#else
    // The answers go to programs of the administrator only.
    return false;
#endif
}

Reply send(const Probe &probe)
{
    Reply reply;
    const bool v6 = probe.to.protocol() == QAbstractSocket::IPv6Protocol;
    const auto failed = [&](int error) {
        reply.kind = error == EMSGSIZE ? Reply::Kind::TooBig : Reply::Kind::Problem;
        reply.text = error == EACCES || error == EPERM ? QStringLiteral("not allowed by this system")
                                                       : QString::fromLocal8Bit(std::strerror(error));
        return reply;
    };
    const int handle = ::socket(v6 ? AF_INET6 : AF_INET, SOCK_DGRAM,
                                probe.udp ? IPPROTO_UDP : v6 ? int(IPPROTO_ICMPV6) : int(IPPROTO_ICMP));
    if (handle < 0)
        return failed(errno);
    struct Closer
    {
        int handle;
        ~Closer() { ::close(handle); }
    } closer{handle};
    fcntl(handle, F_SETFD, FD_CLOEXEC);
    const int level = v6 ? int(IPPROTO_IPV6) : int(IPPROTO_IP);
    if (probe.hops > 0)
        set(handle, level, v6 ? IPV6_UNICAST_HOPS : IP_TTL, probe.hops);
    set(handle, level, v6 ? IPV6_RECVHOPLIMIT : IP_RECVTTL, 1);
    // Room for the biggest packets.
    set(handle, SOL_SOCKET, SO_SNDBUF, 262144);
    set(handle, SOL_SOCKET, SO_RCVBUF, 262144);
#ifdef Q_OS_LINUX
    set(handle, level, v6 ? IPV6_RECVERR : IP_RECVERR, 1);
    set(handle, level, v6 ? IPV6_MTU_DISCOVER : IP_MTU_DISCOVER, probe.whole ? IP_PMTUDISC_PROBE : IP_PMTUDISC_DONT);
#else
    set(handle, level, v6 ? IPV6_DONTFRAG : IP_DONTFRAG, probe.whole ? 1 : 0);
#endif

    const auto id = quint16(QRandomGenerator::global()->bounded(1, 65536));
    const auto sequence = quint16(QRandomGenerator::global()->bounded(1, 65536));
    QByteArray packet;
    if (!probe.udp) {
        packet.append(char(v6 ? ICMP6_ECHO_REQUEST : ICMP_ECHO)).append('\0').append(2, '\0');
        packet.append(char(id >> 8)).append(char(id & 0xff)).append(char(sequence >> 8)).append(char(sequence & 0xff));
    }
    for (int i = 0; i < probe.size; ++i)
        packet.append(char('a' + i % 23));
    if (!probe.udp && !v6) {
        const quint16 sum = checksum(packet);
        packet[2] = char(sum >> 8);
        packet[3] = char(sum & 0xff);
    }

    sockaddr_storage target;
    const auto port = quint16(33434 + QRandomGenerator::global()->bounded(90));
    const socklen_t length = toNative(probe.to, probe.udp ? port : 0, &target);
#ifdef Q_OS_LINUX
    if (::connect(handle, reinterpret_cast<sockaddr *>(&target), length) != 0)
        return failed(errno);
    const auto sent = [&] { return ::send(handle, packet.constData(), size_t(packet.size()), 0); };
#else
    const auto sent = [&] {
        return ::sendto(handle, packet.constData(), size_t(packet.size()), 0, reinterpret_cast<sockaddr *>(&target), length);
    };
#endif
    QElapsedTimer clock;
    clock.start();
    if (sent() < 0) {
        const int error = errno;
        failed(error);
#ifdef Q_OS_LINUX
        int mtu = 0;
        socklen_t size = sizeof mtu;
        if (error == EMSGSIZE && getsockopt(handle, level, v6 ? IPV6_MTU : IP_MTU, &mtu, &size) == 0)
            reply.mtu = mtu;
#endif
        return reply;
    }

    QByteArray buffer(66000, '\0');
    char control[512];
    for (;;) {
        const qint64 left = probe.timeoutMs - clock.elapsed();
        if (left <= 0)
            return reply;
        pollfd wait{handle, POLLIN, 0};
        const int ready = ::poll(&wait, 1, int(left));
        if (ready < 0 && errno != EINTR)
            return failed(errno);
        if (ready <= 0)
            continue;
        const double took = double(clock.nsecsElapsed()) / 1e6;
        sockaddr_storage from{};
        iovec part{buffer.data(), size_t(buffer.size())};
        msghdr message{};
        message.msg_name = &from;
        message.msg_namelen = sizeof from;
        message.msg_iov = &part;
        message.msg_iovlen = 1;
        message.msg_control = control;
        message.msg_controllen = sizeof control;
#ifdef Q_OS_LINUX
        if (wait.revents & POLLERR) {
            if (::recvmsg(handle, &message, MSG_ERRQUEUE | MSG_DONTWAIT) < 0) {
                int error = 0;
                socklen_t size = sizeof error;
                getsockopt(handle, SOL_SOCKET, SO_ERROR, &error, &size);
                if (error != 0 && error != EHOSTUNREACH)
                    return failed(error);
                continue;
            }
            for (cmsghdr *header = CMSG_FIRSTHDR(&message); header; header = CMSG_NXTHDR(&message, header)) {
                if (!((header->cmsg_level == IPPROTO_IP && header->cmsg_type == IP_RECVERR)
                      || (header->cmsg_level == IPPROTO_IPV6 && header->cmsg_type == IPV6_RECVERR)))
                    continue;
                sock_extended_err error;
                std::memcpy(&error, CMSG_DATA(header), sizeof error);
                if (error.ee_origin == SO_EE_ORIGIN_LOCAL) {
                    failed(int(error.ee_errno));
                    reply.mtu = int(error.ee_info);
                    return reply;
                }
                reply.from = toText(CMSG_DATA(header) + sizeof error);
                reply.milliseconds = took;
                setError(&reply, v6, error.ee_type, error.ee_code, int(error.ee_info), probe.udp);
                return reply;
            }
            continue;
        }
#endif
        const auto count = ::recvmsg(handle, &message, MSG_DONTWAIT);
        if (count <= 0)
            continue;
        if (message.msg_controllen > 0) {
            for (cmsghdr *header = CMSG_FIRSTHDR(&message); header; header = CMSG_NXTHDR(&message, header)) {
                const bool hopLimit = header->cmsg_level == IPPROTO_IPV6 && header->cmsg_type == IPV6_HOPLIMIT;
                const bool ttl = header->cmsg_level == IPPROTO_IP && (header->cmsg_type == IP_TTL || header->cmsg_type == IP_RECVTTL);
                if (hopLimit || (ttl && header->cmsg_len >= CMSG_LEN(sizeof(int))))
                    std::memcpy(&reply.hops, CMSG_DATA(header), sizeof(int));
                else if (ttl)
                    reply.hops = *CMSG_DATA(header);
            }
        }
        qsizetype at = 0;
#ifndef Q_OS_LINUX
        // macOS leaves the IPv4 header in front.
        if (!v6 && count >= 20 && (quint8(buffer.at(0)) >> 4) == 4) {
            reply.hops = quint8(buffer.at(8));
            at = (quint8(buffer.at(0)) & 0xf) * 4;
        }
#endif
        const auto byte = [&](qsizetype i) { return at + i < count ? int(quint8(buffer.at(at + i))) : 0; };
        const auto matches = [&](qsizetype i) {
            return (byte(i) << 8 | byte(i + 1)) == id && (byte(i + 2) << 8 | byte(i + 3)) == sequence;
        };
        reply.milliseconds = took;
        reply.from = toText(&from);
        if (probe.udp) {
            reply.kind = Reply::Kind::Answer;
            return reply;
        }
        if (byte(0) == (v6 ? ICMP6_ECHO_REPLY : ICMP_ECHOREPLY)) {
#ifdef Q_OS_LINUX
            // The system gives us only the answers to our own socket.
            const bool ours = (byte(6) << 8 | byte(7)) == sequence;
#else
            const bool ours = matches(4);
#endif
            if (!ours)
                continue;
            reply.kind = Reply::Kind::Answer;
            return reply;
        }
#ifndef Q_OS_LINUX
        // An error about a packet: ours when it quotes our numbers.
        const bool error = v6 ? byte(0) < 128 : byte(0) == ICMP_UNREACH || byte(0) == ICMP_TIMXCEED;
        const qsizetype quoted = 8 + (v6 ? V6Header : (byte(8) & 0xf) * 4);
        if (error && matches(quoted + 4)) {
            const int mtu = v6 ? byte(4) << 24 | byte(5) << 16 | byte(6) << 8 | byte(7) : byte(6) << 8 | byte(7);
            setError(&reply, v6, byte(0), byte(1), mtu, false);
            return reply;
        }
#else
        Q_UNUSED(matches);
        Q_UNUSED(V6Header);
#endif
    }
}

}
