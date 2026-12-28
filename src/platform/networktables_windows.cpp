// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "networktables.h"

#include <QHostAddress>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <windows.h>

#include <cstring>

namespace NetworkTables {

namespace {

QString address4(DWORD value)
{
    return QHostAddress(ntohl(value)).toString();
}

QString address6(const void *bytes)
{
    Q_IPV6ADDR value;
    std::memcpy(&value, bytes, 16);
    return QHostAddress(value).toString();
}

QString addressOf(const SOCKADDR_INET &address)
{
    return address.si_family == AF_INET6 ? address6(&address.Ipv6.sin6_addr) : address4(address.Ipv4.sin_addr.s_addr);
}

QString programOf(DWORD pid)
{
    if (pid == 0 || pid == 4)
        return pid == 4 ? QStringLiteral("System") : QString();
    QString name;
    if (const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t path[32768];
        DWORD size = DWORD(std::size(path));
        if (QueryFullProcessImageNameW(process, 0, path, &size))
            name = QString::fromWCharArray(path, int(size)).section(QLatin1Char('\\'), -1);
        CloseHandle(process);
    }
    return name;
}

QString interfaceName(const NET_LUID &luid)
{
    wchar_t name[IF_MAX_STRING_SIZE + 1] = L"";
    return ConvertInterfaceLuidToAlias(&luid, name, std::size(name)) == NO_ERROR ? QString::fromWCharArray(name) : QString();
}

QString stateName(DWORD state)
{
    static const char *const names[] = {"", "CLOSED", "LISTEN", "SYN_SENT", "SYN_RECV", "ESTABLISHED", "FIN_WAIT_1", "FIN_WAIT_2",
                                        "CLOSE_WAIT", "CLOSING", "LAST_ACK", "TIME_WAIT", "DELETE_TCB"};
    return state < std::size(names) ? QString::fromLatin1(names[state]) : QString();
}

// Asks again while the table grows.
template<typename Ask>
QByteArray table(Ask ask)
{
    QByteArray buffer(65536, '\0');
    for (int attempt = 0; attempt < 8; ++attempt) {
        DWORD size = DWORD(buffer.size());
        const DWORD result = ask(buffer.data(), &size);
        if (result == NO_ERROR)
            return buffer;
        if (result != ERROR_INSUFFICIENT_BUFFER)
            break;
        buffer.resize(int(size) + 16384);
    }
    return {};
}

}

QList<SocketEntry> sockets(QString *problem)
{
    QList<SocketEntry> entries;
    const auto add = [&entries](const char *protocol, const QString &address, DWORD port, const QString &remote, DWORD remotePort, DWORD state, DWORD pid) {
        SocketEntry entry;
        entry.protocol = QString::fromLatin1(protocol);
        entry.address = address;
        entry.port = ntohs(u_short(port));
        entry.state = protocol[0] == 't' ? stateName(state) : QString();
        // A listening port shows meaningless numbers here.
        if (protocol[0] == 't' && state != MIB_TCP_STATE_LISTEN) {
            entry.remote = remote;
            entry.remotePort = ntohs(u_short(remotePort));
        }
        entry.pid = pid;
        entry.program = programOf(pid);
        entries << entry;
    };
    const auto tcp = [](ULONG family) {
        return table([family](void *buffer, DWORD *size) { return GetExtendedTcpTable(buffer, size, FALSE, family, TCP_TABLE_OWNER_PID_ALL, 0); });
    };
    const auto udp = [](ULONG family) {
        return table([family](void *buffer, DWORD *size) { return GetExtendedUdpTable(buffer, size, FALSE, family, UDP_TABLE_OWNER_PID, 0); });
    };
    if (const auto data = tcp(AF_INET); !data.isEmpty()) {
        const auto *rows = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID *>(data.constData());
        for (DWORD i = 0; i < rows->dwNumEntries; ++i) {
            const auto &row = rows->table[i];
            add("tcp", address4(row.dwLocalAddr), row.dwLocalPort, address4(row.dwRemoteAddr), row.dwRemotePort, row.dwState, row.dwOwningPid);
        }
    } else {
        *problem = QStringLiteral("Windows did not give its list of ports.");
    }
    if (const auto data = tcp(AF_INET6); !data.isEmpty()) {
        const auto *rows = reinterpret_cast<const MIB_TCP6TABLE_OWNER_PID *>(data.constData());
        for (DWORD i = 0; i < rows->dwNumEntries; ++i) {
            const auto &row = rows->table[i];
            add("tcp6", address6(row.ucLocalAddr), row.dwLocalPort, address6(row.ucRemoteAddr), row.dwRemotePort, row.dwState, row.dwOwningPid);
        }
    }
    if (const auto data = udp(AF_INET); !data.isEmpty()) {
        const auto *rows = reinterpret_cast<const MIB_UDPTABLE_OWNER_PID *>(data.constData());
        for (DWORD i = 0; i < rows->dwNumEntries; ++i)
            add("udp", address4(rows->table[i].dwLocalAddr), rows->table[i].dwLocalPort, {}, 0, 0, rows->table[i].dwOwningPid);
    }
    if (const auto data = udp(AF_INET6); !data.isEmpty()) {
        const auto *rows = reinterpret_cast<const MIB_UDP6TABLE_OWNER_PID *>(data.constData());
        for (DWORD i = 0; i < rows->dwNumEntries; ++i)
            add("udp6", address6(rows->table[i].ucLocalAddr), rows->table[i].dwLocalPort, {}, 0, 0, rows->table[i].dwOwningPid);
    }
    return entries;
}

QList<NeighbourEntry> neighbours(QString *problem)
{
    QList<NeighbourEntry> entries;
    MIB_IPNET_TABLE2 *rows = nullptr;
    if (GetIpNetTable2(AF_UNSPEC, &rows) != NO_ERROR) {
        *problem = QStringLiteral("Windows did not give its neighbours.");
        return entries;
    }
    for (ULONG i = 0; i < rows->NumEntries; ++i) {
        const auto &row = rows->Table[i];
        const QHostAddress address(addressOf(row.Address));
        if (address.isMulticast() || address.isBroadcast() || address.isLoopback() || address.isNull())
            continue;
        const bool answers = row.State != NlnsUnreachable && row.State != NlnsIncomplete && row.PhysicalAddressLength == 6;
        entries << NeighbourEntry{address.toString(),
                                  answers ? QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(row.PhysicalAddress), 6).toHex(':')) : QString(),
                                  interfaceName(row.InterfaceLuid),
                                  !answers ? QStringLiteral("does not answer") : row.State == NlnsPermanent ? QStringLiteral("fixed")
                                  : row.State == NlnsStale ? QStringLiteral("known") : QStringLiteral("in use")};
    }
    FreeMibTable(rows);
    return entries;
}

QList<RouteEntry> routes(QString *problem)
{
    QList<RouteEntry> entries;
    MIB_IPFORWARD_TABLE2 *rows = nullptr;
    if (GetIpForwardTable2(AF_UNSPEC, &rows) != NO_ERROR) {
        *problem = QStringLiteral("Windows did not give its routes.");
        return entries;
    }
    for (ULONG i = 0; i < rows->NumEntries; ++i) {
        const auto &row = rows->Table[i];
        const QHostAddress to(addressOf(row.DestinationPrefix.Prefix));
        if (row.Loopback || to.isMulticast() || to.isLoopback() || to.isBroadcast())
            continue;
        const int prefix = row.DestinationPrefix.PrefixLength;
        const QHostAddress gateway(addressOf(row.NextHop));
        const bool direct = gateway == QHostAddress(QHostAddress::AnyIPv4) || gateway == QHostAddress(QHostAddress::AnyIPv6);
        entries << RouteEntry{prefix == 0 ? QStringLiteral("default") : QStringLiteral("%1/%2").arg(to.toString()).arg(prefix),
                              direct ? QString() : gateway.toString(), interfaceName(row.InterfaceLuid), int(row.Metric)};
    }
    FreeMibTable(rows);
    return entries;
}

QStringList dnsServers()
{
    QStringList servers;
    const auto data = table([](void *buffer, DWORD *size) {
        const ULONG result = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_UNICAST | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST, nullptr,
                                                  static_cast<IP_ADAPTER_ADDRESSES *>(buffer), size);
        return result == ERROR_BUFFER_OVERFLOW ? DWORD(ERROR_INSUFFICIENT_BUFFER) : DWORD(result);
    });
    if (data.isEmpty())
        return servers;
    for (auto *adapter = reinterpret_cast<const IP_ADAPTER_ADDRESSES *>(data.constData()); adapter; adapter = adapter->Next) {
        if (adapter->OperStatus != IfOperStatusUp)
            continue;
        for (auto *server = adapter->FirstDnsServerAddress; server; server = server->Next) {
            const QString address = QHostAddress(server->Address.lpSockaddr).toString();
            // Windows lists these for adapters without a server.
            if (!address.startsWith(QStringLiteral("fec0:0:0:ffff::")) && !servers.contains(address))
                servers << address;
        }
    }
    return servers;
}

}
