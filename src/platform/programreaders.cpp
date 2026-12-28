// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "programreaders.h"

#include <QHostAddress>
#include <QRegularExpression>
#include <QtEndian>

namespace ProgramOutput {

namespace {

// "0.0.0.0:22", "[::]:22", ":::22", "*:22", "127.0.0.53%lo:53"
void splitEndpoint(const QString &text, QString *address, quint16 *port)
{
    const auto colon = text.lastIndexOf(QLatin1Char(':'));
    *address = text.left(colon);
    *port = text.mid(colon + 1).toUShort();
    if (address->startsWith(QLatin1Char('[')))
        *address = address->mid(1, address->size() - 2);
    if (*address == QStringLiteral("*"))
        *address = QStringLiteral("::");
}

QString hexAddress(const QString &hex)
{
    if (hex.size() == 8)
        return QHostAddress(qFromBigEndian(qToLittleEndian(hex.toUInt(nullptr, 16)))).toString();
    Q_IPV6ADDR bytes{};
    for (int word = 0; word < 4 && hex.size() == 32; ++word) {
        const quint32 value = hex.mid(word * 8, 8).toUInt(nullptr, 16);
        for (int i = 0; i < 4; ++i)
            bytes[word * 4 + i] = quint8(value >> (8 * i));
    }
    return QHostAddress(bytes).toString();
}

QStringList words(const QString &line)
{
    static const QRegularExpression space(QStringLiteral("\\s+"));
    return line.trimmed().split(space, Qt::SkipEmptyParts);
}

QString after(const QStringList &parts, const char *key)
{
    const auto at = parts.indexOf(QLatin1String(key));
    return at < 0 ? QString() : parts.value(at + 1);
}

QString wordFor(const QString &state)
{
    if (state == QStringLiteral("REACHABLE") || state == QStringLiteral("DELAY") || state == QStringLiteral("PROBE"))
        return QStringLiteral("in use");
    if (state == QStringLiteral("STALE"))
        return QStringLiteral("known");
    if (state == QStringLiteral("PERMANENT") || state == QStringLiteral("NOARP"))
        return QStringLiteral("fixed");
    if (state == QStringLiteral("FAILED") || state == QStringLiteral("INCOMPLETE"))
        return QStringLiteral("does not answer");
    return state.toLower();
}

}

PingLine readPing(const QString &line)
{
    static const QRegularExpression answer(QStringLiteral(
        "bytes from (?:(\\S+) \\()?([0-9a-fA-F.:%A-Za-z]+?)\\)?:? .*?(?:icmp_)?seq=(\\d+)(?:.*?(?:ttl|hlim)=(\\d+))?(?:.*?time[=<]([0-9.]+) ?ms)?"));
    static const QRegularExpression error(QStringLiteral("^From (\\S+).*?(?:icmp_)?seq=(\\d+) (.+)$"));
    static const QRegularExpression mtu(QStringLiteral("mtu ?= ?(\\d+)"));
    PingLine result;
    result.text = line.trimmed();
    if (const auto match = answer.match(line); match.hasMatch()) {
        result.kind = PingLine::Kind::Answer;
        result.from = match.captured(2);
        result.sequence = match.captured(3).toInt();
        result.ttl = match.captured(4).isEmpty() ? -1 : match.captured(4).toInt();
        result.milliseconds = match.captured(5).isEmpty() ? -1 : match.captured(5).toDouble();
        return result;
    }
    if (const auto match = error.match(result.text); match.hasMatch()) {
        result.kind = PingLine::Kind::Lost;
        result.from = match.captured(1);
        result.sequence = match.captured(2).toInt();
        result.text = match.captured(3);
        result.mtu = mtu.match(result.text).captured(1).toInt();
        return result;
    }
    if (result.text.startsWith(QStringLiteral("no answer yet for icmp_seq="))) {
        result.kind = PingLine::Kind::Lost;
        result.sequence = result.text.section(QLatin1Char('='), 1).toInt();
        result.text = QStringLiteral("no answer");
        return result;
    }
    if (result.text.contains(QStringLiteral("message too long"), Qt::CaseInsensitive)) {
        result.kind = PingLine::Kind::Lost;
        result.mtu = mtu.match(result.text).captured(1).toInt();
        if (result.mtu == 0)
            result.mtu = result.text.section(QStringLiteral("mtu="), 1).toInt();
        return result;
    }
    if (result.text.startsWith(QStringLiteral("ping:")) || result.text.startsWith(QStringLiteral("ping6:")))
        result.kind = PingLine::Kind::Problem;
    return result;
}

Hop readTraceroute(const QString &line)
{
    static const QRegularExpression start(QStringLiteral("^\\s*(\\d{1,3})(\\?)?[: ]\\s*(.*)$"));
    static const QRegularExpression host(QStringLiteral("^(\\S+)(?: \\(([0-9a-fA-F.:%a-z]+)\\))?"));
    static const QRegularExpression time(QStringLiteral("([0-9.]+) ?ms"));
    static const QRegularExpression pmtu(QStringLiteral("pmtu (\\d+)"));
    Hop hop;
    const auto match = start.match(line);
    if (!match.hasMatch())
        return hop;
    const QString rest = match.captured(3).trimmed();
    hop.number = match.captured(1).toInt();
    hop.pathMtu = pmtu.match(rest).captured(1).toInt();
    if (rest.startsWith(QLatin1Char('*')) || rest.startsWith(QStringLiteral("no reply")) || rest.isEmpty())
        return hop;
    // tracepath begins with "1?: [LOCALHOST]": that is us.
    if (rest.startsWith(QLatin1Char('['))) {
        hop.number = 0;
        return hop;
    }
    const auto name = host.match(rest);
    const QString first = name.captured(1), second = name.captured(2);
    hop.address = second.isEmpty() ? first : second;
    if (!second.isEmpty() && first != second)
        hop.name = first;
    if (const auto took = time.match(rest); took.hasMatch())
        hop.milliseconds = took.captured(1).toDouble();
    return hop;
}

QList<SocketEntry> readSockets(const QString &text)
{
    static const QRegularExpression owner(QStringLiteral("\\(\\(\"([^\"]*)\",pid=(\\d+)"));
    QList<SocketEntry> entries;
    for (const QString &line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const auto parts = words(line);
        if (parts.size() < 5 || !(parts[0].startsWith(QStringLiteral("tcp")) || parts[0].startsWith(QStringLiteral("udp"))))
            continue;
        SocketEntry entry;
        const bool udp = parts[0].startsWith(QStringLiteral("udp"));
        QString local, remote;
        bool queueFirst = false;
        parts[1].toInt(&queueFirst); // netstat: Proto Recv-Q Send-Q Local Foreign State PID/Program
        if (queueFirst) {
            local = parts[3];
            remote = parts[4];
            const bool state = parts.size() > 5 && parts[5].contains(QRegularExpression(QStringLiteral("^[A-Z_0-9]+$"))) && !parts[5].contains(QLatin1Char('/'));
            entry.state = state ? parts[5] : QString();
            const QString program = parts.value(state ? 6 : 5);
            entry.pid = program.section(QLatin1Char('/'), 0, 0).toLongLong();
            entry.program = program.section(QLatin1Char('/'), 1);
        } else {            // ss: Netid State Recv-Q Send-Q Local Peer Process
            if (parts.size() < 6)
                continue;
            entry.state = parts[1];
            local = parts[4];
            remote = parts[5];
            if (const auto match = owner.match(line); match.hasMatch()) {
                entry.program = match.captured(1);
                entry.pid = match.captured(2).toLongLong();
            }
        }
        splitEndpoint(local, &entry.address, &entry.port);
        splitEndpoint(remote, &entry.remote, &entry.remotePort);
        entry.protocol = (udp ? QStringLiteral("udp") : QStringLiteral("tcp"))
                         + (entry.address.contains(QLatin1Char(':')) ? QStringLiteral("6") : QString());
        if (entry.remotePort == 0)
            entry.remote.clear();
        if (entry.state == QStringLiteral("ESTAB"))
            entry.state = QStringLiteral("ESTABLISHED");
        entry.state.replace(QLatin1Char('-'), QLatin1Char('_'));
        if (udp)
            entry.state.clear();
        entries << entry;
    }
    return entries;
}

QList<SocketEntry> readProcSockets(const QString &text)
{
    static const char *const states[] = {"", "ESTABLISHED", "SYN_SENT", "SYN_RECV", "FIN_WAIT_1", "FIN_WAIT_2", "TIME_WAIT",
                                         "CLOSE", "CLOSE_WAIT", "LAST_ACK", "LISTEN", "CLOSING"};
    QList<SocketEntry> entries;
    QString protocol;
    for (const QString &line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        if (line.startsWith(QStringLiteral("== "))) {
            protocol = line.mid(3).trimmed();
            continue;
        }
        const auto parts = words(line);
        if (parts.size() < 10 || !parts[0].endsWith(QLatin1Char(':')))
            continue;
        SocketEntry entry;
        entry.protocol = protocol;
        entry.address = hexAddress(parts[1].section(QLatin1Char(':'), 0, 0));
        entry.port = parts[1].section(QLatin1Char(':'), 1).toUShort(nullptr, 16);
        entry.remotePort = parts[2].section(QLatin1Char(':'), 1).toUShort(nullptr, 16);
        if (entry.remotePort != 0)
            entry.remote = hexAddress(parts[2].section(QLatin1Char(':'), 0, 0));
        const int state = parts[3].toInt(nullptr, 16);
        if (protocol.startsWith(QStringLiteral("tcp")) && state > 0 && state < 12)
            entry.state = QString::fromLatin1(states[state]);
        // The inode, for whoever knows which program it belongs to.
        entry.pid = -parts[9].toLongLong();
        entries << entry;
    }
    return entries;
}

QList<NeighbourEntry> readNeighbours(const QString &text)
{
    QList<NeighbourEntry> entries;
    for (const QString &line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const auto parts = words(line);
        if (QHostAddress(parts.value(0)).isNull())
            continue;
        entries << NeighbourEntry{parts[0], after(parts, "lladdr"), after(parts, "dev"), wordFor(parts.constLast())};
    }
    return entries;
}

QList<NeighbourEntry> readProcArp(const QString &text)
{
    QList<NeighbourEntry> entries;
    for (const QString &line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const auto parts = words(line);
        if (parts.size() < 6 || QHostAddress(parts[0]).isNull())
            continue;
        const int flags = parts[2].toInt(nullptr, 16);
        const bool known = flags & 2;
        entries << NeighbourEntry{parts[0], known ? parts[3] : QString(), parts[5],
                                  !known ? QStringLiteral("does not answer") : flags & 4 ? QStringLiteral("fixed") : QStringLiteral("known")};
    }
    return entries;
}

QList<RouteEntry> readRoutes(const QString &text)
{
    QList<RouteEntry> entries;
    for (const QString &line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        auto parts = words(line);
        if (parts.isEmpty())
            continue;
        QString first = parts[0];
        QString kind;
        if (first == QStringLiteral("unreachable") || first == QStringLiteral("blackhole") || first == QStringLiteral("prohibit")) {
            kind = first;
            parts.removeFirst();
            first = parts.value(0);
        }
        const bool address = !QHostAddress(first.section(QLatin1Char('/'), 0, 0)).isNull();
        if (first != QStringLiteral("default") && !address)
            continue;
        if (address && !first.contains(QLatin1Char('/')))
            first += first.contains(QLatin1Char(':')) ? QStringLiteral("/128") : QStringLiteral("/32");
        entries << RouteEntry{first, kind.isEmpty() ? after(parts, "via") : kind, after(parts, "dev"), after(parts, "metric").toInt()};
    }
    return entries;
}

QList<RouteEntry> readProcRoutes(const QString &text)
{
    QList<RouteEntry> entries;
    for (const QString &line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const auto parts = words(line);
        if (parts.size() < 8 || parts[1].size() != 8)
            continue;
        const QHostAddress mask(hexAddress(parts[7]));
        const int prefix = 32 - (mask.toIPv4Address() == 0 ? 32 : int(qCountTrailingZeroBits(mask.toIPv4Address())));
        const QString gateway = hexAddress(parts[2]);
        entries << RouteEntry{prefix == 0 ? QStringLiteral("default") : QStringLiteral("%1/%2").arg(hexAddress(parts[1])).arg(prefix),
                              gateway == QStringLiteral("0.0.0.0") ? QString() : gateway, parts[0], parts[6].toInt()};
    }
    return entries;
}

QList<InterfaceEntry> readInterfaces(const QString &text)
{
    QList<InterfaceEntry> entries;
    QHash<QString, QStringList> links;
    for (const QString &line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const auto parts = words(line);
        if (parts.size() < 4)
            continue;
        QString name = parts[1];
        if (name.endsWith(QLatin1Char(':')))
            name.chop(1);
        name = name.section(QLatin1Char('@'), 0, 0);
        if (parts[2] == QStringLiteral("inet") || parts[2] == QStringLiteral("inet6")) {
            InterfaceEntry entry;
            entry.name = name;
            entry.address = parts[3].section(QLatin1Char('/'), 0, 0);
            entry.prefix = parts[3].section(QLatin1Char('/'), 1).toInt();
            entry.kind = after(parts, "scope");
            entries << entry;
        } else if (parts[2].startsWith(QLatin1Char('<'))) {
            links.insert(name, parts);
        }
    }
    for (auto &entry : entries) {
        const auto parts = links.value(entry.name);
        entry.mtu = after(parts, "mtu").toInt();
        entry.mac = after(parts, "link/ether");
        entry.up = parts.value(2).contains(QStringLiteral("UP"));
    }
    return entries;
}

}
