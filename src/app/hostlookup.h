// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QHostInfo>

// Why a name has no address, in one wording: "NAME could not be found: …".
inline QString lookupProblem(const QString &host, const QHostInfo &info)
{
    return QStringLiteral("%1 could not be found: %2")
        .arg(host, info.error() == QHostInfo::HostNotFound || info.error() == QHostInfo::NoError
                       ? QStringLiteral("The name server knows no address for this name.") : info.errorString());
}
