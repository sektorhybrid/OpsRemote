// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "snmpmessage.h"

#include <QHostAddress>
#include <QStringDecoder>

#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>

#include <utility>

namespace Snmp {

namespace {

enum Tag { Integer = 0x02, Octets = 0x04, Null = 0x05, Oid = 0x06, Sequence = 0x30, IpAddress = 0x40,
           Counter32 = 0x41, Gauge32 = 0x42, TimeTicks = 0x43, Opaque = 0x44, Counter64 = 0x46,
           NoObject = 0x80, NoInstance = 0x81, EndOfMib = 0x82, Get = 0xa0, GetNext = 0xa1, Answer = 0xa2, Report = 0xa8 };

QByteArray tlv(int tag, const QByteArray &content)
{
    QByteArray result(1, char(tag));
    const auto size = content.size();
    if (size < 128) {
        result += char(size);
    } else if (size < 256) {
        result += char(0x81);
        result += char(size);
    } else {
        result += char(0x82);
        result += char(size >> 8);
        result += char(size & 0xff);
    }
    return result + content;
}

QByteArray integer(qint64 value)
{
    QByteArray bytes;
    do {
        bytes.prepend(char(value & 0xff));
        value >>= 8;
    } while ((value != 0 && value != -1) || (value == 0) != !(bytes.at(0) & 0x80));
    return tlv(Integer, bytes);
}

QByteArray encodeOid(const QString &oid)
{
    QByteArray content;
    const auto parts = oid.split(QLatin1Char('.'));
    if (parts.size() < 2)
        return {};
    for (int i = 1; i < parts.size(); ++i) {
        bool ok = false;
        quint32 value = parts[i].toUInt(&ok);
        if (!ok)
            return {};
        if (i == 1) {
            const uint first = parts[0].toUInt(&ok);
            if (!ok || first > 2 || (first < 2 && value > 39))
                return {};
            value += first * 40;
        }
        QByteArray bytes(1, char(value & 0x7f));
        while (value >>= 7)
            bytes.prepend(char((value & 0x7f) | 0x80));
        content += bytes;
    }
    return tlv(Oid, content);
}

struct Node
{
    int tag = -1; // -1: nothing (more) there
    QByteArray content;
    qsizetype start = 0; // of the content, in what was read
};

// Reads one element at *position and moves past it.
Node take(const QByteArray &data, qsizetype *position)
{
    Node node;
    qsizetype at = *position;
    if (at + 2 > data.size())
        return node;
    const int tag = quint8(data.at(at++));
    qsizetype size = quint8(data.at(at++));
    if (size & 0x80) {
        const int count = int(size & 0x7f);
        if (count == 0 || count > 4 || at + count > data.size())
            return node;
        size = 0;
        for (int i = 0; i < count; ++i)
            size = size << 8 | quint8(data.at(at++));
    }
    if (size > data.size() - at)
        return node;
    node.tag = tag;
    node.start = at;
    node.content = data.mid(at, size);
    *position = at + size;
    return node;
}

qint64 toInteger(const QByteArray &bytes, bool isSigned = true)
{
    quint64 value = isSigned && !bytes.isEmpty() && bytes.at(0) & 0x80 ? ~quint64(0) : 0;
    for (const char c : bytes)
        value = value << 8 | quint8(c);
    return qint64(value);
}

QString decodeOid(const QByteArray &bytes)
{
    QStringList parts;
    quint64 value = 0;
    for (const char c : bytes) {
        value = value << 7 | (quint8(c) & 0x7f);
        if (quint8(c) & 0x80)
            continue;
        if (parts.isEmpty()) {
            const quint64 first = qMin<quint64>(value / 40, 2);
            parts << QString::number(first) << QString::number(value - first * 40);
        } else {
            parts << QString::number(value);
        }
        value = 0;
    }
    return parts.join(QLatin1Char('.'));
}

QString octetText(const QByteArray &bytes)
{
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString text = decoder.decode(bytes);
    bool readable = !decoder.hasError();
    for (const QChar c : text)
        readable = readable && (c.isPrint() || c == QLatin1Char('\n') || c == QLatin1Char('\r') || c == QLatin1Char('\t'));
    return readable ? text : QString::fromLatin1(bytes.toHex(' '));
}

Value readValue(const QString &oid, const Node &node)
{
    Value value;
    value.oid = oid;
    const auto number = [&] { return QString::number(quint64(toInteger(node.content, false))); };
    switch (node.tag) {
    case Integer: value.type = QStringLiteral("Number"); value.text = QString::number(toInteger(node.content)); break;
    case Octets: value.type = QStringLiteral("Text"); value.text = octetText(node.content); break;
    case Oid: value.type = QStringLiteral("OID"); value.text = oidName(decodeOid(node.content)); break;
    case Null: value.type = QStringLiteral("Nothing"); break;
    case IpAddress:
        value.type = QStringLiteral("Address");
        value.text = QHostAddress(quint32(toInteger(node.content, false))).toString();
        break;
    case Counter32:
    case Counter64: value.type = QStringLiteral("Counter"); value.text = number(); break;
    case Gauge32: value.type = QStringLiteral("Gauge"); value.text = number(); break;
    case TimeTicks: {
        const qint64 ticks = toInteger(node.content, false);
        value.type = QStringLiteral("Time");
        value.text = QStringLiteral("%1 d %2 h %3 min %4 s").arg(ticks / 8640000).arg(ticks / 360000 % 24)
                         .arg(ticks / 6000 % 60).arg(ticks / 100 % 60);
        break;
    }
    case NoObject: value.end = true; value.text = QStringLiteral("no such object"); break;
    case NoInstance: value.end = true; value.text = QStringLiteral("no such instance"); break;
    case EndOfMib: value.end = true; value.text = QStringLiteral("the end"); break;
    default: value.type = QStringLiteral("Type %1").arg(node.tag); value.text = QString::fromLatin1(node.content.toHex(' '));
    }
    return value;
}

const EVP_MD *digestOf(Auth auth)
{
    switch (auth) {
    case Auth::Md5: return EVP_md5();
    case Auth::Sha224: return EVP_sha224();
    case Auth::Sha256: return EVP_sha256();
    case Auth::Sha384: return EVP_sha384();
    case Auth::Sha512: return EVP_sha512();
    default: return EVP_sha1();
    }
}

int digestSize(Auth auth)
{
    switch (auth) {
    case Auth::None: return 0;
    case Auth::Sha224: return 16;
    case Auth::Sha256: return 24;
    case Auth::Sha384: return 32;
    case Auth::Sha512: return 48;
    default: return 12;
    }
}

QByteArray hash(const EVP_MD *digest, std::initializer_list<QByteArray> parts)
{
    unsigned char out[EVP_MAX_MD_SIZE];
    unsigned int size = 0;
    EVP_MD_CTX *context = EVP_MD_CTX_new();
    EVP_DigestInit_ex(context, digest, nullptr);
    for (const auto &part : parts)
        EVP_DigestUpdate(context, part.constData(), size_t(part.size()));
    EVP_DigestFinal_ex(context, out, &size);
    EVP_MD_CTX_free(context);
    return QByteArray(reinterpret_cast<char *>(out), int(size));
}

// RFC 3414 A.2: a megabyte of the password, then bound to the agent.
QByteArray localKey(Auth auth, const QByteArray &password, const QByteArray &engine)
{
    if (password.isEmpty())
        return {};
    QByteArray megabyte;
    megabyte.reserve(1048576 + password.size());
    while (megabyte.size() < 1048576)
        megabyte += password;
    megabyte.truncate(1048576);
    const auto digest = digestOf(auth);
    const auto key = hash(digest, {megabyte});
    return hash(digest, {key, engine, key});
}

QByteArray aes(const QByteArray &key, const QByteArray &iv, const QByteArray &data, bool encrypt)
{
    QByteArray out(data.size() + 16, '\0');
    int size = 0;
    EVP_CIPHER_CTX *context = EVP_CIPHER_CTX_new();
    const auto bytes = [](const QByteArray &value) { return reinterpret_cast<const unsigned char *>(value.constData()); };
    const bool ok = EVP_CipherInit_ex(context, EVP_aes_128_cfb128(), nullptr, bytes(key), bytes(iv), encrypt ? 1 : 0) == 1
                    && EVP_CipherUpdate(context, reinterpret_cast<unsigned char *>(out.data()), &size, bytes(data), int(data.size())) == 1;
    EVP_CIPHER_CTX_free(context);
    return ok ? out.left(size) : QByteArray();
}

QByteArray four(quint32 value)
{
    QByteArray result;
    for (int shift = 24; shift >= 0; shift -= 8)
        result += char(value >> shift & 0xff);
    return result;
}

constexpr std::pair<const char *, const char *> Known[] = {
    {"system", "1.3.6.1.2.1.1"}, {"sysDescr", "1.3.6.1.2.1.1.1"}, {"sysObjectID", "1.3.6.1.2.1.1.2"},
    {"sysUpTime", "1.3.6.1.2.1.1.3"}, {"sysContact", "1.3.6.1.2.1.1.4"}, {"sysName", "1.3.6.1.2.1.1.5"},
    {"sysLocation", "1.3.6.1.2.1.1.6"}, {"sysServices", "1.3.6.1.2.1.1.7"},
    {"interfaces", "1.3.6.1.2.1.2"}, {"ifNumber", "1.3.6.1.2.1.2.1"}, {"ifTable", "1.3.6.1.2.1.2.2"},
    {"ifIndex", "1.3.6.1.2.1.2.2.1.1"}, {"ifDescr", "1.3.6.1.2.1.2.2.1.2"}, {"ifType", "1.3.6.1.2.1.2.2.1.3"},
    {"ifMtu", "1.3.6.1.2.1.2.2.1.4"}, {"ifSpeed", "1.3.6.1.2.1.2.2.1.5"}, {"ifPhysAddress", "1.3.6.1.2.1.2.2.1.6"},
    {"ifAdminStatus", "1.3.6.1.2.1.2.2.1.7"}, {"ifOperStatus", "1.3.6.1.2.1.2.2.1.8"},
    {"ifInOctets", "1.3.6.1.2.1.2.2.1.10"}, {"ifInErrors", "1.3.6.1.2.1.2.2.1.14"},
    {"ifOutOctets", "1.3.6.1.2.1.2.2.1.16"}, {"ifOutErrors", "1.3.6.1.2.1.2.2.1.20"},
    {"ipAddrTable", "1.3.6.1.2.1.4.20"}, {"ifXTable", "1.3.6.1.2.1.31.1.1"}, {"ifName", "1.3.6.1.2.1.31.1.1.1.1"},
    {"ifHCInOctets", "1.3.6.1.2.1.31.1.1.1.6"}, {"ifHCOutOctets", "1.3.6.1.2.1.31.1.1.1.10"},
    {"ifAlias", "1.3.6.1.2.1.31.1.1.1.18"}, {"hrSystemUptime", "1.3.6.1.2.1.25.1.1"},
    {"hrStorageTable", "1.3.6.1.2.1.25.2.3"}, {"hrStorageDescr", "1.3.6.1.2.1.25.2.3.1.3"},
    {"hrStorageSize", "1.3.6.1.2.1.25.2.3.1.5"}, {"hrStorageUsed", "1.3.6.1.2.1.25.2.3.1.6"},
    {"hrProcessorLoad", "1.3.6.1.2.1.25.3.3.1.2"}, {"hrSWRunName", "1.3.6.1.2.1.25.4.2.1.2"},
    {"entPhysicalTable", "1.3.6.1.2.1.47.1.1.1"}, {"laLoad", "1.3.6.1.4.1.2021.10.1.3"},
    {"memTotalReal", "1.3.6.1.4.1.2021.4.5"}, {"memAvailReal", "1.3.6.1.4.1.2021.4.6"}};

}

QString oidFromText(const QString &text)
{
    QString oid = text.trimmed();
    if (oid.startsWith(QLatin1Char('.')))
        oid.remove(0, 1);
    const QString first = oid.section(QLatin1Char('.'), 0, 0);
    for (const auto &[name, value] : Known) {
        if (first.compare(QLatin1String(name), Qt::CaseInsensitive) == 0)
            oid = QString::fromLatin1(value) + oid.mid(first.size());
    }
    return encodeOid(oid).isEmpty() ? QString() : oid;
}

QString oidName(const QString &oid)
{
    QString best;
    qsizetype length = 0;
    for (const auto &[name, value] : Known) {
        const auto prefix = QString::fromLatin1(value);
        if (prefix.size() > length && (oid == prefix || oid.startsWith(prefix + QLatin1Char('.')))) {
            length = prefix.size();
            best = QString::fromLatin1(name) + oid.mid(length);
        }
    }
    return best.isEmpty() ? oid : best;
}

QString errorText(int status)
{
    switch (status) {
    case 1: return QStringLiteral("the answer is too big");
    case 2: return QStringLiteral("no such name");
    case 5: return QStringLiteral("the agent has a general error");
    case 6: return QStringLiteral("no access");
    case 16: return QStringLiteral("not authorized");
    default: return QStringLiteral("error %1").arg(status);
    }
}

QByteArray Client::discovery(int requestId) const
{
    const auto global = tlv(Sequence, integer(requestId) + integer(65507) + tlv(Octets, QByteArray(1, '\x04')) + integer(3));
    const auto security = tlv(Sequence, tlv(Octets, {}) + integer(0) + integer(0) + tlv(Octets, {}) + tlv(Octets, {}) + tlv(Octets, {}));
    const auto pdu = tlv(Get, integer(requestId) + integer(0) + integer(0) + tlv(Sequence, {}));
    return tlv(Sequence, integer(3) + global + tlv(Octets, security)
                             + tlv(Sequence, tlv(Octets, {}) + tlv(Octets, {}) + pdu));
}

QByteArray Client::digest(const QByteArray &message) const
{
    unsigned char out[EVP_MAX_MD_SIZE];
    unsigned int size = 0;
    HMAC(digestOf(m_settings.auth), m_authKey.constData(), int(m_authKey.size()),
         reinterpret_cast<const unsigned char *>(message.constData()), size_t(message.size()), out, &size);
    return QByteArray(reinterpret_cast<char *>(out), digestSize(m_settings.auth));
}

QByteArray Client::request(int requestId, const QString &oid, bool next)
{
    const auto encoded = encodeOid(oid);
    if (encoded.isEmpty())
        return {};
    const auto pdu = tlv(next ? GetNext : Get, integer(requestId) + integer(0) + integer(0)
                                                   + tlv(Sequence, tlv(Sequence, encoded + tlv(Null, {}))));
    if (m_settings.version != 3)
        return tlv(Sequence, integer(m_settings.version == 1 ? 0 : 1) + tlv(Octets, m_settings.community) + pdu);
    const bool auth = m_settings.auth != Auth::None;
    const bool encrypt = auth && m_settings.encrypt;
    QByteArray scoped = tlv(Sequence, tlv(Octets, m_engine) + tlv(Octets, {}) + pdu);
    QByteArray salt;
    if (encrypt) {
        salt.resize(8);
        RAND_bytes(reinterpret_cast<unsigned char *>(salt.data()), 8);
        scoped = tlv(Octets, aes(m_privacyKey.left(16), four(quint32(m_boots)) + four(quint32(m_time)) + salt, scoped, true));
    }
    const char flags = char(0x04 | (auth ? 1 : 0) | (encrypt ? 2 : 0));
    const auto global = tlv(Sequence, integer(requestId) + integer(65507) + tlv(Octets, QByteArray(1, flags)) + integer(3));
    const auto build = [&](const QByteArray &mac) {
        const auto security = tlv(Sequence, tlv(Octets, m_engine) + integer(m_boots) + integer(m_time)
                                                + tlv(Octets, m_settings.user) + tlv(Octets, mac) + tlv(Octets, salt));
        return tlv(Sequence, integer(3) + global + tlv(Octets, security) + scoped);
    };
    if (!auth)
        return build({});
    return build(digest(build(QByteArray(digestSize(m_settings.auth), '\0'))));
}

Response Client::parse(const QByteArray &data, QString *problem)
{
    Response response;
    qsizetype at = 0;
    const auto message = take(data, &at);
    at = 0;
    const auto version = take(message.content, &at);
    if (message.tag != Sequence || version.tag != Integer) {
        *problem = QStringLiteral("The answer is not SNMP.");
        return response;
    }
    // Another version than asked for: an unsigned SNMP 2c answer must not pass
    // for a signed one.
    const auto wanted = m_settings.version == 3 ? 3 : m_settings.version - 1;
    if (toInteger(version.content) != wanted) {
        *problem = QStringLiteral("The answer is in another SNMP version than asked for.");
        return response;
    }
    QByteArray scoped;
    if (wanted != 3) {
        take(message.content, &at); // the community
        scoped = message.content.mid(at);
    } else {
        const auto global = take(message.content, &at);
        const auto securityOctets = take(message.content, &at);
        const auto body = take(message.content, &at);
        qsizetype inner = 0;
        take(global.content, &inner);
        take(global.content, &inner);
        const auto flags = take(global.content, &inner).content;
        inner = 0;
        const auto security = take(securityOctets.content, &inner);
        qsizetype field = 0;
        const auto engine = take(security.content, &field);
        const auto boots = take(security.content, &field);
        const auto time = take(security.content, &field);
        take(security.content, &field); // the user
        const auto mac = take(security.content, &field);
        const auto salt = take(security.content, &field);
        if (salt.tag != Octets || body.tag < 0 || flags.isEmpty()) {
            *problem = QStringLiteral("The answer is not SNMP 3.");
            return response;
        }
        const bool encrypted = flags.at(0) & 2;
        if (encrypted && salt.content.size() != 8) {
            *problem = QStringLiteral("The answer is not SNMP 3.");
            return response;
        }
        bool checked = false;
        if (flags.at(0) & 1 && m_settings.auth != Auth::None && !m_authKey.isEmpty()) {
            // Over the message with zeros where the signature is.
            const qsizetype offset = message.start + securityOctets.start + security.start + mac.start;
            QByteArray blank = data;
            blank.replace(offset, mac.content.size(), QByteArray(mac.content.size(), '\0'));
            if (mac.content.size() != digestSize(m_settings.auth) || digest(blank) != mac.content) {
                *problem = QStringLiteral("The answer's signature is wrong: not from this agent, or another password.");
                return response;
            }
            checked = true;
        }
        if (m_engine != engine.content && !engine.content.isEmpty() && m_engine.isEmpty()) {
            m_engine = engine.content;
            m_authKey = localKey(m_settings.auth, m_settings.authPassword, m_engine);
            m_privacyKey = localKey(m_settings.auth, m_settings.encryptPassword, m_engine);
        }
        m_boots = int(toInteger(boots.content));
        m_time = int(toInteger(time.content));
        QByteArray plain;
        if (encrypted) {
            // aes() reads 16 bytes of the key.
            if (m_privacyKey.size() < 16) {
                *problem = QStringLiteral("The answer is encrypted, and no password for that is given.");
                return response;
            }
            plain = aes(m_privacyKey.left(16), four(quint32(m_boots)) + four(quint32(m_time)) + salt.content, body.content, false);
            qsizetype start = 0;
            plain = take(plain, &start).content;
        } else {
            plain = body.content;
        }
        inner = 0;
        take(plain, &inner);
        take(plain, &inner);
        scoped = plain.mid(inner);
        // An answer to a signed request must be signed too, and checked; only a
        // report may come without.
        if (!checked && m_settings.auth != Auth::None && !scoped.isEmpty() && quint8(scoped.at(0)) != Report) {
            *problem = QStringLiteral("The answer is not signed.");
            return response;
        }
    }
    at = 0;
    const auto pdu = take(scoped, &at);
    if (pdu.tag != Answer && pdu.tag != Report) {
        *problem = QStringLiteral("The answer cannot be read (another password?).");
        return response;
    }
    at = 0;
    response.requestId = int(toInteger(take(pdu.content, &at).content));
    response.error = int(toInteger(take(pdu.content, &at).content));
    take(pdu.content, &at);
    const auto list = take(pdu.content, &at);
    at = 0;
    for (;;) {
        const auto binding = take(list.content, &at);
        if (binding.tag != Sequence)
            break;
        qsizetype inner = 0;
        const auto oid = take(binding.content, &inner);
        response.values << readValue(decodeOid(oid.content), take(binding.content, &inner));
    }
    response.valid = true;
    response.report = pdu.tag == Report;
    if (response.report && !response.values.isEmpty()) {
        // usmStats (RFC 3414)
        const QString oid = response.values.constFirst().oid;
        const int which = oid.section(QLatin1Char('.'), 9, 9).toInt();
        static const char *const reasons[] = {"", "The agent does not offer this security level.",
                                              "The agent's clock does not fit.", "The agent does not know this user.",
                                              "", "The password is wrong (or its method).",
                                              "The encryption password is wrong."};
        // 4, unknown engine: the answer to discovery.
        if (oid.startsWith(QStringLiteral("1.3.6.1.6.3.15.1.1.")) && which >= 1 && which <= 6)
            response.problem = QString::fromLatin1(reasons[which]);
        else
            response.problem = QStringLiteral("The agent refused: %1").arg(oid);
    }
    return response;
}

}
