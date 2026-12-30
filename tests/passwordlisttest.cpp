// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// The saved passwords of all places side by side (no. 185): what is listed,
// what Merge and Copy Missing would do, and that nothing is replaced unasked.

#include "passwordlist.h"

#include <cstdio>

static int failures = 0;

static void check(bool right, const char *what)
{
    std::printf("%s: %s\n", right ? "ok  " : "FAIL", what);
    failures += right ? 0 : 1;
}

struct Store
{
    QMap<QString, QString> kept;
    QString broken; // said instead of an answer
};

static PasswordPlace place(const char *name, Store *store)
{
    const auto works = [store](QString *error) {
        if (!store->broken.isEmpty() && error)
            *error = store->broken;
        return store->broken.isEmpty();
    };
    return {QLatin1String(name), QLatin1String(name), false,
            [=](QString *error) { return works(error) ? QStringList(store->kept.keys()) : QStringList(); },
            [=](const QString &key, QString *error) { return works(error) ? store->kept.value(key) : QString(); },
            [=](const QString &key, const QString &password, QString *error) {
                if (!works(error))
                    return false;
                store->kept.insert(key, password);
                return true;
            },
            [=](const QString &key, QString *error) {
                if (!works(error))
                    return false;
                store->kept.remove(key);
                return true;
            }};
}

static QStringList changed(const QList<PasswordList::Change> &changes)
{
    QStringList lines;
    for (const auto &one : changes)
        lines << QStringLiteral("%1 %2>%3").arg(one.key).arg(one.from).arg(one.to);
    lines.sort();
    return lines;
}

int main()
{
    const QList<PasswordName> known{{"same", "b-same", "SSH", "u"}, {"differs", "a-differs", "SSH", "u"}, {"vault", "Only vault", "SSH", "u"},
                                    {"system", "only system", "SSH", "u"}, {"none", "none", "SSH", "u"}};
    const auto describe = [](const QString &key) { return PasswordName{key, QStringLiteral("old ") + key, QStringLiteral("SSH"), {}, true}; };
    Store vault{{{"same", "1"}, {"differs", "2"}, {"vault", "3"}, {"gone", "4"}}, {}}, system{{{"same", "1"}, {"differs", "=22"}, {"system", "5"}}, {}};
    PasswordList list({place("Vault", &vault), place("System", &system)});
    list.load(known, describe);

    QStringList names;
    for (const auto &one : list.entries())
        names << one.what.name;
    check(names == QStringList{"a-differs", "b-same", "none", "only system", "Only vault", "old gone"}, "all names once, without regard to capitals, the deleted last");
    check(list.find("gone") && list.find("gone")->what.deleted && !list.find("none")->what.deleted, "a password without its session is listed as deleted");
    check(list.find("none")->passwords.isEmpty() && list.find("same")->passwords.size() == 2, "none, and in both places");
    check(list.different() == QStringList{"differs"}, "what differs");
    check(changed(list.missing(-1, -1)) == QStringList{"system 1>0", "vault 0>1"}, "missing: not what differs, nothing deleted");
    check(changed(list.missing(0, 1)) == QStringList{"vault 0>1"} && changed(list.missing(1, 0)) == QStringList{"system 1>0"}, "missing, one way");
    check(changed(list.merge("differs", 1)) == QStringList{"differs 1>0"} && vault.kept["differs"] == "2", "merge: planned, nothing written yet");

    QStringList text;
    for (const auto &row : list.rows(false))
        text << row.join('|');
    check(!text.join('\n').contains("=22") && !text.join('\n').contains("|5"), "without passwords: none in it");
    text.clear();
    for (const auto &row : list.rows(true))
        text << row.join('|');
    check(text.join('\n').contains("=22"), "with passwords: as they are");

    QStringList problems;
    check(list.apply(list.merge("differs", 1) + list.missing(-1, -1), &problems) == 3 && problems.isEmpty(), "three copied");
    check(vault.kept["differs"] == "=22" && vault.kept["system"] == "5" && system.kept["vault"] == "3" && !system.kept.contains("gone"), "written where it was wanted");
    check(list.different().isEmpty() && list.missing(-1, -1).isEmpty(), "the places are the same");
    QString error;
    check(list.remove("same", 1, &error) && !system.kept.contains("same") && vault.kept["same"] == "1" && list.find("same")->passwords.size() == 1, "deleted in one place only");

    // A place that cannot be read is no place without passwords.
    system.broken = QStringLiteral("locked");
    list.load(known, describe);
    check(!list.usable(1) && list.problem(1) == "locked" && list.usable(0), "a place that cannot be read says why");
    check(list.missing(-1, -1).isEmpty() && list.different().isEmpty(), "and nothing is copied to it");
    check(!list.set("vault", 1, "x", &error) && error == "locked", "a write that fails is said");
    return failures == 0 ? 0 : 1;
}
