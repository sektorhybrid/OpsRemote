// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "csv.h"

#include <QRegularExpression>

namespace {

QString cell(QString text, bool exact)
{
    // What a server says must not become a formula in a spreadsheet: one
    // begins with =, +, - or @. Numbers such as "-3.5 ms" stay as they are.
    static const QRegularExpression formula(QStringLiteral("^[\\t\\r]*[=+\\-@]"));
    static const QRegularExpression number(QStringLiteral("^[+-]?\\d+([.,]\\d+)?( ?[A-Za-zµ%]{1,3})?$"));
    if (!exact && formula.match(text).hasMatch() && !number.match(text).hasMatch())
        text.prepend(QLatin1Char('\''));
    static const QRegularExpression special(QStringLiteral("[\",;\\t\\r\\n]|^\\s|\\s$"));
    if (!special.match(text).hasMatch())
        return text;
    return QLatin1Char('"') + text.replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QLatin1Char('"');
}

}

QString Csv::text(const QList<QStringList> &rows, int exact)
{
    QString all;
    for (const auto &row : rows) {
        QStringList cells;
        for (int column = 0; column < row.size(); ++column)
            cells << cell(row[column], column == exact);
        all += cells.join(QLatin1Char(',')) + QLatin1Char('\n');
    }
    return all;
}

QByteArray Csv::file(const QList<QStringList> &rows, int exact)
{
    return QByteArrayLiteral("\xEF\xBB\xBF") + text(rows, exact).toUtf8();
}
