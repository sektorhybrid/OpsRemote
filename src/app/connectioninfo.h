// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QList>
#include <QMetaType>
#include <QString>

#include <utility>

// How a tab's connection is protected, for the tab tooltip, the status bar
// indicator and the Connection Info window (Preferences → Connections →
// Connection info). Filled by each session type once it is connected.
struct ConnectionInfo
{
    enum class Security {
        Unknown,     // not connected yet
        Local,       // local terminal, serial port: no network
        Unencrypted, // Telnet, Rlogin, plain FTP, VNC without TLS…
        Weak,        // standard RDP security (RC4), FTPS encrypting only the log-on
        Encrypted,
        PostQuantum, // SSH with ML-KEM or sntrup761 key exchange
    };
    Security security = Security::Unknown;
    // One line, e.g. "Post-quantum key exchange (ML-KEM)".
    QString summary;
    // Label and value rows for the Connection Info window.
    QList<std::pair<QString, QString>> details;

    bool isKnown() const { return security != Security::Unknown; }
};
Q_DECLARE_METATYPE(ConnectionInfo)

// The short form for the status bar and the full-screen bar: a few words and
// a theme icon's name. ended: the session is over or could not connect.
struct ConnectionLabel
{
    QString text;
    QString icon;
};
ConnectionLabel connectionLabel(const ConnectionInfo &info, bool ended);

// The post-quantum family of an SSH key exchange name ("ML-KEM",
// "sntrup761"), or empty for a classic one.
QString postQuantumFamily(const QString &keyExchange);

// One SSH connection, from what libssh negotiated.
ConnectionInfo sshConnectionInfo(const QString &keyExchange, const QString &cipher,
                                 const QString &mac, const QString &serverVersion,
                                 const QString &hostKeyType, const QString &fingerprint,
                                 const QString &jumpHosts);

// Sessions with nothing negotiated: the summary and one detail row.
ConnectionInfo localConnectionInfo(const QString &what);
// A tab running a program (containers, kubectl…): whatever network it uses
// is its own and not visible here.
ConnectionInfo programConnectionInfo(const QString &program);
// Mosh: AES-128-OCB over UDP, logged in through the system's ssh.
ConnectionInfo moshConnectionInfo();
ConnectionInfo unencryptedConnectionInfo(const QString &protocol);
