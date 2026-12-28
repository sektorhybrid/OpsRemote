// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

// The first words of TLS and SSH, spoken here: which versions and methods a
// server takes, also the old ones that this computer's own TLS library no
// longer speaks.
namespace Greetings {

// ---- TLS ----
enum TlsVersion : quint16 { Tls10 = 0x0301, Tls11 = 0x0302, Tls12 = 0x0303, Tls13 = 0x0304 };
QString tlsVersionName(quint16 version);
// A ClientHello offering this version only.
QByteArray tlsHello(quint16 version, const QString &serverName);
struct TlsReply
{
    bool complete = false; // enough came to know
    bool accepted = false;
    QString cipher;
    QString reason; // refused: the alert, in words
};
TlsReply readTlsReply(const QByteArray &data, quint16 version);

// What to say before TLS starts on a port that begins in the clear. feed()
// takes what the server sent and returns what to answer.
class StartTls
{
public:
    enum class Protocol { None, Smtp, Imap, Pop3, Ftp, Ldap, PostgreSql, Rdp, Xmpp };
    StartTls(Protocol protocol, const QString &host) : m_protocol(protocol), m_host(host) {}
    QByteArray begin();
    QByteArray feed(const QByteArray &data);
    bool ready() const { return m_ready; }
    QString problem() const { return m_problem; }
    // The server's first line, where it has one.
    QString greeting() const { return m_greeting; }

private:
    Protocol m_protocol;
    QString m_host;
    QByteArray m_buffer;
    int m_step = 0;
    bool m_ready = false;
    QString m_problem;
    QString m_greeting;
};
quint16 startTlsPort(StartTls::Protocol protocol);

// ---- SSH ----
struct SshOffer
{
    bool complete = false;
    QString problem;
    QString version; // "SSH-2.0-OpenSSH_9.9"
    QStringList keyExchange;
    QStringList hostKeys;
    QStringList ciphers;
    QStringList macs;
    QStringList compression;
};
QByteArray sshHello();
SshOffer readSshOffer(const QByteArray &data);
// Asks for the server's key of this kind: our own offer and the first step of
// the key exchange, which the server answers with its key, still in the
// clear. Empty when no exchange it knows is one of ours.
QByteArray sshKeyRequest(const SshOffer &offer, const QString &hostKey);
// All the server sent, from its version on: its key ("ssh-ed25519",
// "SHA256:…", bits); type empty: not there yet, or refused.
struct SshKey
{
    QString type;
    QString fingerprint;
    int bits = 0;
};
SshKey readSshKey(const QByteArray &data);
// Why a method should no longer be used; empty: fine.
QString sshWeakness(const QString &kind, const QString &method);

}
