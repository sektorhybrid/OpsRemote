// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "passwordlist.h"

#include <QSet>

#include <algorithm>

bool PasswordEntry::differs() const
{
    return std::any_of(passwords.cbegin(), passwords.cend(), [this](const QString &one) { return one != passwords.first(); });
}

const PasswordEntry *PasswordList::find(const QString &key) const
{
    const auto found = std::find_if(m_entries.cbegin(), m_entries.cend(), [&key](const PasswordEntry &one) { return one.what.key == key; });
    return found == m_entries.cend() ? nullptr : &*found;
}

PasswordEntry *PasswordList::entry(const QString &key)
{
    return const_cast<PasswordEntry *>(std::as_const(*this).find(key));
}

void PasswordList::load(const QList<PasswordName> &known, const std::function<PasswordName(const QString &key)> &describe)
{
    clear();
    QSet<QString> keys;
    for (const auto &name : known) {
        if (name.key.isEmpty() || keys.contains(name.key))
            continue;
        keys.insert(name.key);
        m_entries.append({name, {}});
    }
    for (int place = 0; place < m_places.size(); ++place) {
        QString error;
        for (const auto &key : m_places[place].keys(&error)) {
            if (keys.contains(key))
                continue;
            keys.insert(key);
            auto name = describe(key);
            name.key = key;
            m_entries.append({name, {}});
        }
        if (!error.isEmpty())
            m_problems.insert(place, error);
    }
    for (int place = 0; place < m_places.size(); ++place) {
        for (auto &one : m_entries) {
            if (!usable(place))
                break;
            QString error;
            const QString password = m_places[place].read(one.what.key, &error);
            if (!error.isEmpty())
                m_problems.insert(place, error);
            else if (!password.isEmpty())
                one.passwords.insert(place, password);
        }
        // Half of a place would look as if the rest had no password.
        if (!usable(place))
            for (auto &one : m_entries)
                one.passwords.remove(place);
    }
    // What was only in a place that cannot be read, after all.
    m_entries.removeIf([](const PasswordEntry &one) { return one.what.deleted && one.passwords.isEmpty(); });
    std::stable_sort(m_entries.begin(), m_entries.end(), [](const PasswordEntry &a, const PasswordEntry &b) {
        if (a.what.deleted != b.what.deleted)
            return b.what.deleted;
        return a.what.name.toCaseFolded().localeAwareCompare(b.what.name.toCaseFolded()) < 0;
    });
}

void PasswordList::clear()
{
    for (auto &one : m_entries)
        for (auto &password : one.passwords)
            password.fill(QChar(0));
    m_entries.clear();
    m_problems.clear();
}

bool PasswordList::set(const QString &key, int place, const QString &password, QString *error)
{
    auto *one = entry(key);
    if (!one || !m_places[place].write(key, password, error))
        return false;
    one->passwords[place] = password;
    return true;
}

bool PasswordList::remove(const QString &key, int place, QString *error)
{
    auto *one = entry(key);
    if (!one || !m_places[place].remove(key, error))
        return false;
    one->passwords.remove(place);
    if (one->what.deleted && one->passwords.isEmpty())
        m_entries.removeIf([&key](const PasswordEntry &each) { return each.what.key == key; });
    return true;
}

QStringList PasswordList::different() const
{
    QStringList keys;
    for (const auto &one : m_entries)
        if (one.differs())
            keys << one.what.key;
    return keys;
}

QList<PasswordList::Change> PasswordList::merge(const QString &key, int keep) const
{
    QList<Change> changes;
    const auto *one = find(key);
    if (!one || !one->passwords.contains(keep))
        return changes;
    for (auto at = one->passwords.cbegin(); at != one->passwords.cend(); ++at)
        if (at.key() != keep && at.value() != one->passwords.value(keep))
            changes.append({key, keep, at.key()});
    return changes;
}

QList<PasswordList::Change> PasswordList::missing(int from, int to) const
{
    QList<Change> changes;
    for (const auto &one : m_entries) {
        if (one.what.deleted || one.passwords.isEmpty() || one.differs() || (from >= 0 && !one.passwords.contains(from)))
            continue;
        for (int place = 0; place < m_places.size(); ++place)
            if ((to < 0 || to == place) && usable(place) && !one.passwords.contains(place))
                changes.append({one.what.key, from >= 0 ? from : one.passwords.firstKey(), place});
    }
    return changes;
}

int PasswordList::apply(const QList<Change> &changes, QStringList *problems)
{
    int done = 0;
    for (const auto &change : changes) {
        const auto *one = find(change.key);
        if (!one || !one->passwords.contains(change.from))
            continue;
        QString error;
        if (set(change.key, change.to, QString(one->passwords.value(change.from)), &error))
            ++done;
        else if (problems && !problems->contains(error))
            problems->append(error);
    }
    return done;
}

QList<QStringList> PasswordList::rows(bool withPasswords) const
{
    QList<QStringList> rows{{QStringLiteral("Name"), QStringLiteral("Kind"), QStringLiteral("User"), QStringLiteral("Kept in")}};
    if (withPasswords)
        rows.first() << QStringLiteral("Password");
    for (const auto &one : m_entries) {
        const QStringList what{one.what.deleted ? one.what.name + QStringLiteral(" (deleted)") : one.what.name, one.what.kind, one.what.user};
        if (one.passwords.isEmpty())
            rows << what + QStringList(withPasswords ? 2 : 1, QString());
        for (auto at = one.passwords.cbegin(); at != one.passwords.cend(); ++at) {
            rows << what + QStringList{m_places[at.key()].name};
            if (withPasswords)
                rows.last() << at.value();
        }
    }
    return rows;
}
