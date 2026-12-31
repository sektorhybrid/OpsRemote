// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#include "tabletest.h"

#include "endprocess.h"
#include "mainwindow.h"
#include "panelmenu.h"
#include "sftpsync.h"
#include "tablebox.h"

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollBar>
#include <QTableView>
#include <QTabWidget>
#include <QTimer>
#include <QTreeView>

#include <cstdio>

namespace {

void say(const char *what, const QString &text)
{
    std::printf("%s%s\n", what, qPrintable(QString(text).replace(QLatin1Char('\n'), QStringLiteral(" / "))));
    std::fflush(stdout);
}

const QHeaderView *titlesOf(const QAbstractItemView *table)
{
    if (const auto *tree = qobject_cast<const QTreeView *>(table))
        return tree->header();
    const auto *grid = qobject_cast<const QTableView *>(table);
    return grid ? grid->horizontalHeader() : nullptr;
}

const PanelMenu *menuOf(const QAbstractItemView *table)
{
    for (auto *widget : QApplication::allWidgets())
        if (const auto *menu = qobject_cast<const PanelMenu *>(widget); menu && menu->box() == table)
            return menu;
    return nullptr;
}

// Chooses an entry of the menu that was opened last; its entries, or empty.
QString choose(const PanelMenu *handle, const QString &entry)
{
    const auto menus = handle->findChildren<QMenu *>(Qt::FindDirectChildrenOnly);
    if (menus.isEmpty())
        return {};
    auto *menu = menus.constLast();
    QStringList entries;
    QAction *chosen = nullptr;
    for (auto *action : menu->actions()) {
        if (!action->isSeparator())
            entries << action->text();
        if (action->text() == entry && action->isEnabled())
            chosen = action;
    }
    menu->close();
    if (chosen) {
        QElapsedTimer clock;
        clock.start();
        chosen->trigger();
        say("took: ", QStringLiteral("%1: %2 ms").arg(entry).arg(clock.elapsed()));
    }
    return entries.join(QStringLiteral(", "));
}

// After each step of the test: a user's steps do not come all at once, and the
// watch for a window standing still measures one of them (no. 236).
void stepDone(QElapsedTimer &clock, const char *step)
{
    say("took: ", QStringLiteral("%1: %2 ms").arg(QLatin1String(step)).arg(clock.elapsed()));
    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    clock.start();
}

void use(QAbstractItemView *table, TableBox *box)
{
    using TableTest::mouse;
    QElapsedTimer clock;
    clock.start();
    const auto *model = table->model();
    // An empty one to type in: two lines with its own button beside it.
    for (auto *button : box->parentWidget()->findChildren<QPushButton *>())
        while (button->text() == QStringLiteral("Add") && model->rowCount() < 2 && box->mapTo(box->window(), QPoint()).y() < button->mapTo(box->window(), QPoint()).y() && button->isVisible()) {
            const int before = model->rowCount();
            button->click();
            if (model->rowCount() == before)
                break; // it belongs to another table
            // It opened the new line for typing.
            const auto added = table->currentIndex();
            for (int column = 0; column < model->columnCount(); ++column)
                if (auto *editor = qobject_cast<QLineEdit *>(table->indexWidget(added.siblingAtColumn(column))))
                    QMetaObject::invokeMethod(table, "closeEditor", Q_ARG(QWidget *, editor),
                                              Q_ARG(QAbstractItemDelegate::EndEditHint, QAbstractItemDelegate::RevertModelCache));
        }
    QStringList titles;
    for (int column = 0; column < model->columnCount(); ++column)
        titles << model->headerData(column, Qt::Horizontal).toString();
    say("table: ", titles.join(QStringLiteral(" | ")));
    say("lines: ", QString::number(model->rowCount()));
    for (const auto &fault : TableTest::faults(box))
        say("FAULT ", fault);
    stepDone(clock, "looking for faults");
    if (model->rowCount() == 0)
        return;
    auto *view = table->viewport();
    const bool typed = qobject_cast<QTableView *>(table) && table->editTriggers() != QAbstractItemView::NoEditTriggers;
    if (typed) {
        // A double-click in a text cell opens it for typing.
        QModelIndex cell;
        for (int column = 0; column < model->columnCount() && !cell.isValid(); ++column)
            if (const auto one = model->index(0, column); (model->flags(one) & Qt::ItemIsEditable)
                && !one.data(Qt::CheckStateRole).isValid() && !table->indexWidget(one))
                cell = one;
        const QPoint where = table->visualRect(cell).center();
        mouse(view, QEvent::MouseButtonPress, where, Qt::LeftButton, Qt::LeftButton);
        mouse(view, QEvent::MouseButtonRelease, where, Qt::LeftButton, Qt::NoButton);
        mouse(view, QEvent::MouseButtonDblClick, where, Qt::LeftButton, Qt::LeftButton);
        mouse(view, QEvent::MouseButtonRelease, where, Qt::LeftButton, Qt::NoButton);
        auto *editor = table->indexWidget(cell);
        say("typing: ", editor ? QStringLiteral("yes") : QStringLiteral("no"));
        if (editor)
            QMetaObject::invokeMethod(table, "closeEditor", Q_ARG(QWidget *, editor),
                                      Q_ARG(QAbstractItemDelegate::EndEditHint, QAbstractItemDelegate::RevertModelCache));
    }
    const auto *menu = menuOf(table);
    // The right button in a cell with text, then on its column's title, then
    // Ctrl+C with two cells selected.
    QModelIndex cell;
    for (int column = 0; column < model->columnCount() && !cell.isValid(); ++column)
        if (const auto one = model->index(0, column); !one.data().toString().isEmpty() && !table->indexWidget(one))
            cell = one;
    if (menu && cell.isValid() && table->contextMenuPolicy() == Qt::CustomContextMenu && box->window()->windowTitle() != QStringLiteral("SSH Tunnels")) {
        table->clearSelection();
        const QPoint where = table->visualRect(cell).center();
        mouse(view, QEvent::MouseButtonPress, where, Qt::RightButton, Qt::RightButton);
        emit table->customContextMenuRequested(where);
        QApplication::clipboard()->clear();
        const QString entry = box->hasMenus() ? QStringLiteral("Copy Selected") : QStringLiteral("Copy");
        say("right menu: ", choose(menu, entry));
        say("right: ", QApplication::clipboard()->text());
        stepDone(clock, "right menu");
        auto *header = const_cast<QHeaderView *>(titlesOf(table));
        emit header->customContextMenuRequested(QPoint(header->sectionViewportPosition(cell.column()) + 5, 5));
        QApplication::clipboard()->clear();
        say("title menu: ", choose(menu, QStringLiteral("Copy This Column")));
        say("column: ", QApplication::clipboard()->text().left(400));
        stepDone(clock, "title menu");
        if (model->rowCount() > 1) {
            QApplication::clipboard()->clear();
            table->selectionModel()->select(cell.siblingAtRow(1), QItemSelectionModel::Select);
            QKeyEvent key(QEvent::KeyPress, Qt::Key_C, Qt::ControlModifier);
            QApplication::sendEvent(table, &key);
            say("ctrl+c: ", QApplication::clipboard()->text());
            stepDone(clock, "Ctrl+C");
        }
    }
    if (!box->hasMenus() || !menu) {
        say("menus: ", QStringLiteral("none"));
        return;
    }
    const int last = qMin(1, model->rowCount() - 1);
    const QPoint dot = box->linePlace(model->index(last, 0)).center();
    if (auto *strip = box->childAt(dot)) {
        mouse(strip, QEvent::MouseMove, strip->mapFrom(box, dot), Qt::NoButton, Qt::NoButton);
        mouse(strip, QEvent::MouseButtonPress, strip->mapFrom(box, dot), Qt::LeftButton, Qt::LeftButton);
        QApplication::clipboard()->clear();
        say("line menu: ", choose(menu, QStringLiteral("Copy This Line")));
        say("line: ", QApplication::clipboard()->text());
        stepDone(clock, "line menu");
    }
    QApplication::clipboard()->clear();
    const_cast<PanelMenu *>(menu)->click();
    say("table menu: ", choose(menu, QStringLiteral("Copy All")));
    say("all: ", QApplication::clipboard()->text().left(400));
    stepDone(clock, "table menu");
    if (!typed) {
        const QPoint from = table->visualRect(model->index(0, 0)).center();
        const QPoint to = table->visualRect(model->index(last, 1)).center();
        mouse(view, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        for (int step = 1; step <= 10; ++step)
            mouse(view, QEvent::MouseMove, from + (to - from) * step / 10, Qt::NoButton, Qt::LeftButton);
        mouse(view, QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
        say("dragged: ", PanelMenu::text(table, true));
        stepDone(clock, "dragging");
    }
}

// A server with files of its own making, for Sync Folders.
class MadeUpFiles final : public RemoteFileSession
{
public:
    MadeUpFiles(int files, QObject *parent) : RemoteFileSession(parent), m_files(files) {}
    QString fileProtocol() const override { return QStringLiteral("SFTP"); }
    void listDirectory(const QString &) override {}
    void makeDirectory(const QString &) override {}
    void renamePath(const QString &, const QString &) override {}
    void removePaths(const QStringList &) override {}
    int upload(const QStringList &, const QString &, std::optional<SftpConflictResolution>) override { return 0; }
    int download(const QStringList &, const QString &, std::optional<SftpConflictResolution>) override { return 0; }
    void resolveConflict(SftpConflictResolution, bool) override {}
    void cancelTransfers() override {}
    void scanTree(const QString &path) override
    {
        QList<SftpTreeEntry> entries;
        for (int i = 1; i <= m_files; ++i)
            entries.append({QStringLiteral("old-%1.log").arg(i, 5, 10, QLatin1Char('0')), false, quint64(i) * 1000,
                            QDateTime::currentDateTime().addDays(-i)});
        emit treeScanned(path, entries, {});
    }

private:
    int m_files;
};

void openSync(QWidget *over, int files)
{
    const QDir local(QDir::temp().filePath(QStringLiteral("sync-local")));
    local.mkpath(QStringLiteral("site/images"));
    for (const auto *name : {"index.html", "site/style.css", "site/a-page-with-a-rather-long-name-for-a-narrow-column.html", "site/images/logo.png"}) {
        QFile file(local.filePath(QString::fromLatin1(name)));
        if (file.open(QIODevice::WriteOnly))
            file.write(QByteArray(4321, 'x'));
    }
    auto *dialog = new SftpSyncDialog(new MadeUpFiles(files, over), QStringLiteral("/var/www"), over);
    dialog->findChild<QCheckBox *>()->setChecked(true); // delete what is only there
    dialog->findChild<QLineEdit *>()->setText(local.path());
    dialog->show();
    for (auto *button : dialog->findChildren<QPushButton *>())
        if (button->text() == QStringLiteral("Preview"))
            button->click();
}

}

void TableTest::mouse(QWidget *to, QEvent::Type type, const QPoint &where, Qt::MouseButton button,
                      Qt::MouseButtons buttons, Qt::KeyboardModifiers keys)
{
    QMouseEvent event(type, where, to->mapToGlobal(where), button, buttons, keys);
    QApplication::sendEvent(to, &event);
}

QStringList TableTest::faults(const TableBox *box)
{
    QStringList faults;
    const auto *table = box->findChild<QAbstractItemView *>();
    const auto *titles = titlesOf(table);
    if (const auto *bar = table->verticalScrollBar(); bar->isVisible()) {
        const QRect place(bar->mapTo(table, QPoint()), bar->size());
        if (!table->rect().contains(place) || (titles && place.top() < titles->geometry().bottom()))
            faults << QStringLiteral("BAR NOT INSIDE");
    }
    if (table->horizontalScrollBar()->isVisible() || (titles && titles->length() > titles->width()))
        faults << QStringLiteral("COLUMNS DO NOT FIT");
    for (const int column : box->wholeColumns())
        if (titles->sectionSize(column) < table->sizeHintForColumn(column))
            faults << QStringLiteral("COLUMN %1 CUT").arg(column);
        else if (titles->visualIndex(column) < titles->count() - 1
                 && titles->sectionSize(column) > qMax(table->sizeHintForColumn(column), titles->sectionSizeHint(column)))
            faults << QStringLiteral("COLUMN %1 WIDER THAN ITS CONTENT").arg(column);
    if (!box->hasMenus())
        return faults;
    if (table->geometry().intersects(box->menuPlace()) || !box->rect().contains(box->menuPlace()))
        faults << QStringLiteral("MENU OVER THE TABLE");
    const QRect view = table->viewport()->rect();
    for (int row = 0; row < table->model()->rowCount(); ++row) {
        const auto line = table->model()->index(row, 0);
        const QRect place = table->visualRect(line);
        if (place.isEmpty() || !view.contains(view.center().x(), place.center().y()))
            continue;
        const QRect dot = box->linePlace(line);
        const int middle = table->viewport()->mapTo(box, place.center()).y();
        if (dot.isNull() || table->geometry().intersects(dot) || qAbs(dot.center().y() - middle) > 2)
            faults << QStringLiteral("NO DOT BESIDE LINE %1").arg(row);
    }
    return faults;
}

void TableTest::run(MainWindow *window, const QString &what)
{
    QTimer::singleShot(2500, window, [] {
        QWidget *shown = nullptr;
        for (auto *widget : QApplication::allWidgets()) {
            auto *box = qobject_cast<TableBox *>(widget);
            if (!box || !box->isVisible())
                continue;
            shown = box->window();
            use(box->findChild<QAbstractItemView *>(), box);
        }
        if (!shown)
            say("NO TABLE", {});
        if (shown)
            for (const auto *label : shown->findChildren<QLabel *>())
                if (label->isVisible() && label->text().contains(QStringLiteral("Preferences → Tools → Limits")))
                    say("said: ", label->text());
        const auto picture = qEnvironmentVariable("OPSREMOTE_TEST_TABLES_PICTURE");
        QTimer::singleShot(300, qApp, [shown = QPointer(shown), picture] {
            if (shown && !picture.isEmpty())
                say("picture: ", shown->grab().save(picture) ? QStringLiteral("saved") : QStringLiteral("NOT SAVED"));
            say("tables: ", QStringLiteral("done"));
            endProcess(0); // modal windows are open; nothing is to be saved
        });
    });
    const auto name = what.section(QLatin1Char(':'), 0, 0);
    if (name == QStringLiteral("tunnels")) {
        window->showTunnels();
    } else if (name == QStringLiteral("keys")) {
        window->showKeyManager();
    } else if (name == QStringLiteral("run")) {
        window->showRunCommand(nullptr);
    } else if (name == QStringLiteral("kube")) {
        for (auto *action : window->findChildren<QAction *>())
            if (action->text().contains(QStringLiteral("Kubernetes Credentials")))
                return action->trigger();
        say("NO ENTRY for ", what);
    } else if (name == QStringLiteral("sync")) {
        openSync(window, qMax(3, what.section(QLatin1Char(':'), 1).toInt()));
    } else if (name == QStringLiteral("session")) {
        QTimer::singleShot(500, window, [] {
            for (auto *widget : QApplication::allWidgets()) {
                // Its own automation, not the one of Preferences.
                if (auto *mode = qobject_cast<QComboBox *>(widget); mode && mode->findData(QStringLiteral("own")) >= 0)
                    mode->setCurrentIndex(mode->findData(QStringLiteral("own")));
                if (auto *tabs = qobject_cast<QTabWidget *>(widget))
                    for (int i = 0; i < tabs->count(); ++i)
                        if (tabs->isTabVisible(i) && tabs->tabText(i) == QStringLiteral("Automation"))
                            tabs->setCurrentIndex(i);
            }
        });
        QMetaObject::invokeMethod(window, "createSessionOver", Q_ARG(QWidget *, window), Q_ARG(QString, QStringLiteral("SSH")));
    } else {
        window->showPreferences(name);
    }
}
