// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include "passwordlist.h"

#include <QElapsedTimer>
#include <QPersistentModelIndex>
#include <QSet>
#include <QTimer>
#include <QWidget>

#include <functional>
#include <memory>

class QComboBox;
class QDialog;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;
class StatusLine;

// What the page of the passwords needs from the rest of OpsRemote.
struct PasswordSources
{
    std::function<QList<PasswordPlace>()> places; // the vault first
    std::function<QList<PasswordName>()> known;
    std::function<PasswordName(const QString &key)> describe;
    // The places a new password of this entry goes to.
    std::function<QList<int>(const QString &key)> newPlaces;
    // Asks for the master password, always, or makes a vault where there is
    // none; false when that did not work.
    std::function<bool(QWidget *over)> ask;
    std::function<bool()> vaultExists, vaultOpen;
    // A password was set or removed; saved: whether any is left.
    std::function<void(const QString &key, bool saved)> changed;
};

// Preferences → Security & vault → Passwords: the saved passwords, one line
// for each thing that can have one and below it a line for each place that
// does. Nothing is shown before the master password is given; that holds
// until Preferences close, five minutes without use, or the vault locks.
class PasswordsPanel final : public QWidget
{
    Q_OBJECT

public:
    PasswordsPanel(PasswordSources sources, QWidget *parent);
    ~PasswordsPanel() override;

    bool isOpen() const { return m_list != nullptr; }
    void unlock();
    void lock();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    enum class Action { None = -1, Show, Copy, CopyTo, Change, Delete };
    static constexpr int Actions = 5;
    class Cells;
    struct Target
    {
        QString key;
        int place = -1; // -1: the name's own line
    };

    void updateLocked();
    void load();
    void fill();
    void filter();
    void updateBelow();
    void say(const QString &text, bool problem = false);

    Target targetOf(const QModelIndex &index) const;
    bool offers(const QModelIndex &index, Action action) const;
    bool enabled(const Target &target, Action action) const;
    QString tip(const Target &target, Action action) const;
    QList<int> otherPlaces(const Target &target) const; // where copying would change something
    bool isShown(const Target &target) const;
    Action actionAt(const QModelIndex &index, const QPoint &where) const;
    QRect actionPlace(const QRect &cell, const Target &target, Action action) const;

    void act(const Target &target, Action action, const QPoint &where);
    void copyTo(const Target &target, int place);
    void change(const Target &target);
    void remove(const Target &target);
    void openMenu(const QPoint &where);
    void merge();
    void copyMissing();
    void showAll();
    void exportAll(bool withPasswords);
    // Runs a window of the page. False when it was cancelled, or the page
    // locked meanwhile.
    bool run(QDialog *dialog);
    void applied(const QList<PasswordList::Change> &changes, const QString &title, const QString &done);
    QString nameOf(const QString &key) const;

    PasswordSources m_sources;
    std::unique_ptr<PasswordList> m_list;
    QSet<QString> m_shown; // key and place
    bool m_allShown = false;
    QSet<QString> m_expanded;

    QLineEdit *m_search;
    QComboBox *m_filter;
    QStackedWidget *m_stack;
    QLabel *m_lockedTitle, *m_lockedText;
    QPushButton *m_unlock;
    QTreeWidget *m_tree;
    StatusLine *m_state;
    QPushButton *m_merge, *m_copyMissing, *m_showAll, *m_export;
    QTimer m_watch; // while open: is the vault still, and is anybody here
    QTimer m_said;
    QElapsedTimer m_used;
    QList<QDialog *> m_dialogs;
    QPersistentModelIndex m_hotLine;
    Action m_hot = Action::None, m_pressed = Action::None;
};
