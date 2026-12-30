// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "passwordlist.h"

#include <QDialog>
#include <QHash>
#include <QSet>

#include <functional>

class QButtonGroup;
class QComboBox;
class QLabel;
class QListWidget;
class QProgressBar;
class QPushButton;
class QStackedWidget;
class QTreeWidget;
class QVBoxLayout;

// Eight dots, whatever the password's length.
QString hiddenPassword();

// Names whose places have different passwords, one after the other: which
// password to keep. The names are at the left, and nothing changes before the
// last step; what to change is asked for then with changes().
class MergePasswordsDialog final : public QDialog
{
    Q_OBJECT

public:
    // used: the place a connection takes the password from now, or -1.
    MergePasswordsDialog(const PasswordList &list, const std::function<int(const QString &key)> &used, QWidget *parent);
    QList<PasswordList::Change> changes() const;

private:
    static constexpr int Leave = -1;
    void show(int step); // the number of names: what will change
    void showName(const QString &key);
    void showChanges();
    void choose(int place);
    void updateSide();

    const PasswordList &m_list;
    std::function<int(const QString &key)> m_used;
    QStringList m_keys;
    QHash<QString, int> m_choices; // the place to keep, or Leave
    int m_step = 0;

    QLabel *m_progressText;
    QProgressBar *m_progress;
    QListWidget *m_names;
    QStackedWidget *m_steps;
    QLabel *m_name, *m_what, *m_question;
    QVBoxLayout *m_cards;
    QWidget *m_cardArea = nullptr;
    QTreeWidget *m_changes;
    QLabel *m_left;
    QPushButton *m_back, *m_next;
};

// Passwords that some place does not have: from where, to where, and which of
// them. Never replaces one.
class CopyMissingDialog final : public QDialog
{
    Q_OBJECT

public:
    CopyMissingDialog(const PasswordList &list, QWidget *parent);
    QList<PasswordList::Change> changes() const;

private:
    void placesChanged();
    void updateButton();

    const PasswordList &m_list;
    QList<PasswordList::Change> m_missing;
    QComboBox *m_from, *m_to;
    QLabel *m_note, *m_heading, *m_different;
    QTreeWidget *m_table;
    QPushButton *m_copy;
};

// Asks for a new password; one of several lines (a kubeconfig) in a larger box.
class EditPasswordDialog final : public QDialog
{
    Q_OBJECT

public:
    EditPasswordDialog(const QString &title, const QString &question, const QString &text, bool lines, QWidget *parent);
    ~EditPasswordDialog() override;
    QString password() const;

private:
    class QLineEdit *m_line = nullptr;
    class QPlainTextEdit *m_lines = nullptr;
};
