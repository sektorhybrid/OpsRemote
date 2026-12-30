// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// Tables as CSV (csv.h): every cell comes back as it was, and none becomes a
// formula.

#include "csv.h"

#include <cstdio>

namespace {

int failures = 0;

void check(const char *what, const QString &cell, const char *wanted)
{
    const QString got = Csv::text({{cell, QStringLiteral("x")}});
    const bool good = got == QString::fromUtf8(wanted) + QStringLiteral(",x\n");
    std::printf("%s  %s%s\n", good ? "ok  " : "FAIL", what, good ? "" : qPrintable(QStringLiteral(": ") + got));
    failures += good ? 0 : 1;
}

}

int main()
{
    check("plain", QStringLiteral("10.0.0.1"), "10.0.0.1");
    check("empty", {}, "");
    check("comma", QStringLiteral("a,b"), "\"a,b\"");
    check("semicolon", QStringLiteral("a;b"), "\"a;b\"");
    check("quotes", QStringLiteral("say \"hi\""), "\"say \"\"hi\"\"\"");
    check("two lines", QStringLiteral("a\nb"), "\"a\nb\"");
    check("space at the end", QStringLiteral("a "), "\"a \"");
    check("other letters", QStringLiteral("Prüfstand Αθήνα"), "Prüfstand Αθήνα");
    check("formula", QStringLiteral("=1+1"), "'=1+1");
    check("formula with a comma", QStringLiteral("=HYPERLINK(\"http://x\",1)"), "\"'=HYPERLINK(\"\"http://x\"\",1)\"");
    check("formula after a tab", QStringLiteral("\t=1"), "\"'\t=1\"");
    check("formula by +", QStringLiteral("+1+cmd|x"), "'+1+cmd|x");
    check("formula by @", QStringLiteral("@SUM(1)"), "'@SUM(1)");
    check("negative number", QStringLiteral("-12"), "-12");
    check("negative with a unit", QStringLiteral("-3.5 ms"), "-3.5 ms");
    check("percent", QStringLiteral("0 %"), "0 %");
    const bool marked = Csv::file({{QStringLiteral("a")}}) == QByteArray("\xEF\xBB\xBF" "a\n");
    std::printf("%s  a file is marked as UTF-8\n", marked ? "ok  " : "FAIL");
    // A password is written as it is: with a sign before it, it would be another.
    const bool exact = Csv::text({{QStringLiteral("=a"), QStringLiteral("=b,\"c")}}, 1) == QStringLiteral("'=a,\"=b,\"\"c\"\n");
    std::printf("%s  a password that begins like a formula is not changed\n", exact ? "ok  " : "FAIL");
    return failures == 0 && marked && exact ? 0 : 1;
}
