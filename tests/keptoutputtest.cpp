// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// Of a long output the start and the end are kept, in whole lines (no. 188).

#include "keptoutput.h"

#include <QList>

#include <cstdio>

static int failures = 0;

static void check(bool right, const char *what)
{
    if (!right) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

static KeptOutput kept(const QByteArray &all, qsizetype limit, qsizetype piece)
{
    KeptOutput output(limit);
    for (qsizetype at = 0; at < all.size(); at += piece) {
        const auto part = all.mid(at, piece);
        output.append(part.constData(), part.size());
    }
    output.finish();
    return output;
}

int main()
{
    check(kept({}, 100, 7).text().isEmpty() && KeptOutput().isWhole(), "nothing");
    QByteArray exact(100, 'x');
    check(kept(exact, 100, 7).isWhole() && kept(exact, 100, 7).text() == exact, "exactly the limit is whole");

    QByteArray lines;
    for (int i = 1; i <= 5000; ++i)
        lines += "line " + QByteArray::number(i) + '\n';
    for (const int piece : {1, 7, 999, 16384, 100000}) {
        const auto output = kept(lines, 1000, piece);
        const auto parts = output.text().split('\n');
        check(!output.isWhole() && output.text().size() < 1200, "no more than the limit");
        check(output.text().startsWith("line 1\nline 2\n") && output.text().endsWith("\nline 4999\nline 5000\n"), "the start and the end");
        qsizetype note = -1;
        for (qsizetype i = 0; i < parts.size(); ++i)
            if (parts[i].startsWith('['))
                note = i;
        const int before = parts.value(note - 1).mid(5).toInt(), after = parts.value(note + 1).mid(5).toInt();
        check(note > 0 && before > 0 && after - before - 1 == output.linesLeftOut(), "the lines left out are counted");
        check(output.start().endsWith("line " + QByteArray::number(before) + '\n'), "the start alone");
    }
    // One endless line, with letters of two and four bytes.
    for (const QByteArray letter : {QByteArray("\xce\xb1"), QByteArray("\xf0\x9f\x98\x80")})
        for (const int limit : {101, 102, 104, 106, 110}) {
            const auto text = kept("x" + letter.repeated(500), limit, 13).text();
            check(QString::fromUtf8(text).toUtf8() == text && !QString::fromUtf8(text).contains(QChar(0xfffd)), "no letter is cut in two");
        }
    if (failures == 0)
        std::printf("what is kept of a long output: ok\n");
    return failures == 0 ? 0 : 1;
}
