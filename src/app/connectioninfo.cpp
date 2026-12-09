// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "connectioninfo.h"

QString postQuantumFamily(const QString &keyExchange)
{
    if (keyExchange.startsWith(QStringLiteral("mlkem")))
        return QStringLiteral("ML-KEM");
    if (keyExchange.startsWith(QStringLiteral("sntrup")))
        return QStringLiteral("sntrup761");
    return {};
}

ConnectionInfo sshConnectionInfo(const QString &keyExchange, const QString &cipher,
                                 const QString &mac, const QString &serverVersion,
                                 const QString &hostKeyType, const QString &fingerprint,
                                 const QString &jumpHosts)
{
    ConnectionInfo info;
    const auto family = postQuantumFamily(keyExchange);
    info.security = family.isEmpty() ? ConnectionInfo::Security::Encrypted
                                     : ConnectionInfo::Security::PostQuantum;
    info.summary = family.isEmpty() ? QStringLiteral("Encrypted (classic key exchange)")
                                    : QStringLiteral("Post-quantum key exchange (%1)").arg(family);
    info.details = {{QStringLiteral("Protocol"), QStringLiteral("SSH")}};
    if (!serverVersion.isEmpty())
        info.details.append({QStringLiteral("Server"), serverVersion});
    info.details.append({QStringLiteral("Key exchange"),
                         family.isEmpty() ? keyExchange
                                          : QStringLiteral("%1 (post-quantum)").arg(keyExchange)});
    info.details.append({QStringLiteral("Cipher"), cipher});
    // AEAD ciphers authenticate by themselves; libssh then names "none" or
    // "aead-…".
    info.details.append({QStringLiteral("MAC"), mac.isEmpty() || mac == QStringLiteral("none")
                                                        || mac.startsWith(QStringLiteral("aead"))
                                                    ? QStringLiteral("(part of the cipher)")
                                                    : mac});
    info.details.append({QStringLiteral("Host key"),
                         QStringLiteral("%1 %2").arg(hostKeyType, fingerprint).trimmed()});
    if (!jumpHosts.isEmpty())
        info.details.append({QStringLiteral("Through"), jumpHosts});
    return info;
}

ConnectionInfo localConnectionInfo(const QString &what)
{
    ConnectionInfo info;
    info.security = ConnectionInfo::Security::Local;
    info.summary = QStringLiteral("Local, no network");
    info.details = {{QStringLiteral("Connection"), what}};
    return info;
}

ConnectionInfo programConnectionInfo(const QString &program)
{
    ConnectionInfo info;
    info.security = ConnectionInfo::Security::Local;
    info.summary = QStringLiteral("Through a local program");
    info.details = {{QStringLiteral("Program"), program},
                    {QStringLiteral("Network"), QStringLiteral("Whatever the program uses itself; "
                                                               "OpsRemote cannot see it")}};
    return info;
}

ConnectionInfo moshConnectionInfo()
{
    ConnectionInfo info;
    info.security = ConnectionInfo::Security::Encrypted;
    info.summary = QStringLiteral("Encrypted (Mosh, AES-128-OCB)");
    info.details = {{QStringLiteral("Protocol"), QStringLiteral("Mosh (UDP)")},
                    {QStringLiteral("Cipher"), QStringLiteral("AES-128-OCB")},
                    {QStringLiteral("Log-on"), QStringLiteral("Through the system's ssh program; "
                                                              "its key exchange is not visible here")}};
    return info;
}

ConnectionInfo unencryptedConnectionInfo(const QString &protocol)
{
    ConnectionInfo info;
    info.security = ConnectionInfo::Security::Unencrypted;
    info.summary = QStringLiteral("Not encrypted");
    info.details = {{QStringLiteral("Protocol"), protocol},
                    {QStringLiteral("Encryption"), QStringLiteral("None: what you type, passwords "
                                                                  "included, crosses the network "
                                                                  "readable")}};
    return info;
}
