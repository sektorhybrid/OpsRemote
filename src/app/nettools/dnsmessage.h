// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QByteArray>
#include <QHostAddress>
#include <QList>
#include <QString>
#include <QStringList>

// DNS messages (RFC 1035 and later), written and read here so that a lookup
// goes to the server asked for and shows all it says, which the system's own
// lookup does not.
namespace Dns {

enum Type : quint16 {
    A = 1, NS = 2, CNAME = 5, SOA = 6, PTR = 12, MX = 15, TXT = 16, AAAA = 28, SRV = 33, NAPTR = 35,
    OPT = 41, DS = 43, SSHFP = 44, RRSIG = 46, NSEC = 47, DNSKEY = 48, NSEC3 = 50, TLSA = 52,
    SVCB = 64, HTTPS = 65, ANY = 255, CAA = 257
};

struct Record
{
    QString name;
    quint16 type = 0;
    quint32 ttl = 0;
    QString data;     // as dig writes it
    QString target;   // the name in it (NS, CNAME, MX, PTR, SRV), without the last dot
    int preference = 0; // MX
    QByteArray text;  // TXT: the parts joined
};

struct Message
{
    bool valid = false;
    quint16 id = 0;
    int code = 0;          // 0: no error, 3: the name does not exist
    bool truncated = false;
    bool authoritative = false;
    bool verified = false; // the server says it checked the signatures (AD)
    QList<Record> answers;
    QList<Record> authority;
    QList<Record> additional;
};

// "MX" → 15, "TYPE65" → 65; 0 when unknown.
quint16 typeFromName(const QString &name);
QString typeName(quint16 type);
QString codeText(int code); // "NXDOMAIN: the name does not exist"
// chaos: the CH class (whoami services). Empty when the name cannot be asked for.
QByteArray query(quint16 id, const QString &name, quint16 type, bool recursion = true, bool chaos = false);
Message parse(const QByteArray &data);
// "192.0.2.1" → "1.2.0.192.in-addr.arpa"; IPv6 as well.
QString reverseName(const QHostAddress &address);

}
