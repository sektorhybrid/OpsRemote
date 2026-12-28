// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "csv.h"

#include <QRegularExpression>

namespace {

QString cell(QString text)
{
    // What a server says must not become a formula in a spreadsheet: one
    // begins with =, +, - or @. Numbers such as "-3.5 ms" stay as they are.
    static const QRegularExpression formula(QStringLiteral("^[\\t\\r]*[=+\\-@]"));
    static const QRegularExpression number(QStringLiteral("^[+-]?\\d+([.,]\\d+)?( ?[A-Za-zµ%]{1,3})?$"));
    if (formula.match(text).hasMatch() && !number.match(text).hasMatch())
        text.prepend(QLatin1Char('\''));
    static const QRegularExpression special(QStringLiteral("[\",;\\t\\r\\n]|^\\s|\\s$"));
    if (!special.match(text).hasMatch())
        return text;
    return QLatin1Char('"') + text.replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QLatin1Char('"');
}

}

QString Csv::text(const QList<QStringList> &rows)
{
    QString all;
    for (const auto &row : rows) {
        QStringList cells;
        for (const auto &one : row)
            cells << cell(one);
        all += cells.join(QLatin1Char(',')) + QLatin1Char('\n');
    }
    return all;
}

QByteArray Csv::file(const QList<QStringList> &rows)
{
    return QByteArrayLiteral("\xEF\xBB\xBF") + text(rows).toUtf8();
}
