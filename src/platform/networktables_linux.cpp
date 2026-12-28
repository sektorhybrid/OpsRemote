// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "networktables.h"
#include "programreaders.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QHostAddress>
#include <QtEndian>

#include <linux/neighbour.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <net/if.h>
#include <sys/socket.h>
#include <unistd.h>

namespace NetworkTables {

namespace {

QString readFile(const char *path)
{
    QFile file(QString::fromLatin1(path));
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

// Which program has a socket, by its inode: ours, or all for root.
QHash<qint64, QPair<qint64, QString>> owners()
{
    QHash<qint64, QPair<qint64, QString>> result;
    const auto processes = QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &process : processes) {
        bool number = false;
        const qint64 pid = process.toLongLong(&number);
        if (!number)
            continue;
        const QString folder = QStringLiteral("/proc/%1/fd").arg(process);
        QString name;
        const auto files = QDir(folder).entryList(QDir::Files | QDir::System | QDir::NoDotAndDotDot);
        for (const QString &file : files) {
            char target[64];
            const auto size = ::readlink(QFile::encodeName(folder + QLatin1Char('/') + file).constData(), target, sizeof target - 1);
            if (size <= 9 || qstrncmp(target, "socket:[", 8) != 0)
                continue;
            if (name.isEmpty())
                name = readFile(QStringLiteral("/proc/%1/comm").arg(process).toLatin1().constData()).trimmed();
            result.insert(QByteArray(target + 8, int(size) - 9).toLongLong(), {pid, name});
        }
    }
    return result;
}

}

QList<SocketEntry> sockets(QString *problem)
{
    QString text;
    for (const char *name : {"tcp", "tcp6", "udp", "udp6"})
        text += QStringLiteral("== %1\n").arg(QLatin1String(name)) + readFile((QByteArray("/proc/net/") + name).constData());
    auto entries = ProgramOutput::readProcSockets(text);
    const auto programs = owners();
    int unknown = 0;
    for (auto &entry : entries) {
        const auto owner = programs.value(-entry.pid);
        entry.pid = owner.first;
        entry.program = owner.second;
        unknown += owner.first == 0 ? 1 : 0;
    }
    if (unknown > 0)
        *problem = QStringLiteral("Programs of other users are not named.");
    return entries;
}

QList<NeighbourEntry> neighbours(QString *problem)
{
    QList<NeighbourEntry> entries;
    const int handle = ::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_ROUTE);
    struct
    {
        nlmsghdr header;
        ndmsg message;
    } request{};
    request.header.nlmsg_len = NLMSG_LENGTH(sizeof(ndmsg));
    request.header.nlmsg_type = RTM_GETNEIGH;
    request.header.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
    if (handle < 0 || ::send(handle, &request, request.header.nlmsg_len, 0) < 0) {
        *problem = QStringLiteral("The system did not give its neighbours.");
        if (handle >= 0)
            ::close(handle);
        return entries;
    }
    timeval limit{2, 0};
    setsockopt(handle, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    alignas(nlmsghdr) char buffer[32768];
    for (bool done = false; !done;) {
        auto size = ::recv(handle, buffer, sizeof buffer, 0);
        if (size <= 0)
            break;
        for (auto *header = reinterpret_cast<nlmsghdr *>(buffer); NLMSG_OK(header, size); header = NLMSG_NEXT(header, size)) {
            if (header->nlmsg_type == NLMSG_DONE || header->nlmsg_type == NLMSG_ERROR) {
                done = true;
                break;
            }
            auto *message = static_cast<ndmsg *>(NLMSG_DATA(header));
            NeighbourEntry entry;
            char name[IF_NAMESIZE] = "";
            entry.card = QString::fromLatin1(if_indextoname(unsigned(message->ndm_ifindex), name) ? name : "");
            auto length = int(header->nlmsg_len - NLMSG_LENGTH(sizeof(ndmsg)));
            for (auto *part = reinterpret_cast<rtattr *>(reinterpret_cast<char *>(message) + NLMSG_ALIGN(sizeof(ndmsg))); RTA_OK(part, length); part = RTA_NEXT(part, length)) {
                const QByteArray bytes(static_cast<char *>(RTA_DATA(part)), int(RTA_PAYLOAD(part)));
                if (part->rta_type == NDA_LLADDR && bytes.size() == 6)
                    entry.mac = QString::fromLatin1(bytes.toHex(':'));
                else if (part->rta_type == NDA_DST && bytes.size() == 4)
                    entry.address = QHostAddress(qFromBigEndian<quint32>(bytes.constData())).toString();
                else if (part->rta_type == NDA_DST && bytes.size() == 16)
                    entry.address = QHostAddress(reinterpret_cast<const quint8 *>(bytes.constData())).toString();
            }
            // Multicast and the like: no neighbours.
            if (message->ndm_state & NUD_NOARP || entry.address.isEmpty())
                continue;
            entry.state = message->ndm_state & (NUD_REACHABLE | NUD_DELAY | NUD_PROBE) ? QStringLiteral("in use")
                          : message->ndm_state & NUD_STALE ? QStringLiteral("known")
                          : message->ndm_state & NUD_PERMANENT ? QStringLiteral("fixed") : QStringLiteral("does not answer");
            entries << entry;
        }
    }
    ::close(handle);
    return entries;
}

QList<RouteEntry> routes(QString *)
{
    auto entries = ProgramOutput::readProcRoutes(readFile("/proc/net/route"));
    // destination prefix source prefix next-hop metric use ref flags card
    const auto lines = readFile("/proc/net/ipv6_route").split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    const auto address = [](const QString &hex) {
        const auto bytes = QByteArray::fromHex(hex.toLatin1());
        return bytes.size() == 16 ? QHostAddress(reinterpret_cast<const quint8 *>(bytes.constData())).toString() : QString();
    };
    for (const QString &line : lines) {
        const auto parts = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        const uint flags = parts.value(8).toUInt(nullptr, 16);
        // Only routes in use, without our own addresses (local), multicast
        // and the "unreachable" one at the end.
        if (parts.size() < 10 || !(flags & 1) || flags & 0x80000000u || flags & 0x0200 || parts[0].startsWith(QStringLiteral("ff")))
            continue;
        const int prefix = parts[1].toInt(nullptr, 16);
        const QString gateway = address(parts[4]);
        entries << RouteEntry{prefix == 0 ? QStringLiteral("default") : QStringLiteral("%1/%2").arg(address(parts[0])).arg(prefix),
                              gateway == QStringLiteral("::") ? QString() : gateway, parts[9], int(parts[5].toUInt(nullptr, 16))};
    }
    return entries;
}

QStringList dnsServers()
{
    QStringList servers;
    for (const QString &line : readFile("/etc/resolv.conf").split(QLatin1Char('\n'))) {
        const auto parts = line.simplified().split(QLatin1Char(' '));
        if (parts.value(0) == QStringLiteral("nameserver") && parts.size() > 1 && !servers.contains(parts[1]))
            servers << parts[1];
    }
    return servers;
}

}
