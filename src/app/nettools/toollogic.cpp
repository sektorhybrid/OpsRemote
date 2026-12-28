// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "toollogic.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QLocale>
#include <QRegularExpression>
#include <QTimeZone>
#include <QUrl>
#include <QUuid>

#include <openssl/bio.h>
#include <openssl/ec.h>
#include <openssl/ecdsa.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <openssl/crypto.h>
#include <sodium.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <memory>

namespace ToolLogic {

namespace {

// An address of either kind as 128 bits.
struct Bits
{
    quint64 high = 0;
    quint64 low = 0;
};

Bits toBits(const QHostAddress &address)
{
    if (address.protocol() == QAbstractSocket::IPv4Protocol)
        return {0, address.toIPv4Address()};
    Bits bits;
    const auto bytes = address.toIPv6Address();
    for (int i = 0; i < 8; ++i) {
        bits.high = bits.high << 8 | bytes[i];
        bits.low = bits.low << 8 | bytes[i + 8];
    }
    return bits;
}

QHostAddress toAddress(const Bits &bits, bool v6)
{
    if (!v6)
        return QHostAddress(quint32(bits.low));
    Q_IPV6ADDR bytes;
    for (int i = 0; i < 8; ++i) {
        bytes[i] = quint8(bits.high >> (56 - 8 * i));
        bytes[i + 8] = quint8(bits.low >> (56 - 8 * i));
    }
    return QHostAddress(bytes);
}

// The lowest `count` bits set.
Bits ones(int count)
{
    const auto some = [](int n) { return n <= 0 ? 0 : n >= 64 ? ~quint64(0) : (quint64(1) << n) - 1; };
    return {some(count - 64), some(count)};
}

Bits plus(Bits a, Bits b)
{
    const quint64 low = a.low + b.low;
    return {a.high + b.high + (low < a.low ? 1 : 0), low};
}

// 2^bits, readable.
QString power(int bits)
{
    return bits < 63 ? QLocale(QLocale::English).toString(qint64(1) << bits) : QStringLiteral("2^%1").arg(bits);
}

bool parseSubnet(const QString &text, QHostAddress *address, int *prefix, QString *problem)
{
    static const QRegularExpression separator(QStringLiteral("[/\\s]+"));
    const auto parts = text.trimmed().split(separator, Qt::SkipEmptyParts);
    if (parts.isEmpty() || parts.size() > 2 || !address->setAddress(parts[0])) {
        *problem = QStringLiteral("Enter an address and its size, for example 10.0.0.5/22 or 10.0.0.5 255.255.252.0.");
        return false;
    }
    address->setScopeId(QString());
    const int most = address->protocol() == QAbstractSocket::IPv6Protocol ? 128 : 32;
    if (parts.size() == 1) {
        *prefix = most;
        return true;
    }
    bool ok = false;
    *prefix = parts[1].toInt(&ok);
    if (ok && *prefix >= 0 && *prefix <= most)
        return true;
    // A mask, or a wildcard mask (0.0.3.255).
    const QHostAddress mask(parts[1]);
    if (most == 32 && mask.protocol() == QAbstractSocket::IPv4Protocol) {
        for (quint32 value : {mask.toIPv4Address(), ~mask.toIPv4Address()}) {
            const int count = value == 0 ? 0 : 32 - std::countr_zero(value);
            if (value == quint32(~ones(32 - count).low)) {
                *prefix = count;
                return true;
            }
        }
    }
    *problem = QStringLiteral("\"%1\" is not a prefix length (0 to %2) or a network mask.").arg(parts[1]).arg(most);
    return false;
}

QString kindOf(const QHostAddress &address)
{
    if (address.isLoopback())
        return QStringLiteral("this computer only (loopback)");
    if (address.isMulticast())
        return QStringLiteral("multicast");
    if (address.isLinkLocal())
        return QStringLiteral("this link only (link-local)");
    if (address.isInSubnet(QHostAddress(QStringLiteral("100.64.0.0")), 10))
        return QStringLiteral("shared by a provider (carrier NAT)");
    for (const char *net : {"192.0.2.0/24", "198.51.100.0/24", "203.0.113.0/24", "2001:db8::/32"})
        if (address.isInSubnet(QHostAddress::parseSubnet(QString::fromLatin1(net))))
            return QStringLiteral("for documentation");
    if (address.isPrivateUse() || address.isUniqueLocalUnicast())
        return QStringLiteral("private");
    return address.isGlobal() ? QStringLiteral("public") : QStringLiteral("special use");
}

QString randomFrom(const QString &characters, int length)
{
    QString result;
    for (int i = 0; i < length; ++i)
        result += characters.at(randombytes_uniform(uint32_t(characters.size())));
    return result;
}

QStringList characterSets(const PasswordRules &rules)
{
    QStringList sets;
    if (rules.upper)
        sets << QStringLiteral("ABCDEFGHIJKLMNOPQRSTUVWXYZ");
    if (rules.lower)
        sets << QStringLiteral("abcdefghijklmnopqrstuvwxyz");
    if (rules.digits)
        sets << QStringLiteral("0123456789");
    QString signs;
    for (const QChar sign : rules.signs)
        if (AllSigns.contains(sign) && !signs.contains(sign))
            signs += sign;
    if (!signs.isEmpty())
        sets << signs;
    if (rules.noLookalikes) {
        for (auto &set : sets)
            set.remove(QRegularExpression(QStringLiteral("[O0Il1]")));
    }
    return sets;
}

// The letters and digits among the sets: a password begins and ends with one,
// so that no sign is taken for an option ("-x"), a comment or the end of a
// sentence. Without letters and digits: all.
QString endCharacters(const QStringList &sets)
{
    QString ends;
    for (const auto &set : sets)
        if (set.front().isLetterOrNumber())
            ends += set;
    return ends.isEmpty() ? sets.join(QString()) : ends;
}

QString jsonText(const QByteArray &data)
{
    const auto document = QJsonDocument::fromJson(data);
    return document.isNull() ? QString() : QString::fromUtf8(document.toJson(QJsonDocument::Indented)).trimmed();
}

QString agoText(qint64 seconds)
{
    const qint64 size = std::abs(seconds);
    QString text = size < 60 ? QStringLiteral("%1 s").arg(size)
                   : size < 3600 ? QStringLiteral("%1 min").arg(size / 60)
                   : size < 172800 ? QStringLiteral("%1 h").arg(size / 3600)
                                   : QStringLiteral("%1 days").arg(size / 86400);
    return seconds == 0 ? QStringLiteral("now") : seconds > 0 ? QStringLiteral("in %1").arg(text) : QStringLiteral("%1 ago").arg(text);
}

}

Rows subnet(const QString &text, QString *problem)
{
    QHostAddress address;
    int prefix = 0;
    if (!parseSubnet(text, &address, &prefix, problem))
        return {};
    const bool v6 = address.protocol() == QAbstractSocket::IPv6Protocol;
    const int size = v6 ? 128 : 32;
    const Bits host = ones(size - prefix);
    const Bits bits = toBits(address);
    const Bits first{bits.high & ~host.high, bits.low & ~host.low};
    const Bits last{first.high | host.high, first.low | host.low};
    const QString network = toAddress(first, v6).toString();
    Rows rows;
    rows << qMakePair(QStringLiteral("Address"), address.toString());
    rows << qMakePair(QStringLiteral("Network"), QStringLiteral("%1/%2").arg(network).arg(prefix));
    if (!v6) {
        const quint32 mask = quint32(~host.low);
        rows << qMakePair(QStringLiteral("Network mask"), QHostAddress(mask).toString());
        rows << qMakePair(QStringLiteral("Wildcard mask"), QHostAddress(~mask).toString());
        if (prefix < 31)
            rows << qMakePair(QStringLiteral("Broadcast"), toAddress(last, v6).toString());
    }
    // The first and last of an IPv4 network are not for computers, except in
    // a /31 (RFC 3021) and a /32.
    const bool ends = !v6 && prefix < 31;
    const Bits one{0, 1};
    const Bits lowest = ends ? plus(first, one) : first;
    const Bits highest = ends ? Bits{0, last.low - 1} : last;
    rows << qMakePair(QStringLiteral("First computer"), toAddress(lowest, v6).toString());
    rows << qMakePair(QStringLiteral("Last computer"), toAddress(highest, v6).toString());
    rows << qMakePair(QStringLiteral("Computers"),
                      ends ? QLocale(QLocale::English).toString((qint64(1) << (size - prefix)) - 2) : power(size - prefix));
    rows << qMakePair(QStringLiteral("Kind"), kindOf(address));
    if (v6) {
        QStringList parts;
        const auto bytes = address.toIPv6Address();
        for (int i = 0; i < 16; i += 2)
            parts << QStringLiteral("%1").arg(bytes[i] << 8 | bytes[i + 1], 4, 16, QLatin1Char('0'));
        rows << qMakePair(QStringLiteral("Written out"), parts.join(QLatin1Char(':')));
    } else {
        rows << qMakePair(QStringLiteral("As a number"), QString::number(quint32(bits.low)));
        rows << qMakePair(QStringLiteral("Hexadecimal"), QStringLiteral("0x%1").arg(quint32(bits.low), 8, 16, QLatin1Char('0')));
    }
    return rows;
}

QStringList splitSubnet(const QString &text, int prefix, int limit, QString *total, QString *problem)
{
    QHostAddress address;
    int from = 0;
    if (!parseSubnet(text, &address, &from, problem))
        return {};
    const bool v6 = address.protocol() == QAbstractSocket::IPv6Protocol;
    const int size = v6 ? 128 : 32;
    if (prefix < from || prefix > size) {
        *problem = QStringLiteral("A /%1 can be split into /%1 to /%2.").arg(from).arg(size);
        return {};
    }
    *total = power(prefix - from);
    const Bits host = ones(size - from);
    Bits at = toBits(address);
    at = {at.high & ~host.high, at.low & ~host.low};
    const Bits step = plus(ones(size - prefix), {0, 1});
    QStringList result;
    const qint64 count = prefix - from > 30 ? limit : qMin<qint64>(limit, qint64(1) << (prefix - from));
    for (qint64 i = 0; i < count; ++i, at = plus(at, step))
        result << QStringLiteral("%1/%2").arg(toAddress(at, v6).toString()).arg(prefix);
    return result;
}

QString password(const PasswordRules &rules, const QStringList &words)
{
    using Kind = PasswordRules::Kind;
    switch (rules.kind) {
    case Kind::Words: {
        QStringList chosen;
        for (int i = 0; i < rules.length && !words.isEmpty(); ++i)
            chosen << words.at(randombytes_uniform(uint32_t(words.size())));
        return chosen.join(rules.separator);
    }
    case Kind::Pin:
        return randomFrom(QStringLiteral("0123456789"), rules.length);
    case Kind::Uuid4:
        return QUuid::createUuid().toString(QUuid::WithoutBraces);
    case Kind::Uuid7: {
        // RFC 9562: 48 bits of the time in milliseconds, then random ones.
        unsigned char bytes[16];
        randombytes_buf(bytes, sizeof bytes);
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        for (int i = 0; i < 6; ++i)
            bytes[i] = uchar(now >> (40 - 8 * i));
        bytes[6] = uchar((bytes[6] & 0x0f) | 0x70);
        bytes[8] = uchar((bytes[8] & 0x3f) | 0x80);
        return QUuid::fromRfc4122(QByteArrayView(bytes, 16)).toString(QUuid::WithoutBraces);
    }
    case Kind::Hex: {
        QByteArray bytes(rules.length, '\0');
        randombytes_buf(bytes.data(), size_t(bytes.size()));
        return QString::fromLatin1(bytes.toHex());
    }
    case Kind::Password:
        break;
    }
    const auto sets = characterSets(rules);
    const QString all = sets.join(QString());
    if (all.isEmpty())
        return {};
    // One of each kind chosen, as many sites ask for: made again until so.
    // (Choosing the places by hand would make some passwords likelier.)
    const bool each = rules.length >= sets.size();
    const QString ends = endCharacters(sets);
    for (;;) {
        const QString result = rules.length < 2 ? randomFrom(ends, rules.length)
                                                : randomFrom(ends, 1) + randomFrom(all, rules.length - 2) + randomFrom(ends, 1);
        if (!each || std::all_of(sets.cbegin(), sets.cend(), [&](const QString &set) {
                return std::any_of(result.cbegin(), result.cend(), [&](QChar c) { return set.contains(c); });
            }))
            return result;
    }
}

double passwordBits(const PasswordRules &rules, qsizetype words)
{
    using Kind = PasswordRules::Kind;
    switch (rules.kind) {
    case Kind::Words: return words > 0 ? rules.length * std::log2(double(words)) : 0;
    case Kind::Pin: return rules.length * std::log2(10.0);
    case Kind::Uuid4: return 122;
    case Kind::Uuid7: return 74;
    case Kind::Hex: return rules.length * 8;
    case Kind::Password: break;
    }
    const auto sets = characterSets(rules);
    if (sets.isEmpty())
        return 0;
    const int ends = qMin(rules.length, 2);
    return ends * std::log2(double(endCharacters(sets).size())) + (rules.length - ends) * std::log2(double(sets.join(QString()).size()));
}

QString strengthText(double bits)
{
    const char *word = bits < 40 ? "weak" : bits < 60 ? "fair, not for the internet" : bits < 80 ? "good" : bits < 112 ? "strong" : "very strong";
    return QStringLiteral("%1 bits, %2").arg(int(bits)).arg(QString::fromLatin1(word));
}

QByteArray encode(Encoding encoding, const QByteArray &data)
{
    switch (encoding) {
    case Encoding::Base64: return data.toBase64();
    case Encoding::Base64Url: return data.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    case Encoding::Hex: return data.toHex(' ');
    case Encoding::Url: return data.toPercentEncoding();
    case Encoding::Html: return QString::fromUtf8(data).toHtmlEscaped().replace(QLatin1Char('\''), QStringLiteral("&#39;")).toUtf8();
    case Encoding::Json: return QJsonDocument::fromJson(data).toJson(QJsonDocument::Compact);
    }
    return {};
}

QByteArray decode(Encoding encoding, const QByteArray &text, QString *problem)
{
    QByteArray plain = text;
    switch (encoding) {
    case Encoding::Base64:
    case Encoding::Base64Url: {
        plain.replace('\n', "").replace('\r', "").replace(' ', "").replace('\t', "");
        // Either alphabet is understood.
        plain.replace('-', '+').replace('_', '/');
        const auto result = QByteArray::fromBase64Encoding(plain, QByteArray::AbortOnBase64DecodingErrors);
        if (result.decodingStatus != QByteArray::Base64DecodingStatus::Ok) {
            *problem = QStringLiteral("This is not Base64.");
            return {};
        }
        return result.decoded;
    }
    case Encoding::Hex: {
        plain.replace("0x", "").replace("0X", "").replace("\\x", "");
        for (const char c : {' ', '\n', '\r', '\t', ':', ',', '-'})
            plain.replace(c, "");
        for (const char c : std::as_const(plain)) {
            if (!std::isxdigit(uchar(c))) {
                *problem = QStringLiteral("\"%1\" is not a hexadecimal digit.").arg(QLatin1Char(c));
                return {};
            }
        }
        if (plain.size() % 2) {
            *problem = QStringLiteral("An odd number of hexadecimal digits: one is missing.");
            return {};
        }
        return QByteArray::fromHex(plain);
    }
    case Encoding::Url:
        return QByteArray::fromPercentEncoding(plain.replace('+', ' '));
    case Encoding::Html: {
        QString html = QString::fromUtf8(plain), result;
        static const QRegularExpression entity(QStringLiteral("&(#x[0-9a-fA-F]{1,6}|#[0-9]{1,7}|[a-zA-Z]{2,8});"));
        static const QHash<QString, char32_t> names{{QStringLiteral("amp"), U'&'}, {QStringLiteral("lt"), U'<'},
            {QStringLiteral("gt"), U'>'}, {QStringLiteral("quot"), U'"'}, {QStringLiteral("apos"), U'\''},
            {QStringLiteral("nbsp"), U'\u00a0'}, {QStringLiteral("copy"), U'\u00a9'}, {QStringLiteral("euro"), U'\u20ac'}};
        qsizetype from = 0;
        for (auto it = entity.globalMatch(html); it.hasNext();) {
            const auto match = it.next();
            const QString name = match.captured(1);
            char32_t code = name.startsWith(QStringLiteral("#x")) ? name.mid(2).toUInt(nullptr, 16)
                            : name.startsWith(QLatin1Char('#')) ? name.mid(1).toUInt() : names.value(name, 0);
            result += html.mid(from, match.capturedStart() - from);
            result += code > 0 && code <= 0x10ffff ? QString::fromUcs4(&code, 1) : match.captured(0);
            from = match.capturedEnd();
        }
        return (result + html.mid(from)).toUtf8();
    }
    case Encoding::Json: {
        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(plain, &error);
        if (error.error != QJsonParseError::NoError) {
            const auto line = plain.left(error.offset).count('\n') + 1;
            *problem = QStringLiteral("Not JSON: %1 (line %2).").arg(error.errorString()).arg(line);
            return {};
        }
        return document.toJson(QJsonDocument::Indented);
    }
    }
    return {};
}

Token readToken(const QString &text, qint64 now)
{
    Token token;
    QString plain = text.trimmed();
    if (plain.startsWith(QStringLiteral("Bearer "), Qt::CaseInsensitive))
        plain = plain.mid(7).trimmed();
    const auto parts = plain.split(QLatin1Char('.'));
    if (parts.size() != 3) {
        token.problem = parts.size() == 5 ? QStringLiteral("This token is encrypted (JWE): only its receiver can read it.")
                                          : QStringLiteral("A JWT has three parts with dots between them; this has %1.").arg(parts.size());
        return token;
    }
    const auto part = [](const QString &value) {
        return QByteArray::fromBase64(value.toLatin1(), QByteArray::Base64UrlEncoding);
    };
    const QByteArray header = part(parts[0]), payload = part(parts[1]);
    token.header = jsonText(header);
    token.payload = jsonText(payload);
    if (token.header.isEmpty() || token.payload.isEmpty()) {
        token.problem = QStringLiteral("The %1 is not JSON.").arg(token.header.isEmpty() ? QStringLiteral("first part") : QStringLiteral("second part"));
        return token;
    }
    token.valid = true;
    token.algorithm = QJsonDocument::fromJson(header).object().value(QStringLiteral("alg")).toString();
    token.signedPart = (parts[0] + QLatin1Char('.') + parts[1]).toLatin1();
    token.signature = part(parts[2]);
    const auto claims = QJsonDocument::fromJson(payload).object();
    const auto words = [](const QJsonValue &value) {
        QStringList list;
        for (const auto &entry : value.isArray() ? value.toArray() : QJsonArray{value})
            list << entry.toVariant().toString();
        return list.join(QStringLiteral(", "));
    };
    token.claims << qMakePair(QStringLiteral("Signed with"), token.algorithm.isEmpty() ? QStringLiteral("nothing named") : token.algorithm);
    for (const auto &[key, name] : {std::pair{"iss", "Issued by"}, {"sub", "About"}, {"aud", "For"}, {"scope", "Allows"}, {"jti", "Number"}})
        if (claims.contains(QLatin1String(key)))
            token.claims << qMakePair(QString::fromLatin1(name), words(claims.value(QLatin1String(key))));
    for (const auto &[key, name] : {std::pair{"iat", "Issued"}, {"nbf", "Valid from"}, {"exp", "Valid until"}}) {
        if (!claims.contains(QLatin1String(key)))
            continue;
        const auto seconds = qint64(claims.value(QLatin1String(key)).toDouble());
        QString value = QDateTime::fromSecsSinceEpoch(seconds).toString(Qt::ISODate).replace(QLatin1Char('T'), QLatin1Char(' '))
                        + QStringLiteral(" (%1)").arg(agoText(seconds - now));
        if (qstrcmp(key, "exp") == 0 && seconds <= now)
            value += QStringLiteral(": EXPIRED");
        if (qstrcmp(key, "nbf") == 0 && seconds > now)
            value += QStringLiteral(": NOT VALID YET");
        token.claims << qMakePair(QString::fromLatin1(name), value);
    }
    if (!claims.contains(QStringLiteral("exp")))
        token.claims << qMakePair(QStringLiteral("Valid until"), QStringLiteral("no end given"));
    return token;
}

// A key pasted into one line, its line ends lost or turned into spaces.
static QByteArray keyLines(const QByteArray &key)
{
    static const QRegularExpression form(QStringLiteral("(-----BEGIN [A-Z0-9 ]+-----)(.*?)(-----END [A-Z0-9 ]+-----)"), QRegularExpression::DotMatchesEverythingOption);
    const auto match = form.match(QString::fromUtf8(key));
    if (!match.hasMatch())
        return key;
    static const QRegularExpression space(QStringLiteral("\\s+"));
    const QByteArray body = match.captured(2).remove(space).toLatin1();
    QByteArray lines = match.captured(1).toLatin1() + '\n';
    for (qsizetype at = 0; at < body.size(); at += 64)
        lines += body.mid(at, 64) + '\n';
    return lines + match.captured(3).toLatin1() + '\n';
}

QString checkToken(const Token &token, const QByteArray &givenKey, bool secretIsBase64, bool *good)
{
    *good = false;
    const QString algorithm = token.algorithm.toUpper();
    if (algorithm == QStringLiteral("NONE") || algorithm.isEmpty())
        return QStringLiteral("NOT SIGNED: anyone could have written it.");
    const EVP_MD *digest = algorithm.endsWith(QStringLiteral("256")) ? EVP_sha256()
                           : algorithm.endsWith(QStringLiteral("384")) ? EVP_sha384()
                           : algorithm.endsWith(QStringLiteral("512")) ? EVP_sha512() : nullptr;
    const QByteArray key = keyLines(givenKey);
    const auto bytes = [](const QByteArray &data) { return reinterpret_cast<const unsigned char *>(data.constData()); };
    if (algorithm.startsWith(QStringLiteral("HS")) && digest) {
        if (key.trimmed().startsWith("-----BEGIN"))
            return QStringLiteral("%1 is checked with the shared secret, not with a key file.").arg(token.algorithm);
        const QByteArray secret = secretIsBase64 ? QByteArray::fromBase64(QByteArray(key).replace('-', '+').replace('_', '/')) : key;
        unsigned char out[EVP_MAX_MD_SIZE];
        unsigned int size = 0;
        HMAC(digest, secret.constData(), int(secret.size()), bytes(token.signedPart), size_t(token.signedPart.size()), out, &size);
        *good = int(size) == token.signature.size() && CRYPTO_memcmp(out, token.signature.constData(), size) == 0;
        return *good ? QStringLiteral("The signature is right.") : QStringLiteral("The signature is WRONG: another secret, or the token was changed.");
    }
    using Key = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
    Key pkey(nullptr, EVP_PKEY_free);
    BIO *bio = BIO_new_mem_buf(key.constData(), int(key.size()));
    if (key.contains("BEGIN CERTIFICATE")) {
        if (X509 *certificate = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr)) {
            pkey.reset(X509_get_pubkey(certificate));
            X509_free(certificate);
        }
    } else {
        pkey.reset(PEM_read_bio_PUBKEY(bio, nullptr, nullptr, nullptr));
    }
    BIO_free(bio);
    if (!pkey)
        return QStringLiteral("For %1, paste the issuer's public key or certificate (-----BEGIN …).").arg(token.algorithm);
    const int type = EVP_PKEY_get_base_id(pkey.get());
    const bool ec = algorithm.startsWith(QStringLiteral("ES")), pss = algorithm.startsWith(QStringLiteral("PS"));
    const bool rsa = algorithm.startsWith(QStringLiteral("RS")), ed = algorithm == QStringLiteral("EDDSA");
    if ((ec && type != EVP_PKEY_EC) || ((rsa || pss) && type != EVP_PKEY_RSA) || (ed && type != EVP_PKEY_ED25519 && type != EVP_PKEY_ED448))
        return QStringLiteral("This key is not one for %1.").arg(token.algorithm);
    if (!ed && (!digest || !(ec || pss || rsa)))
        return QStringLiteral("OpsRemote cannot check %1.").arg(token.algorithm);
    QByteArray signature = token.signature;
    if (ec) {
        // The two numbers one after the other; OpenSSL wants them in ASN.1.
        const int half = int(signature.size() / 2);
        ECDSA_SIG *pair = ECDSA_SIG_new();
        ECDSA_SIG_set0(pair, BN_bin2bn(bytes(signature), half, nullptr), BN_bin2bn(bytes(signature) + half, half, nullptr));
        unsigned char *der = nullptr;
        const int size = i2d_ECDSA_SIG(pair, &der);
        signature = QByteArray(reinterpret_cast<char *>(der), qMax(0, size));
        OPENSSL_free(der);
        ECDSA_SIG_free(pair);
    }
    EVP_MD_CTX *context = EVP_MD_CTX_new();
    EVP_PKEY_CTX *options = nullptr;
    bool ok = EVP_DigestVerifyInit(context, &options, ed ? nullptr : digest, nullptr, pkey.get()) == 1;
    if (ok && pss)
        ok = EVP_PKEY_CTX_set_rsa_padding(options, RSA_PKCS1_PSS_PADDING) > 0
             && EVP_PKEY_CTX_set_rsa_pss_saltlen(options, RSA_PSS_SALTLEN_DIGEST) > 0;
    *good = ok && EVP_DigestVerify(context, bytes(signature), size_t(signature.size()), bytes(token.signedPart), size_t(token.signedPart.size())) == 1;
    EVP_MD_CTX_free(context);
    return *good ? QStringLiteral("The signature is right.") : QStringLiteral("The signature is WRONG: another key, or the token was changed.");
}

bool readTime(const QString &text, qint64 *milliseconds, QString *kind)
{
    const QString plain = text.trimmed();
    bool number = false;
    const double value = plain.toDouble(&number);
    if (number) {
        const double size = std::abs(value);
        // By size: seconds reach the year 5138 below 1e11.
        if (size < 1e11) {
            *milliseconds = qint64(std::llround(value * 1000));
            *kind = QStringLiteral("seconds since 1970");
        } else if (size < 1e14) {
            *milliseconds = qint64(value);
            *kind = QStringLiteral("milliseconds since 1970");
        } else if (size < 1e17) {
            *milliseconds = plain.toLongLong() / 1000;
            *kind = QStringLiteral("microseconds since 1970");
        } else if (size < 1e18) {
            *milliseconds = plain.toLongLong() / 10000 - 11644473600000LL;
            *kind = QStringLiteral("a Windows file time");
        } else {
            *milliseconds = plain.toLongLong() / 1000000;
            *kind = QStringLiteral("nanoseconds since 1970");
        }
        return true;
    }
    QDateTime time = QDateTime::fromString(QString(plain).replace(QRegularExpression(QStringLiteral("^(\\d{4}-\\d\\d-\\d\\d) ")), QStringLiteral("\\1T")), Qt::ISODateWithMs);
    *kind = QStringLiteral("ISO 8601");
    if (!time.isValid()) {
        time = QDateTime::fromString(plain, Qt::RFC2822Date);
        *kind = QStringLiteral("a mail's date (RFC 2822)");
    }
    if (!time.isValid() && plain.endsWith(QStringLiteral(" GMT"))) {
        time = QDateTime::fromString(plain.chopped(4) + QStringLiteral(" +0000"), Qt::RFC2822Date);
        *kind = QStringLiteral("a web server's date");
    }
    *milliseconds = time.isValid() ? time.toMSecsSinceEpoch() : 0;
    return time.isValid();
}

Rows timeForms(qint64 milliseconds, const QByteArray &zone, qint64 now)
{
    const auto utc = QDateTime::fromMSecsSinceEpoch(milliseconds, QTimeZone::UTC);
    const QTimeZone other(zone);
    const auto there = other.isValid() ? utc.toTimeZone(other) : utc.toLocalTime();
    const auto locale = QLocale(QLocale::English);
    Rows rows;
    rows << qMakePair(QStringLiteral("Here"), locale.toString(utc.toLocalTime(), QStringLiteral("dddd d MMMM yyyy, HH:mm:ss t")));
    if (other.isValid())
        rows << qMakePair(QString::fromLatin1(zone), locale.toString(there, QStringLiteral("dddd d MMMM yyyy, HH:mm:ss t")));
    rows << qMakePair(QStringLiteral("UTC"), utc.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
    rows << qMakePair(QStringLiteral("Seen from now"), agoText((milliseconds - now) / 1000));
    rows << qMakePair(QStringLiteral("Seconds since 1970"), QString::number(qint64(std::floor(double(milliseconds) / 1000))));
    rows << qMakePair(QStringLiteral("Milliseconds"), QString::number(milliseconds));
    rows << qMakePair(QStringLiteral("ISO 8601"), there.toOffsetFromUtc(there.offsetFromUtc()).toString(Qt::ISODateWithMs));
    rows << qMakePair(QStringLiteral("Mail (RFC 2822)"), locale.toString(there, QStringLiteral("ddd, dd MMM yyyy HH:mm:ss ")) + there.toOffsetFromUtc(there.offsetFromUtc()).toString(QStringLiteral("t")).remove(QStringLiteral("UTC")).remove(QLatin1Char(':')));
    rows << qMakePair(QStringLiteral("Windows file time"), QString::number((milliseconds + 11644473600000LL) * 10000));
    rows << qMakePair(QStringLiteral("Week and day"), QStringLiteral("week %1, day %2 of the year").arg(there.date().weekNumber()).arg(there.date().dayOfYear()));
    return rows;
}

QString cleanHost(const QString &text, QString *problem)
{
    QString host = text.trimmed();
    if (host.startsWith(QLatin1Char('[')) && host.endsWith(QLatin1Char(']')))
        host = host.mid(1, host.size() - 2);
    if (host.isEmpty()) {
        *problem = QStringLiteral("Enter a host name or an IP address.");
        return {};
    }
    QHostAddress address;
    if (address.setAddress(host)) {
        static const QRegularExpression scope(QStringLiteral("^[A-Za-z0-9_.-]*$"));
        if (scope.match(address.scopeId()).hasMatch() && !address.scopeId().startsWith(QLatin1Char('-')))
            return address.toString();
    }
    while (host.endsWith(QLatin1Char('.')))
        host.chop(1);
    static const QRegularExpression name(QStringLiteral("^[A-Za-z0-9_]([A-Za-z0-9_.-]{0,251}[A-Za-z0-9_])?$"));
    const bool plain = name.match(host).hasMatch();
    const QString ace = plain ? host : QString::fromLatin1(QUrl::toAce(host));
    if (!name.match(ace).hasMatch() || ace.contains(QStringLiteral(".."))) {
        *problem = QStringLiteral("\"%1\" is not a host name or an IP address.").arg(text.trimmed());
        return {};
    }
    return ace;
}

bool splitHostPort(const QString &text, quint16 defaultPort, QString *host, quint16 *port, QString *problem)
{
    QString name = text.trimmed();
    *port = defaultPort;
    static const QRegularExpression withPort(QStringLiteral("^(\\[[^\\]]+\\]|[^:]+):(\\d{1,5})$"));
    if (const auto match = withPort.match(name); match.hasMatch()) {
        const int value = match.captured(2).toInt();
        if (value < 1 || value > 65535) {
            *problem = QStringLiteral("%1 is not a port (1 to 65535).").arg(value);
            return false;
        }
        *port = quint16(value);
        name = match.captured(1);
    }
    *host = cleanHost(name, problem);
    return !host->isEmpty();
}

}
