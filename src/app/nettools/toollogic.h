// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QByteArray>
#include <QHostAddress>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

// What the helper tools of Network Tools work out, without a window or a
// network: subnets, passwords, tokens, encodings, times.
namespace ToolLogic {

using Rows = QList<QPair<QString, QString>>; // name, value

// "10.0.0.5/22", "10.0.0.5 255.255.252.0", "2001:db8::1/48". Empty and
// *problem when it is not one.
Rows subnet(const QString &text, QString *problem);
// The subnets of /prefix in it, at most limit; *total: how many there are.
QStringList splitSubnet(const QString &text, int prefix, int limit, QString *total, QString *problem);

// Signs in passwords. The safe ones need no quotes and no escaping in shells,
// YAML, TOML, .env and INI files, connection strings and web addresses.
inline const QString SafeSigns = QStringLiteral("-_.");
inline const QString ManySigns = QStringLiteral("!#$%&*+-=?@_");
inline const QString AllSigns = QStringLiteral("!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~");

struct PasswordRules
{
    enum class Kind { Password, Words, Pin, Uuid4, Uuid7, Hex };
    Kind kind = Kind::Password;
    int length = 20; // characters, words, digits or bytes
    bool upper = true;
    bool lower = true;
    bool digits = true;
    QString signs = SafeSigns; // none: empty
    bool noLookalikes = true;
    QString separator = QStringLiteral("-"); // between words
};
// From the system's random numbers; empty when no character may be used.
QString password(const PasswordRules &rules, const QStringList &words);
double passwordBits(const PasswordRules &rules, qsizetype words);
QString strengthText(double bits);

enum class Encoding { Base64, Base64Url, Hex, Url, Html, Json };
QByteArray encode(Encoding encoding, const QByteArray &data);
QByteArray decode(Encoding encoding, const QByteArray &text, QString *problem);

struct Token
{
    bool valid = false;
    QString problem;
    QString header;  // JSON, laid out
    QString payload;
    Rows claims;     // the known ones in words, times included
    QString algorithm;
    QByteArray signedPart;
    QByteArray signature;
};
Token readToken(const QString &text, qint64 now);
// key: the secret (HS…) or a public key or certificate in PEM. The result in
// words; *good: the signature is right.
QString checkToken(const Token &token, const QByteArray &key, bool secretIsBase64, bool *good);

// Seconds, milliseconds, microseconds or nanoseconds since 1970, a Windows
// file time, ISO 8601 or the date of a mail; as milliseconds since 1970.
bool readTime(const QString &text, qint64 *milliseconds, QString *kind);
Rows timeForms(qint64 milliseconds, const QByteArray &zone, qint64 now);

// A host name or address as typed: trimmed, names of other alphabets as they
// are written in the DNS; empty and *problem for anything else, so it can
// never be taken for an option or a command.
QString cleanHost(const QString &text, QString *problem);
// "host", "host:port", "[v6]:port", "v6". False with *problem.
bool splitHostPort(const QString &text, quint16 defaultPort, QString *host, quint16 *port, QString *problem);

}
