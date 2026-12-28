// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "dnsmessage.h"

#include <QDateTime>
#include <QTimeZone>
#include <QUrl>

#include <utility>

namespace Dns {

namespace {

constexpr std::pair<quint16, const char *> Names[] = {
    {A, "A"}, {NS, "NS"}, {CNAME, "CNAME"}, {SOA, "SOA"}, {PTR, "PTR"}, {MX, "MX"}, {TXT, "TXT"},
    {AAAA, "AAAA"}, {SRV, "SRV"}, {NAPTR, "NAPTR"}, {OPT, "OPT"}, {DS, "DS"}, {SSHFP, "SSHFP"},
    {RRSIG, "RRSIG"}, {NSEC, "NSEC"}, {DNSKEY, "DNSKEY"}, {NSEC3, "NSEC3"}, {TLSA, "TLSA"},
    {SVCB, "SVCB"}, {HTTPS, "HTTPS"}, {ANY, "ANY"}, {CAA, "CAA"}};

// Reads within the message only; bad() once anything ran past its end.
class Reader
{
public:
    explicit Reader(const QByteArray &data) : m_data(data), m_end(data.size()) {}
    bool bad() const { return m_bad; }
    qsizetype position() const { return m_position; }
    void seek(qsizetype position) { m_position = position; }
    void limit(qsizetype end) { m_end = qMin(end, m_data.size()); }
    qsizetype left() const { return m_bad ? 0 : m_end - m_position; }
    quint8 u8()
    {
        if (m_bad || m_position >= m_end) {
            m_bad = true;
            return 0;
        }
        return quint8(m_data.at(m_position++));
    }
    quint16 u16() { const quint16 high = u8(); return quint16(high << 8 | u8()); }
    quint32 u32() { const quint32 high = u16(); return high << 16 | u16(); }
    QByteArray bytes(qsizetype count)
    {
        if (count < 0 || count > left()) {
            m_bad = true;
            return {};
        }
        const auto result = m_data.mid(m_position, count);
        m_position += count;
        return result;
    }
    // A domain name, following compression pointers (backwards only, so a
    // crafted answer cannot send us round in circles).
    QString name()
    {
        QString result;
        qsizetype at = m_position, before = m_position;
        bool jumped = false;
        int length = 0;
        while (!m_bad) {
            if (at >= m_data.size()) {
                m_bad = true;
                break;
            }
            const int size = quint8(m_data.at(at));
            if ((size & 0xc0) == 0xc0) {
                if (at + 1 >= m_data.size()) {
                    m_bad = true;
                    break;
                }
                const qsizetype to = (size & 0x3f) << 8 | quint8(m_data.at(at + 1));
                if (!jumped)
                    m_position = at + 2;
                jumped = true;
                if (to >= before) {
                    m_bad = true;
                    break;
                }
                before = at = to;
                continue;
            }
            if (size & 0xc0 || at + 1 + size > m_data.size() || (length += size + 1) > 255) {
                m_bad = true;
                break;
            }
            if (size == 0) {
                if (!jumped)
                    m_position = at + 1;
                break;
            }
            for (const char c : m_data.mid(at + 1, size)) {
                const auto byte = quint8(c);
                if (byte <= 32 || byte >= 127)
                    result += QStringLiteral("\\%1").arg(byte, 3, 10, QLatin1Char('0'));
                else if (c == '.' || c == '\\' || c == '"')
                    result += QStringLiteral("\\") + QLatin1Char(c);
                else
                    result += QLatin1Char(c);
            }
            result += QLatin1Char('.');
            at += 1 + size;
        }
        return result.isEmpty() ? QStringLiteral(".") : result;
    }

private:
    const QByteArray &m_data;
    qsizetype m_position = 0;
    qsizetype m_end;
    bool m_bad = false;
};

QString quoted(const QByteArray &text)
{
    QString result = QStringLiteral("\"");
    for (const char c : text) {
        const auto byte = quint8(c);
        if (byte < 32 || byte >= 127)
            result += QStringLiteral("\\%1").arg(byte, 3, 10, QLatin1Char('0'));
        else if (c == '"' || c == '\\')
            result += QStringLiteral("\\") + QLatin1Char(c);
        else
            result += QLatin1Char(c);
    }
    return result + QLatin1Char('"');
}

QString withoutDot(const QString &name)
{
    return name.size() > 1 && name.endsWith(QLatin1Char('.')) ? name.chopped(1) : name;
}

QString dateText(quint32 seconds)
{
    return QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC).toString(QStringLiteral("yyyyMMddHHmmss"));
}

QString typeList(Reader &reader)
{
    QStringList types;
    while (reader.left() > 2) {
        const int window = reader.u8();
        const auto bits = reader.bytes(reader.u8());
        for (int i = 0; i < bits.size() * 8; ++i)
            if (quint8(bits.at(i / 8)) & 0x80 >> i % 8)
                types << typeName(quint16(window << 8 | i));
    }
    return types.join(QLatin1Char(' '));
}

QString serviceParameters(Reader &reader)
{
    static const char *const keys[] = {"mandatory", "alpn", "no-default-alpn", "port", "ipv4hint", "ech", "ipv6hint"};
    QStringList parts;
    while (reader.left() >= 4) {
        const int key = reader.u16();
        const QByteArray value = reader.bytes(reader.u16());
        const QString name = key < 7 ? QString::fromLatin1(keys[key]) : QStringLiteral("key%1").arg(key);
        QStringList items;
        if (key == 1) {
            for (qsizetype i = 0; i < value.size(); i += 1 + quint8(value.at(i)))
                items << QString::fromLatin1(value.mid(i + 1, quint8(value.at(i))));
        } else if (key == 3 && value.size() == 2) {
            items << QString::number(quint8(value.at(0)) << 8 | quint8(value.at(1)));
        } else if (key == 4) {
            for (qsizetype i = 0; i + 4 <= value.size(); i += 4) {
                Reader part(value);
                part.seek(i);
                items << QHostAddress(part.u32()).toString();
            }
        } else if (key == 6) {
            for (qsizetype i = 0; i + 16 <= value.size(); i += 16)
                items << QHostAddress(reinterpret_cast<const quint8 *>(value.constData() + i)).toString();
        } else if (!value.isEmpty()) {
            items << QString::fromLatin1(value.toBase64());
        }
        parts << (items.isEmpty() ? name : name + QLatin1Char('=') + items.join(QLatin1Char(',')));
    }
    return parts.join(QLatin1Char(' '));
}

Record readRecord(Reader &reader, const QByteArray &data, qsizetype whole)
{
    Record record;
    record.name = withoutDot(reader.name());
    record.type = reader.u16();
    reader.u16(); // class
    record.ttl = reader.u32();
    const int size = reader.u16();
    const qsizetype start = reader.position(), end = start + size;
    if (reader.bad() || end > whole) {
        reader.bytes(-1);
        return record;
    }
    Reader in(data);
    in.limit(end);
    in.seek(start);
    const auto hex = [&in] { return QString::fromLatin1(in.bytes(in.left()).toHex().toUpper()); };
    const auto base64 = [&in] { return QString::fromLatin1(in.bytes(in.left()).toBase64()); };
    const auto number = [](auto value) { return QString::number(value); };
    QStringList parts;
    switch (record.type) {
    case A:
        parts << QHostAddress(in.u32()).toString();
        break;
    case AAAA: {
        const auto bytes = in.bytes(16);
        if (bytes.size() == 16)
            parts << QHostAddress(reinterpret_cast<const quint8 *>(bytes.constData())).toString();
        break;
    }
    case NS:
    case CNAME:
    case PTR:
        parts << in.name();
        record.target = withoutDot(parts.constLast());
        break;
    case MX:
        record.preference = in.u16();
        parts << number(record.preference) << in.name();
        record.target = withoutDot(parts.constLast());
        break;
    case SOA:
        parts << in.name() << in.name();
        for (int i = 0; i < 5; ++i)
            parts << number(in.u32());
        break;
    case TXT:
        while (in.left() > 0) {
            const auto part = in.bytes(in.u8());
            record.text += part;
            parts << quoted(part);
        }
        break;
    case SRV:
        for (int i = 0; i < 3; ++i)
            parts << number(in.u16());
        parts << in.name();
        record.target = withoutDot(parts.constLast());
        break;
    case NAPTR:
        parts << number(in.u16()) << number(in.u16());
        for (int i = 0; i < 3; ++i)
            parts << quoted(in.bytes(in.u8()));
        parts << in.name();
        break;
    case CAA: {
        parts << number(in.u8()) << QString::fromLatin1(in.bytes(in.u8()));
        parts << quoted(in.bytes(in.left()));
        break;
    }
    case DS:
        parts << number(in.u16()) << number(in.u8()) << number(in.u8()) << hex();
        break;
    case SSHFP:
        parts << number(in.u8()) << number(in.u8()) << hex();
        break;
    case TLSA:
        parts << number(in.u8()) << number(in.u8()) << number(in.u8()) << hex();
        break;
    case DNSKEY:
        parts << number(in.u16()) << number(in.u8()) << number(in.u8()) << base64();
        break;
    case RRSIG: {
        parts << typeName(in.u16()) << number(in.u8()) << number(in.u8()) << number(in.u32());
        const auto expires = in.u32();
        const auto begins = in.u32();
        parts << dateText(expires) << dateText(begins) << number(in.u16()) << in.name() << base64();
        break;
    }
    case NSEC:
        parts << in.name() << typeList(in);
        break;
    case SVCB:
    case HTTPS:
        parts << number(in.u16()) << in.name() << serviceParameters(in);
        break;
    default:
        // RFC 3597, as dig writes a type it does not know.
        parts << QStringLiteral("\\#") << number(size) << hex();
    }
    parts.removeAll(QString());
    record.data = in.bad() ? QStringLiteral("(damaged)") : parts.join(QLatin1Char(' '));
    reader.seek(end);
    return record;
}

}

quint16 typeFromName(const QString &name)
{
    const QString upper = name.trimmed().toUpper();
    for (const auto &[type, text] : Names)
        if (upper == QLatin1String(text))
            return type;
    if (upper.startsWith(QStringLiteral("TYPE")))
        return upper.mid(4).toUShort();
    return 0;
}

QString typeName(quint16 type)
{
    for (const auto &[value, text] : Names)
        if (value == type)
            return QString::fromLatin1(text);
    return QStringLiteral("TYPE%1").arg(type);
}

QString codeText(int code)
{
    switch (code) {
    case 0: return QStringLiteral("NOERROR");
    case 1: return QStringLiteral("FORMERR: the server did not understand the question");
    case 2: return QStringLiteral("SERVFAIL: the server could not find out (also: wrong signatures)");
    case 3: return QStringLiteral("NXDOMAIN: the name does not exist");
    case 4: return QStringLiteral("NOTIMP: the server does not answer this kind of question");
    case 5: return QStringLiteral("REFUSED: the server does not answer us");
    default: return QStringLiteral("error %1").arg(code);
    }
}

QByteArray query(quint16 id, const QString &name, quint16 type, bool recursion, bool chaos)
{
    QByteArray data;
    const auto u8 = [&data](int value) { data.append(char(value)); };
    const auto u16 = [&u8](int value) { u8(value >> 8); u8(value & 0xff); };
    u16(id);
    // AD: tell us whether the signatures were checked.
    u16((recursion ? 0x0100 : 0) | 0x0020);
    u16(1);
    u16(0);
    u16(0);
    u16(1);
    QString plain = name.trimmed();
    while (plain.endsWith(QLatin1Char('.')))
        plain.chop(1);
    qsizetype total = 1;
    if (!plain.isEmpty()) {
        for (const QString &part : plain.split(QLatin1Char('.'))) {
            // Names in other alphabets as they are written in the DNS.
            const QByteArray label = QUrl::toAce(part).isEmpty() ? part.toUtf8() : QUrl::toAce(part);
            total += label.size() + 1;
            if (label.isEmpty() || label.size() > 63 || total > 255)
                return {};
            u8(int(label.size()));
            data += label;
        }
    }
    u8(0);
    u16(type);
    u16(chaos ? 3 : 1);
    // EDNS: answers up to 1232 bytes over UDP, signatures wanted.
    u8(0);
    u16(OPT);
    u16(1232);
    u16(0);
    u16(0x8000);
    u16(0);
    return data;
}

Message parse(const QByteArray &data)
{
    Message message;
    Reader reader(data);
    message.id = reader.u16();
    const int flags = reader.u16();
    const int questions = reader.u16();
    const int counts[] = {reader.u16(), reader.u16(), reader.u16()};
    if (reader.bad() || !(flags & 0x8000))
        return message;
    message.code = flags & 0xf;
    message.truncated = flags & 0x0200;
    message.authoritative = flags & 0x0400;
    message.verified = flags & 0x0020;
    for (int i = 0; i < questions && !reader.bad(); ++i) {
        reader.name();
        reader.u32();
    }
    QList<Record> *const lists[] = {&message.answers, &message.authority, &message.additional};
    for (int section = 0; section < 3; ++section) {
        for (int i = 0; i < counts[section] && !reader.bad(); ++i) {
            const auto record = readRecord(reader, data, data.size());
            if (reader.bad())
                break;
            if (record.type == OPT)
                message.code |= int(record.ttl >> 24) << 4;
            else
                lists[section]->append(record);
        }
    }
    message.valid = !reader.bad() || message.truncated;
    return message;
}

QString reverseName(const QHostAddress &address)
{
    QStringList parts;
    if (address.protocol() == QAbstractSocket::IPv4Protocol) {
        const quint32 value = address.toIPv4Address();
        for (int shift = 0; shift < 32; shift += 8)
            parts << QString::number(value >> shift & 0xff);
        return parts.join(QLatin1Char('.')) + QStringLiteral(".in-addr.arpa");
    }
    const auto bytes = address.toIPv6Address();
    for (int i = 15; i >= 0; --i)
        parts << QString::number(bytes[i] & 0xf, 16) << QString::number(bytes[i] >> 4, 16);
    return parts.join(QLatin1Char('.')) + QStringLiteral(".ip6.arpa");
}

}
