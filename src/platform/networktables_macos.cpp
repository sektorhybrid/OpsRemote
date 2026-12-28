// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "networktables.h"

#include <QFile>
#include <QHostAddress>

#include <arpa/inet.h>
#include <libproc.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <net/route.h>
#include <netinet/in.h>
#include <netinet/tcp_fsm.h>
#include <sys/proc_info.h>
#include <sys/socket.h>
#include <sys/sysctl.h>

#include <cstring>

namespace NetworkTables {

namespace {

QByteArray routingTable(int what, int flags)
{
    int name[] = {CTL_NET, PF_ROUTE, 0, 0, what, flags};
    size_t size = 0;
    if (sysctl(name, 6, nullptr, &size, nullptr, 0) != 0)
        return {};
    size += size / 4 + 4096; // it may grow meanwhile
    QByteArray data(int(size), '\0');
    if (sysctl(name, 6, data.data(), &size, nullptr, 0) != 0)
        return {};
    data.truncate(int(size));
    return data;
}

// The addresses after a routing message, by their RTAX_ place.
void addressesOf(const rt_msghdr *header, const sockaddr *(&found)[RTAX_MAX])
{
    const char *at = reinterpret_cast<const char *>(header + 1);
    const char *end = reinterpret_cast<const char *>(header) + header->rtm_msglen;
    for (int i = 0; i < RTAX_MAX; ++i) {
        found[i] = nullptr;
        if (!(header->rtm_addrs & (1 << i)) || at >= end)
            continue;
        found[i] = reinterpret_cast<const sockaddr *>(at);
        const int size = found[i]->sa_len;
        at += size > 0 ? (size + 3) & ~3 : 4;
    }
}

QHostAddress addressOf(const sockaddr *address)
{
    if (!address || address->sa_len == 0)
        return {};
    if (address->sa_family == AF_INET6) {
        sockaddr_in6 copy{};
        std::memcpy(&copy, address, qMin(sizeof copy, size_t(address->sa_len)));
        // The card's number is hidden in link-local addresses.
        if (IN6_IS_ADDR_LINKLOCAL(&copy.sin6_addr) || IN6_IS_ADDR_MC_LINKLOCAL(&copy.sin6_addr))
            copy.sin6_addr.s6_addr[2] = copy.sin6_addr.s6_addr[3] = 0;
        Q_IPV6ADDR bytes;
        std::memcpy(&bytes, &copy.sin6_addr, 16);
        return QHostAddress(bytes);
    }
    if (address->sa_family == AF_INET) {
        sockaddr_in copy{};
        std::memcpy(&copy, address, qMin(sizeof copy, size_t(address->sa_len)));
        return QHostAddress(ntohl(copy.sin_addr.s_addr));
    }
    return {};
}

// A mask is cut after its last byte that is not zero.
int prefixOf(const sockaddr *mask, bool v6)
{
    if (!mask)
        return v6 ? 128 : 32;
    const auto *bytes = reinterpret_cast<const quint8 *>(mask);
    const int start = v6 ? int(offsetof(sockaddr_in6, sin6_addr)) : int(offsetof(sockaddr_in, sin_addr));
    int count = 0;
    for (int i = start; i < qMin(int(mask->sa_len), start + (v6 ? 16 : 4)); ++i)
        count += qPopulationCount(bytes[i]);
    return count;
}

QString interfaceName(unsigned index)
{
    char name[IF_NAMESIZE] = "";
    return QString::fromLatin1(if_indextoname(index, name) ? name : "");
}

QString stateName(int state)
{
    static const char *const names[] = {"CLOSED", "LISTEN", "SYN_SENT", "SYN_RECV", "ESTABLISHED", "CLOSE_WAIT",
                                        "FIN_WAIT_1", "CLOSING", "LAST_ACK", "FIN_WAIT_2", "TIME_WAIT"};
    return state >= 0 && state < int(std::size(names)) ? QString::fromLatin1(names[state]) : QString();
}

}

QList<SocketEntry> sockets(QString *problem)
{
    QList<SocketEntry> entries;
    const int size = proc_listpids(PROC_ALL_PIDS, 0, nullptr, 0);
    QList<pid_t> pids(size / int(sizeof(pid_t)) + 64);
    const int got = proc_listpids(PROC_ALL_PIDS, 0, pids.data(), int(pids.size() * sizeof(pid_t))) / int(sizeof(pid_t));
    for (int i = 0; i < got; ++i) {
        const pid_t pid = pids[i];
        const int need = pid > 0 ? proc_pidinfo(pid, PROC_PIDLISTFDS, 0, nullptr, 0) : 0;
        if (need <= 0)
            continue; // another user's
        QList<proc_fdinfo> files(need / int(sizeof(proc_fdinfo)));
        const int count = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, files.data(), need) / int(sizeof(proc_fdinfo));
        for (int f = 0; f < count; ++f) {
            socket_fdinfo info{};
            if (files[f].proc_fdtype != PROX_FDTYPE_SOCKET
                || proc_pidfdinfo(pid, files[f].proc_fd, PROC_PIDFDSOCKETINFO, &info, sizeof info) != int(sizeof info))
                continue;
            const bool tcp = info.psi.soi_kind == SOCKINFO_TCP;
            if (!tcp && !(info.psi.soi_kind == SOCKINFO_IN && info.psi.soi_protocol == IPPROTO_UDP))
                continue;
            const in_sockinfo &in = tcp ? info.psi.soi_proto.pri_tcp.tcpsi_ini : info.psi.soi_proto.pri_in;
            const bool v6 = !(in.insi_vflag & INI_IPV4);
            const auto text = [v6](const auto &address) {
                if (!v6)
                    return QHostAddress(ntohl(address.ina_46.i46a_addr4.s_addr)).toString();
                Q_IPV6ADDR bytes;
                std::memcpy(&bytes, &address.ina_6, 16);
                return QHostAddress(bytes).toString();
            };
            SocketEntry entry;
            entry.protocol = (tcp ? QStringLiteral("tcp") : QStringLiteral("udp")) + (v6 ? QStringLiteral("6") : QString());
            entry.address = text(in.insi_laddr);
            entry.port = ntohs(quint16(in.insi_lport));
            entry.remotePort = ntohs(quint16(in.insi_fport));
            if (entry.remotePort != 0)
                entry.remote = text(in.insi_faddr);
            if (entry.port == 0)
                continue;
            if (tcp)
                entry.state = stateName(info.psi.soi_proto.pri_tcp.tcpsi_state);
            char name[PROC_PIDPATHINFO_MAXSIZE] = "";
            proc_name(pid, name, sizeof name);
            entry.program = QString::fromUtf8(name);
            entry.pid = pid;
            entries << entry;
        }
    }
    *problem = QStringLiteral("macOS shows only the ports of your own programs.");
    return entries;
}

QList<NeighbourEntry> neighbours(QString *problem)
{
    QList<NeighbourEntry> entries;
    const auto data = routingTable(NET_RT_FLAGS, RTF_LLINFO);
    if (data.isEmpty())
        *problem = QStringLiteral("macOS did not give its neighbours.");
    for (qsizetype at = 0; at + qsizetype(sizeof(rt_msghdr)) <= data.size();) {
        const auto *header = reinterpret_cast<const rt_msghdr *>(data.constData() + at);
        if (header->rtm_msglen == 0)
            break;
        at += header->rtm_msglen;
        const sockaddr *found[RTAX_MAX];
        addressesOf(header, found);
        const auto address = addressOf(found[RTAX_DST]);
        const auto *link = reinterpret_cast<const sockaddr_dl *>(found[RTAX_GATEWAY]);
        if (address.isNull() || address.isMulticast() || address.isBroadcast() || !link || link->sdl_family != AF_LINK)
            continue;
        const QByteArray mac(LLADDR(link), link->sdl_alen);
        entries << NeighbourEntry{address.toString(), mac.size() == 6 ? QString::fromLatin1(mac.toHex(':')) : QString(),
                                  interfaceName(header->rtm_index),
                                  mac.size() != 6 ? QStringLiteral("does not answer") : header->rtm_flags & RTF_STATIC ? QStringLiteral("fixed") : QStringLiteral("known")};
    }
    return entries;
}

QList<RouteEntry> routes(QString *problem)
{
    QList<RouteEntry> entries;
    const auto data = routingTable(NET_RT_DUMP, 0);
    if (data.isEmpty())
        *problem = QStringLiteral("macOS did not give its routes.");
    for (qsizetype at = 0; at + qsizetype(sizeof(rt_msghdr)) <= data.size();) {
        const auto *header = reinterpret_cast<const rt_msghdr *>(data.constData() + at);
        if (header->rtm_msglen == 0)
            break;
        at += header->rtm_msglen;
        // Not the neighbours, which macOS keeps in the same table.
        if (!(header->rtm_flags & RTF_UP) || header->rtm_flags & (RTF_LLINFO | RTF_WASCLONED | RTF_LOCAL | RTF_BROADCAST | RTF_MULTICAST))
            continue;
        const sockaddr *found[RTAX_MAX];
        addressesOf(header, found);
        const auto to = addressOf(found[RTAX_DST]);
        if (to.isNull() || to.isLoopback() || to.isMulticast())
            continue;
        const bool v6 = to.protocol() == QAbstractSocket::IPv6Protocol;
        const int prefix = header->rtm_flags & RTF_HOST ? (v6 ? 128 : 32) : prefixOf(found[RTAX_NETMASK], v6);
        const auto gateway = header->rtm_flags & RTF_GATEWAY ? addressOf(found[RTAX_GATEWAY]) : QHostAddress();
        entries << RouteEntry{prefix == 0 || !found[RTAX_NETMASK] ? (header->rtm_flags & RTF_HOST ? QStringLiteral("%1/%2").arg(to.toString()).arg(prefix) : QStringLiteral("default"))
                                          : QStringLiteral("%1/%2").arg(to.toString()).arg(prefix),
                              gateway.isNull() ? QString() : gateway.toString(), interfaceName(header->rtm_index), 0};
    }
    return entries;
}

QStringList dnsServers()
{
    // macOS keeps this file for programs that look here.
    QStringList servers;
    QFile file(QStringLiteral("/etc/resolv.conf"));
    if (file.open(QIODevice::ReadOnly)) {
        for (const QString &line : QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'))) {
            const auto parts = line.simplified().split(QLatin1Char(' '));
            if (parts.value(0) == QStringLiteral("nameserver") && parts.size() > 1 && !servers.contains(parts[1]))
                servers << parts[1];
        }
    }
    return servers;
}

}
