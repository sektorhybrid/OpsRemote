// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QHostAddress>
#include <QHostInfo>
#include <QTimer>

#include <functional>

// Why a name has no address, in one wording: "NAME could not be found: …".
inline QString lookupProblem(const QString &host, const QHostInfo &info)
{
    return QStringLiteral("%1 could not be found: %2")
        .arg(host, info.error() == QHostInfo::HostNotFound || info.error() == QHostInfo::NoError
                       ? QStringLiteral("The name server knows no address for this name.") : info.errorString());
}

// The addresses of a name, for a connection; the answer always comes later, and
// never once context is gone. An address is its own answer: Qt would first ask
// the name server what it is called, and with one that does not answer (10 s)
// a tool said that the computer itself had not answered.
inline void lookUpAddresses(const QString &host, QObject *context, std::function<void(const QHostInfo &)> answer)
{
    if (const QHostAddress address(host); !address.isNull()) {
        QHostInfo known;
        known.setHostName(host);
        known.setAddresses({address});
        QTimer::singleShot(0, context, [known, answer = std::move(answer)] { answer(known); });
        return;
    }
    QHostInfo::lookupHost(host, context, std::move(answer));
}
