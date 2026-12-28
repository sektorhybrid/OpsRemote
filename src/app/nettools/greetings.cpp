// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "greetings.h"

#include <QCryptographicHash>

#include <sodium.h>

#include <utility>

namespace Greetings {

namespace {

void u8(QByteArray *data, int value) { data->append(char(value)); }
void u16(QByteArray *data, int value) { u8(data, value >> 8); u8(data, value & 0xff); }

QByteArray sized(const QByteArray &content)
{
    QByteArray result;
    u16(&result, int(content.size()));
    return result + content;
}

QByteArray extension(int type, const QByteArray &content)
{
    QByteArray result;
    u16(&result, type);
    return result + sized(content);
}

constexpr std::pair<quint16, const char *> Ciphers[] = {
    {0x1301, "TLS_AES_128_GCM_SHA256"}, {0x1302, "TLS_AES_256_GCM_SHA384"}, {0x1303, "TLS_CHACHA20_POLY1305_SHA256"},
    {0x1304, "TLS_AES_128_CCM_SHA256"},
    {0xc02b, "ECDHE-ECDSA-AES128-GCM-SHA256"}, {0xc02c, "ECDHE-ECDSA-AES256-GCM-SHA384"},
    {0xc02f, "ECDHE-RSA-AES128-GCM-SHA256"}, {0xc030, "ECDHE-RSA-AES256-GCM-SHA384"},
    {0xcca9, "ECDHE-ECDSA-CHACHA20-POLY1305"}, {0xcca8, "ECDHE-RSA-CHACHA20-POLY1305"},
    {0x009e, "DHE-RSA-AES128-GCM-SHA256"}, {0x009f, "DHE-RSA-AES256-GCM-SHA384"}, {0xccaa, "DHE-RSA-CHACHA20-POLY1305"},
    {0xc023, "ECDHE-ECDSA-AES128-SHA256"}, {0xc024, "ECDHE-ECDSA-AES256-SHA384"},
    {0xc027, "ECDHE-RSA-AES128-SHA256"}, {0xc028, "ECDHE-RSA-AES256-SHA384"},
    {0xc009, "ECDHE-ECDSA-AES128-SHA"}, {0xc00a, "ECDHE-ECDSA-AES256-SHA"},
    {0xc013, "ECDHE-RSA-AES128-SHA"}, {0xc014, "ECDHE-RSA-AES256-SHA"},
    {0x0033, "DHE-RSA-AES128-SHA"}, {0x0039, "DHE-RSA-AES256-SHA"},
    {0x009c, "AES128-GCM-SHA256"}, {0x009d, "AES256-GCM-SHA384"}, {0x003c, "AES128-SHA256"}, {0x003d, "AES256-SHA256"},
    {0x002f, "AES128-SHA"}, {0x0035, "AES256-SHA"}, {0xc008, "ECDHE-ECDSA-DES-CBC3-SHA"},
    {0xc012, "ECDHE-RSA-DES-CBC3-SHA"}, {0x000a, "DES-CBC3-SHA"}, {0x0005, "RC4-SHA"}, {0x0004, "RC4-MD5"}};

QString alertText(int code)
{
    switch (code) {
    case 40: return QStringLiteral("no common method (handshake failure)");
    case 70: return QStringLiteral("this version is switched off");
    case 71: return QStringLiteral("not secure enough for the server");
    case 80: return QStringLiteral("the server has an internal error");
    case 112: return QStringLiteral("the server does not know this name");
    case 116: return QStringLiteral("the server wants a client certificate");
    default: return QStringLiteral("alert %1").arg(code);
    }
}

}

QString tlsVersionName(quint16 version)
{
    return QStringLiteral("TLS 1.%1").arg(version - Tls10);
}

QByteArray tlsHello(quint16 version, const QString &serverName)
{
    const bool newest = version == Tls13;
    QByteArray random(32, '\0'), session(32, '\0'), share(32, '\0');
    randombytes_buf(random.data(), 32);
    randombytes_buf(session.data(), 32);
    // Any 32 bytes are a public key of X25519: we never finish.
    randombytes_buf(share.data(), 32);
    QByteArray ciphers;
    for (const auto &[id, name] : Ciphers)
        if ((id >> 8 == 0x13) == newest)
            u16(&ciphers, id);
    QByteArray extensions;
    if (!serverName.isEmpty()) {
        QByteArray name(1, '\0');
        name += sized(serverName.toLatin1());
        extensions += extension(0, sized(name));
    }
    extensions += extension(10, sized(QByteArray::fromHex("001d001700180019")));                       // groups
    extensions += extension(11, QByteArray::fromHex("0100"));
    if (version >= Tls12)
        extensions += extension(13, sized(QByteArray::fromHex("0403050306030807080808040805080604010501060102030201")));
    if (newest) {
        extensions += extension(43, QByteArray::fromHex("020304"));
        extensions += extension(51, sized(QByteArray::fromHex("001d") + sized(share)));
        extensions += extension(45, QByteArray::fromHex("0101"));
    }
    QByteArray body;
    u16(&body, newest ? quint16(Tls12) : version);
    body += random;
    u8(&body, 32);
    body += session + sized(ciphers) + QByteArray::fromHex("0100") + sized(extensions);
    QByteArray message(1, '\x01');
    u8(&message, 0);
    message += sized(body);
    QByteArray record(1, '\x16');
    u16(&record, Tls10);
    return record + sized(message);
}

TlsReply readTlsReply(const QByteArray &data, quint16 version)
{
    TlsReply reply;
    const auto at = [&data](qsizetype i) { return i < data.size() ? int(quint8(data.at(i))) : 0; };
    if (data.size() < 7)
        return reply;
    if (at(0) == 0x15) {
        reply.complete = true;
        reply.reason = alertText(at(6));
        return reply;
    }
    if (at(0) != 0x16 || at(5) != 2) {
        reply.complete = true;
        reply.reason = QStringLiteral("the server does not speak TLS here");
        return reply;
    }
    // Record 5, handshake 4, version 2, random 32, session id, cipher.
    const qsizetype session = 43;
    const qsizetype cipher = session + 1 + at(session);
    if (data.size() < qMin<qsizetype>(cipher + 5, 5 + (at(3) << 8 | at(4))) || data.size() < cipher + 2)
        return reply;
    reply.complete = true;
    int chosen = at(9) << 8 | at(10);
    const int extensions = at(cipher + 3) << 8 | at(cipher + 4);
    for (qsizetype i = cipher + 5; i + 4 <= qMin<qsizetype>(cipher + 5 + extensions, data.size());) {
        const int type = at(i) << 8 | at(i + 1), size = at(i + 2) << 8 | at(i + 3);
        if (type == 43 && size == 2)
            chosen = at(i + 4) << 8 | at(i + 5);
        i += 4 + size;
    }
    if (chosen != version) {
        reply.reason = QStringLiteral("the server answers with %1").arg(tlsVersionName(quint16(chosen)));
        return reply;
    }
    reply.accepted = true;
    const int id = at(cipher) << 8 | at(cipher + 1);
    reply.cipher = QStringLiteral("0x%1").arg(id, 4, 16, QLatin1Char('0'));
    for (const auto &[value, name] : Ciphers)
        if (value == id)
            reply.cipher = QString::fromLatin1(name);
    return reply;
}

quint16 startTlsPort(StartTls::Protocol protocol)
{
    using P = StartTls::Protocol;
    switch (protocol) {
    case P::Smtp: return 25;
    case P::Imap: return 143;
    case P::Pop3: return 110;
    case P::Ftp: return 21;
    case P::Ldap: return 389;
    case P::PostgreSql: return 5432;
    case P::Rdp: return 3389;
    case P::Xmpp: return 5222;
    case P::None: break;
    }
    return 443;
}

QByteArray StartTls::begin()
{
    switch (m_protocol) {
    case Protocol::None:
        m_ready = true;
        return {};
    case Protocol::Ldap: // ExtendedRequest 1.3.6.1.4.1.1466.20037
        return QByteArray::fromHex("301d02010177188016") + "1.3.6.1.4.1.1466.20037";
    case Protocol::PostgreSql: // SSLRequest
        return QByteArray::fromHex("0000000804d2162f");
    case Protocol::Rdp: // X.224 connection request: TLS or CredSSP
        return QByteArray::fromHex("030000130ee000000000000100080003000000");
    case Protocol::Xmpp:
        return "<?xml version='1.0'?><stream:stream to='" + m_host.toUtf8()
               + "' xmlns='jabber:client' xmlns:stream='http://etherx.jabber.org/streams' version='1.0'>";
    default:
        return {}; // the server speaks first
    }
}

QByteArray StartTls::feed(const QByteArray &data)
{
    m_buffer += data;
    if (m_buffer.size() > 65536)
        m_problem = QStringLiteral("The server says too much before TLS starts.");
    const auto refused = [this](const QString &what) {
        m_problem = QStringLiteral("The server does not offer STARTTLS: %1").arg(what.trimmed());
        return QByteArray();
    };
    switch (m_protocol) {
    case Protocol::Ldap:
        if (m_buffer.size() < 10)
            return {};
        // resultCode, in the ExtendedResponse: ENUMERATED 0 is success.
        if (const auto code = m_buffer.indexOf(QByteArray::fromHex("0a01")); code > 0 && code + 2 < m_buffer.size()) {
            if (m_buffer.at(code + 2) != 0)
                return refused(QStringLiteral("LDAP result %1").arg(int(m_buffer.at(code + 2))));
            m_ready = true;
        }
        return {};
    case Protocol::PostgreSql:
        if (m_buffer.startsWith('S'))
            m_ready = true;
        else if (!m_buffer.isEmpty())
            refused(QStringLiteral("PostgreSQL without TLS"));
        return {};
    case Protocol::Rdp:
        if (m_buffer.size() < 19) {
            if (m_buffer.size() == 11)
                refused(QStringLiteral("only the old RDP security"));
            return {};
        }
        if (m_buffer.at(11) == 2 && m_buffer.at(15) != 0)
            m_ready = true;
        else
            refused(QStringLiteral("only the old RDP security"));
        return {};
    case Protocol::Xmpp:
        if (m_step == 0 && m_buffer.contains("</stream:features>")) {
            if (!m_buffer.contains("urn:ietf:params:xml:ns:xmpp-tls"))
                return refused(QStringLiteral("not among its features"));
            m_step = 1;
            m_buffer.clear();
            return "<starttls xmlns='urn:ietf:params:xml:ns:xmpp-tls'/>";
        }
        if (m_step == 1 && m_buffer.contains("<proceed"))
            m_ready = true;
        return {};
    default:
        break;
    }
    // Line by line.
    for (;;) {
        const auto end = m_buffer.indexOf('\n');
        if (end < 0 || m_ready || !m_problem.isEmpty())
            return {};
        const QByteArray line = m_buffer.left(end).trimmed();
        m_buffer.remove(0, end + 1);
        if (m_greeting.isEmpty())
            m_greeting = QString::fromUtf8(line);
        const QString text = QString::fromUtf8(line);
        // SMTP and FTP: "250-…" goes on, "250 …" ends.
        const bool more = line.size() > 3 && line.at(3) == '-';
        switch (m_protocol) {
        case Protocol::Smtp:
            if (more)
                continue;
            if (m_step == 0) {
                m_step = 1;
                return line.startsWith("220") ? QByteArray("EHLO opsremote.invalid\r\n") : refused(text);
            }
            if (m_step == 1) {
                m_step = 2;
                return line.startsWith("250") ? QByteArray("STARTTLS\r\n") : refused(text);
            }
            m_ready = line.startsWith("220");
            return m_ready ? QByteArray() : refused(text);
        case Protocol::Ftp:
            if (more)
                continue;
            if (m_step == 0) {
                m_step = 1;
                return line.startsWith("220") ? QByteArray("AUTH TLS\r\n") : refused(text);
            }
            m_ready = line.startsWith("234");
            return m_ready ? QByteArray() : refused(text);
        case Protocol::Pop3:
            if (m_step == 0) {
                m_step = 1;
                return line.startsWith("+OK") ? QByteArray("STLS\r\n") : refused(text);
            }
            m_ready = line.startsWith("+OK");
            return m_ready ? QByteArray() : refused(text);
        case Protocol::Imap:
            if (m_step == 0) {
                m_step = 1;
                return line.startsWith("* OK") ? QByteArray("a1 STARTTLS\r\n") : refused(text);
            }
            if (!line.startsWith("a1 "))
                continue;
            m_ready = line.startsWith("a1 OK");
            return m_ready ? QByteArray() : refused(text);
        default:
            return {};
        }
    }
}

QByteArray sshHello()
{
    return "SSH-2.0-OpsRemote_check\r\n";
}

SshOffer readSshOffer(const QByteArray &data)
{
    SshOffer offer;
    // Lines before the version are allowed (RFC 4253, 4.2).
    qsizetype start = 0, end = -1;
    for (;;) {
        end = data.indexOf('\n', start);
        if (end < 0) {
            if (data.size() > 16384 || (data.size() >= 4 && start == 0 && !data.contains('\n') && data.size() > 255))
                offer.problem = QStringLiteral("This is not an SSH server.");
            return offer;
        }
        if (data.mid(start, 4) == "SSH-")
            break;
        start = end + 1;
    }
    offer.version = QString::fromUtf8(data.mid(start, end - start)).trimmed();
    if (offer.version.startsWith(QStringLiteral("SSH-1.")) && !offer.version.startsWith(QStringLiteral("SSH-1.99"))) {
        offer.problem = QStringLiteral("The server speaks only SSH 1, which is broken.");
        return offer;
    }
    const QByteArray packet = data.mid(end + 1);
    const auto number = [&packet](qsizetype at) {
        quint32 value = 0;
        for (int i = 0; i < 4; ++i)
            value = value << 8 | quint8(packet.at(at + i));
        return value;
    };
    if (packet.size() < 22)
        return offer;
    const quint32 size = number(0);
    if (size > 65536 || packet.at(5) != 20) {
        offer.problem = QStringLiteral("The server's offer cannot be read.");
        return offer;
    }
    if (packet.size() < qsizetype(size) + 4)
        return offer;
    QList<QStringList> lists;
    qsizetype at = 22;
    for (int i = 0; i < 10; ++i) {
        if (at + 4 > packet.size() || number(at) > size || at + 4 + qsizetype(number(at)) > packet.size()) {
            offer.problem = QStringLiteral("The server's offer cannot be read.");
            return offer;
        }
        const auto length = qsizetype(number(at));
        lists << QString::fromLatin1(packet.mid(at + 4, length)).split(QLatin1Char(','), Qt::SkipEmptyParts);
        at += 4 + length;
    }
    offer.keyExchange = lists[0];
    offer.hostKeys = lists[1];
    // Client to server first, then what only the other way has.
    const auto both = [&lists](int first) {
        QStringList all = lists[first];
        for (const auto &method : lists[first + 1])
            if (!all.contains(method))
                all << method;
        return all;
    };
    offer.ciphers = both(2);
    offer.macs = both(4);
    offer.compression = both(6);
    offer.complete = true;
    return offer;
}

namespace {

QByteArray sshString(const QByteArray &text)
{
    QByteArray result;
    for (int shift = 24; shift >= 0; shift -= 8)
        u8(&result, int(text.size() >> shift & 0xff));
    return result + text;
}

QByteArray sshPacket(const QByteArray &payload)
{
    int padding = 8 - (payload.size() + 5) % 8;
    if (padding < 4)
        padding += 8;
    QByteArray body(1, char(padding));
    body += payload + QByteArray(padding, '\0');
    return sshString(body);
}

}

QByteArray sshKeyRequest(const SshOffer &offer, const QString &hostKey)
{
    QByteArray first;
    QString exchange;
    const auto offers = [&offer](const char *name) { return offer.keyExchange.contains(QLatin1String(name)); };
    if (offers("curve25519-sha256") || offers("curve25519-sha256@libssh.org")) {
        exchange = offers("curve25519-sha256") ? QStringLiteral("curve25519-sha256") : QStringLiteral("curve25519-sha256@libssh.org");
        QByteArray share(32, '\0');
        randombytes_buf(share.data(), 32);
        first = '\x1e' + sshString(share);
    } else if (offers("ecdh-sha2-nistp256")) {
        // The curve's base point: a public key like any other.
        exchange = QStringLiteral("ecdh-sha2-nistp256");
        first = '\x1e' + sshString(QByteArray::fromHex("046b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4a13945d898c296"
                                                       "4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececbb6406837bf51f5"));
    } else {
        for (const char *name : {"diffie-hellman-group14-sha256", "diffie-hellman-group16-sha512", "diffie-hellman-group18-sha512",
                                 "diffie-hellman-group14-sha1", "diffie-hellman-group1-sha1"}) {
            if (exchange.isEmpty() && offers(name))
                exchange = QString::fromLatin1(name);
        }
        if (exchange.isEmpty())
            return {};
        first = '\x1e' + sshString(QByteArray(1, '\x02'));
    }
    QByteArray payload(1, '\x14');
    QByteArray cookie(16, '\0');
    randombytes_buf(cookie.data(), 16);
    payload += cookie + sshString(exchange.toLatin1()) + sshString(hostKey.toLatin1());
    // Whatever it likes: nothing is ever encrypted here.
    for (const auto &methods : {offer.ciphers, offer.ciphers, offer.macs, offer.macs, offer.compression, offer.compression})
        payload += sshString(methods.join(QLatin1Char(',')).toLatin1());
    payload += sshString({}) + sshString({}) + QByteArray(5, '\0');
    return sshPacket(payload) + sshPacket(first);
}

SshKey readSshKey(const QByteArray &data)
{
    SshKey key;
    qsizetype at = data.startsWith("SSH-") ? 0 : data.indexOf("\nSSH-") + 1;
    at = data.indexOf('\n', at) + 1;
    const auto number = [&data](qsizetype from) {
        quint32 value = 0;
        for (int i = 0; i < 4; ++i)
            value = value << 8 | quint8(data.at(from + i));
        return value;
    };
    while (at > 0 && at + 6 <= data.size()) {
        const quint32 size = number(at);
        if (size < 2 || size > 65536 || at + 4 + qsizetype(size) > data.size())
            return key;
        if (data.at(at + 5) == 31 && size > 10) {
            const quint32 length = number(at + 6);
            const QByteArray blob = data.mid(at + 10, length);
            if (length > size - 6 || blob.size() < 8)
                return key;
            const auto field = [&blob](int index) {
                qsizetype from = 0;
                for (;; --index) {
                    if (from + 4 > blob.size())
                        return QByteArray();
                    quint32 count = 0;
                    for (int i = 0; i < 4; ++i)
                        count = count << 8 | quint8(blob.at(from + i));
                    if (index == 0)
                        return blob.mid(from + 4, count);
                    from += 4 + qsizetype(count);
                }
            };
            key.type = QString::fromLatin1(field(0));
            key.fingerprint = QStringLiteral("SHA256:") + QString::fromLatin1(QCryptographicHash::hash(blob, QCryptographicHash::Sha256)
                                                                                 .toBase64(QByteArray::OmitTrailingEquals));
            QByteArray modulus = key.type == QStringLiteral("ssh-rsa") ? field(2) : key.type == QStringLiteral("ssh-dss") ? field(1) : QByteArray();
            while (modulus.startsWith('\0'))
                modulus.remove(0, 1);
            key.bits = !modulus.isEmpty() ? int(modulus.size() * 8)
                       : key.type.endsWith(QStringLiteral("384")) ? 384 : key.type.endsWith(QStringLiteral("521")) ? 521 : 256;
            return key;
        }
        at += 4 + size;
    }
    return key;
}

QString sshWeakness(const QString &kind, const QString &method)
{
    if (kind == QStringLiteral("kex")) {
        if (method.contains(QStringLiteral("group1-")))
            return QStringLiteral("a 1024-bit group: can be broken");
        if (method.endsWith(QStringLiteral("-sha1")))
            return QStringLiteral("SHA-1");
    } else if (kind == QStringLiteral("key")) {
        if (method == QStringLiteral("ssh-dss"))
            return QStringLiteral("DSA, 1024 bits");
        if (method == QStringLiteral("ssh-rsa"))
            return QStringLiteral("RSA signed with SHA-1");
    } else if (kind == QStringLiteral("cipher")) {
        if (method.contains(QStringLiteral("arcfour")))
            return QStringLiteral("RC4 is broken");
        if (method.contains(QStringLiteral("3des")) || method.contains(QStringLiteral("blowfish")) || method.contains(QStringLiteral("cast128")))
            return QStringLiteral("64-bit blocks");
        if (method.endsWith(QStringLiteral("-cbc")) || method.contains(QStringLiteral("-cbc@")))
            return QStringLiteral("CBC mode");
        if (method == QStringLiteral("none"))
            return QStringLiteral("no encryption");
    } else if (kind == QStringLiteral("mac")) {
        if (method.contains(QStringLiteral("md5")))
            return QStringLiteral("MD5");
        if (method.contains(QStringLiteral("-96")))
            return QStringLiteral("shortened to 96 bits");
        if (method.contains(QStringLiteral("umac-64")))
            return QStringLiteral("only 64 bits");
        if (method.contains(QStringLiteral("sha1")))
            return QStringLiteral("SHA-1");
    }
    return {};
}

}
