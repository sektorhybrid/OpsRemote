// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QByteArray>
#include <QRegularExpression>
#include <QString>

// Whether an INI file has values QSettings would build objects from
// ("@Variant(…)", "@Rect(…)"), also with the @ written as a number (\x40, \100).
// A made-up one had Qt ask for 137 GB (no. 163, 2026-12-28). For files the user
// opens from elsewhere, before QSettings reads them; none of these needs an @.
inline bool hasCodedValues(const QByteArray &ini)
{
    static const QRegularExpression at(QStringLiteral("=.*(?:@|\\\\x[0-9a-fA-F]*40|\\\\[0-7]*100)"),
                                       QRegularExpression::DotMatchesEverythingOption);
    return at.match(QString::fromLatin1(ini)).hasMatch();
}
