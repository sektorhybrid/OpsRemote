// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

// SNMP 1, 2c and 3 (user-based security: MD5 or SHA log-on, AES-128
// encryption), as far as reading goes: Get and GetNext.
namespace Snmp {

enum class Auth { None, Md5, Sha1, Sha224, Sha256, Sha384, Sha512 };

struct Settings
{
    int version = 2; // 1, 2 (2c) or 3
    QByteArray community = "public";
    QByteArray user;
    Auth auth = Auth::None;
    QByteArray authPassword;
    bool encrypt = false; // AES-128
    QByteArray encryptPassword;
};

struct Value
{
    QString oid;
    QString type;
    QString text;
    bool end = false; // nothing there, or past the last one
};

struct Response
{
    bool valid = false;
    int requestId = 0;
    int error = 0; // the error-status
    bool report = false; // SNMP 3: the agent told us about itself, or refused
    QString problem; // a report's meaning
    QList<Value> values;
};

// A conversation with one agent (SNMP 3 needs what it said before).
class Client
{
public:
    explicit Client(Settings settings) : m_settings(std::move(settings)) {}
    // SNMP 3 first asks who the agent is: discovery() until known().
    bool known() const { return m_settings.version != 3 || !m_engine.isEmpty(); }
    QByteArray discovery(int requestId) const;
    // Empty when the OID is not one.
    QByteArray request(int requestId, const QString &oid, bool next);
    // *problem when the answer is not genuine or cannot be read.
    Response parse(const QByteArray &data, QString *problem);

private:
    QByteArray digest(const QByteArray &message) const;

    Settings m_settings;
    QByteArray m_engine;
    int m_boots = 0;
    int m_time = 0;
    QByteArray m_authKey;
    QByteArray m_privacyKey;
};

// "1.3.6.1.2.1.1.1.0" or a name ("sysDescr", "ifTable"); empty: neither.
QString oidFromText(const QString &text);
// "sysDescr.0" for a known OID, else the OID.
QString oidName(const QString &oid);
QString errorText(int status);

}
