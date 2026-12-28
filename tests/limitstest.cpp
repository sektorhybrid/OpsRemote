// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// Which session logs are deleted (sessionlogs.h), and what is kept of the
// input for a server that takes none (growthlimits.h).

#include "growthlimits.h"
#include "sessionlogs.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cstdio>

namespace {

int failures = 0;

void check(const char *what, bool good)
{
    std::printf("%s  %s\n", good ? "ok  " : "FAIL", what);
    failures += good ? 0 : 1;
}

constexpr qint64 Kb = 1024;

void put(const QDir &folder, const QString &name, qint64 size, int minutesOld)
{
    QFile file(folder.filePath(name));
    file.open(QIODevice::WriteOnly);
    file.write(QByteArray(size, 'x'));
    file.flush();
    file.setFileTime(QDateTime::currentDateTime().addSecs(-60 * minutesOld), QFileDevice::FileModificationTime);
}

void logs()
{
    QTemporaryDir temporary;
    const QDir folder(temporary.path());
    const auto fill = [&folder] {
        put(folder, QStringLiteral("2026-01-01_10-00-00_a.log"), 100 * Kb, 9000);
        put(folder, QStringLiteral("2026-01-02_10-00-00_b.log"), 100 * Kb, 8000);
        put(folder, QStringLiteral("2026-01-03_10-00-00_c.log"), 100 * Kb, 7000);
        put(folder, QStringLiteral("2026-01-04_10-00-00_d.log"), 100 * Kb, 1);
        put(folder, QStringLiteral("2025-01-01_10-00-00_film.cast"), 100 * Kb, 9999);
        put(folder, QStringLiteral("my notes.log"), 100 * Kb, 9999);
        put(folder, QStringLiteral("opsremote.log"), 100 * Kb, 9999);
        put(folder, QStringLiteral("2025-01-01.log"), 100 * Kb, 9999);
    };
    const auto there = [&folder](const char *name) { return folder.exists(QString::fromLatin1(name)); };
    fill();
    auto result = SessionLogs::fit(folder.path(), 250 * Kb, {}, false);
    check("only measured: nothing is deleted", result.bytes == 400 * Kb && result.deleted == 0 && folder.entryList(QDir::Files).size() == 8);
    result = SessionLogs::fit(folder.path(), 0, {}, true);
    check("no limit: nothing is deleted", result.deleted == 0 && folder.entryList(QDir::Files).size() == 8);
    result = SessionLogs::fit(folder.path(), 400 * Kb, {}, true);
    check("just at the limit: nothing is deleted", result.deleted == 0);
    result = SessionLogs::fit(folder.path(), 250 * Kb, {}, true);
    check("over it: the two oldest go", result.deleted == 2 && result.freed == 200 * Kb && !there("2026-01-01_10-00-00_a.log") && !there("2026-01-02_10-00-00_b.log") && there("2026-01-03_10-00-00_c.log"));
    check("recordings and files of others stay", there("2025-01-01_10-00-00_film.cast") && there("my notes.log") && there("opsremote.log") && there("2025-01-01.log"));
    fill();
    result = SessionLogs::fit(folder.path(), 1, {folder.absoluteFilePath(QStringLiteral("2026-01-01_10-00-00_a.log"))}, true);
    check("open ones and those just written stay", result.deleted == 2 && there("2026-01-01_10-00-00_a.log") && there("2026-01-04_10-00-00_d.log"));
    check("a folder that is not there", SessionLogs::fit(folder.filePath(QStringLiteral("none")), 1, {}, true).bytes == 0);
    check("a part: a quarter of the limit, 1 to 100 MB, none without a limit",
          SessionLogs::partBytes(200) == 50 * Kb * Kb && SessionLogs::partBytes(1) == Kb * Kb && SessionLogs::partBytes(5000) == 100 * Kb * Kb && SessionLogs::partBytes(0) == 0);
    check("names", QFileInfo(SessionLogs::newPath(QStringLiteral("/x"), QStringLiteral("we/b 1"), QStringLiteral("log"))).fileName().endsWith(QStringLiteral("_we_b_1.log")));
}

struct Event
{
    char type; // m move, k key down, u key up, r new size
    int value;
};

void input()
{
    using WaitingInput::Kind;
    QList<Event> queue;
    const auto add = [&queue](char type, int value) {
        WaitingInput::add(queue, Event{type, value}, type == 'm' ? Kind::Move : type == 'u' ? Kind::Release : type == 'r' ? Kind::Newest : Kind::Press,
                          [](const Event &a, const Event &b) { return a.type == b.type; });
    };
    for (int i = 0; i < 50; ++i)
        add('m', i);
    check("a server that keeps up: every mouse position", queue.size() == 50);
    for (int i = 50; i < 100000; ++i)
        add('m', i);
    check("one that does not: only the newest", queue.size() == 100 && queue.last().value == 99999);
    add('k', 1);
    add('m', 1);
    add('m', 2);
    add('m', 3);
    check("the position a button went down at stays", queue.size() == 103 && queue.at(101).value == 1 && queue.last().value == 3);
    add('r', 1);
    add('k', 2);
    add('r', 2);
    check("only the last new size", std::count_if(queue.cbegin(), queue.cend(), [](const Event &e) { return e.type == 'r'; }) == 1 && queue.last().value == 2);
    for (int i = 0; i < 5000; ++i)
        add('k', i);
    check("full: no more keys go down", queue.size() == 1000);
    add('u', 7);
    check("but one is let go", queue.size() == 1001 && queue.last().type == 'u');
    for (int i = 0; i < 100000; ++i) {
        add('u', i);
        add('m', i);
        add('k', i);
        add('r', i);
    }
    check("never more than twice that", queue.size() <= 2000);
}

}

int main()
{
    logs();
    input();
    check("numbers", Limits::number(1234567) == QStringLiteral("1,234,567"));
    std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
