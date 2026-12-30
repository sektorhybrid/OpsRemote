// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

#include <functional>

// The saved passwords of every place that keeps some, side by side: what
// Preferences → Security & vault → Passwords shows and changes. Without any
// window, for the tests.

// Something that keeps passwords, by the keys of the vault. More of them can
// be added; nothing here counts on two.
struct PasswordPlace
{
    QString name;   // "Vault"
    QString inText; // "the vault"
    // Whoever is logged on can read it, without a master password.
    bool open = false;
    std::function<QStringList(QString *error)> keys;
    std::function<QString(const QString &key, QString *error)> read; // null QString: none
    std::function<bool(const QString &key, const QString &password, QString *error)> write;
    std::function<bool(const QString &key, QString *error)> remove;
};

// What a password is for.
struct PasswordName
{
    QString key;
    QString name;
    QString kind;
    QString user;
    bool deleted = false; // its session is no longer there
};

struct PasswordEntry
{
    PasswordName what;
    QMap<int, QString> passwords; // by place, only where there is one

    bool differs() const;
};

class PasswordList final
{
public:
    explicit PasswordList(QList<PasswordPlace> places) : m_places(std::move(places)) {}
    ~PasswordList() { clear(); }
    PasswordList(const PasswordList &) = delete;
    PasswordList &operator=(const PasswordList &) = delete;

    const QList<PasswordPlace> &places() const { return m_places; }
    const QList<PasswordEntry> &entries() const { return m_entries; }
    const PasswordEntry *find(const QString &key) const;

    // known: everything that can have a password. Passwords for anything else
    // are listed too, as deleted; describe says what is known of such a key.
    // A place that cannot be read is left out as a whole: problem() says why.
    void load(const QList<PasswordName> &known, const std::function<PasswordName(const QString &key)> &describe);
    // Wipes the passwords.
    void clear();
    QString problem(int place) const { return m_problems.value(place); }
    bool usable(int place) const { return !m_problems.contains(place); }

    // Each changes one password in one place, and the list with it.
    bool set(const QString &key, int place, const QString &password, QString *error);
    bool remove(const QString &key, int place, QString *error);

    QStringList different() const; // keys, in more than one place and not the same

    // Which password to keep in all the places that have one.
    struct Change
    {
        QString key;
        int from = -1, to = -1;
    };
    QList<Change> merge(const QString &key, int keep) const;
    // Passwords a place does not have, from (-1: any) to (-1: all the others).
    // Never one that would replace another, none that differs among the places
    // (which one would be right?), none of something deleted.
    QList<Change> missing(int from, int to) const;
    // Copies; returns how many. problems: one line for each kind.
    int apply(const QList<Change> &changes, QStringList *problems);

    // For a file: the column names, then a line for each password; what has
    // none has a line too. withPasswords: also the column of the passwords.
    QList<QStringList> rows(bool withPasswords) const;

private:
    PasswordEntry *entry(const QString &key);

    QList<PasswordPlace> m_places;
    QList<PasswordEntry> m_entries;
    QMap<int, QString> m_problems;
};
