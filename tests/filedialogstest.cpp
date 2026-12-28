// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// Choosing files and folders (filedialogs.h): the names proposed, the ending
// added, and the window for folders. With a folder as argument, pictures of
// the windows are kept there.

#include "filedialogs.h"

#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QLineEdit>
#include <QMouseEvent>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeView>

#include <cstdio>
#include <functional>

namespace {

int failures = 0;

void check(const char *what, bool good, const QString &got = {})
{
    std::printf("%s  %s%s\n", good ? "ok  " : "FAIL", what, good ? "" : qPrintable(QStringLiteral(": ") + got));
    failures += good ? 0 : 1;
}

QLineEdit *field(QFileDialog *dialog)
{
    return dialog->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"));
}

// Does this in the next window, then presses its button.
void next(const std::function<void(QFileDialog *)> &act)
{
    QTimer::singleShot(300, qApp, [act] {
        auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        act(dialog);
        QTimer::singleShot(200, dialog, [dialog] {
            static_cast<QDialog *>(dialog)->accept(); // public there
            // Not accepted: nothing chosen.
            QTimer::singleShot(200, dialog, [dialog] { dialog->reject(); });
        });
    });
}

}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    const QString pictures = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString();
    const auto keep = [&](QFileDialog *dialog, const char *name) {
        if (pictures.isEmpty())
            return;
        dialog->resize(640, 380);
        dialog->grab().save(pictures + QLatin1Char('/') + QLatin1StringView(name));
    };
    QTemporaryDir home;
    const QString top = QDir(home.path()).canonicalPath();
    QDir(top).mkpath(QStringLiteral("shared/inside"));
    const QString shared = top + QStringLiteral("/shared");

    const QString when = QStringLiteral("_\\d{4}-\\d\\d-\\d\\d_\\d\\d-\\d\\d-\\d\\d\\.txt$");
    const auto named = [&](const char *what, const QStringList &parts, const QString &wanted) {
        const QString name = FileDialogs::proposedName(parts, QStringLiteral("txt"));
        check(what, QRegularExpression(QLatin1Char('^') + QRegularExpression::escape(wanted) + when).match(name).hasMatch(), name);
    };
    named("name of a tool and a host", {QStringLiteral("ping"), QStringLiteral("server.example.com"), {}}, QStringLiteral("ping_server.example.com"));
    named("name with a network", {QStringLiteral("devices"), QStringLiteral("10.0.0.0/24")}, QStringLiteral("devices_10.0.0.0-24"));
    named("name with an IPv6 address", {QStringLiteral("fd00::1")}, QStringLiteral("fd00-1"));
    named("name that would leave the folder", {QStringLiteral("../../x"), QStringLiteral("a\\b")}, QStringLiteral("x_a-b"));
    named("name in other letters", {QStringLiteral("Διακομιστής 1")}, QStringLiteral("Διακομιστής-1"));

    QString shown, chosen;
    next([&](QFileDialog *dialog) {
        shown = field(dialog)->selectedText();
        dialog->setDirectory(shared); // never a picture of the user's own folder
        keep(dialog, "save.png");
        field(dialog)->setText(QStringLiteral("mine"));
    });
    chosen = FileDialogs::saveFileName(nullptr, QStringLiteral("Save"), QStringLiteral("ping_server.example.com.txt"), QStringLiteral("Text files (*.txt)"));
    check("the name is selected, its ending not", shown == QStringLiteral("ping_server.example.com"), shown);
    check("a name without an ending gets it", chosen == shared + QStringLiteral("/mine.txt"), chosen);
    next([&](QFileDialog *dialog) { shown = dialog->directory().absolutePath(); });
    chosen = FileDialogs::saveFileName(nullptr, QStringLiteral("Save"), QStringLiteral("again.txt"));
    check("the next one starts in the same folder", shown == shared && chosen == shared + QStringLiteral("/again.txt"), chosen);

    bool types = true;
    next([&](QFileDialog *dialog) {
        shown = field(dialog)->text();
        types = dialog->findChild<QWidget *>(QStringLiteral("fileTypeCombo"))->isVisible();
        keep(dialog, "folder.png");
    });
    chosen = FileDialogs::existingDirectory(nullptr, QStringLiteral("Local Folder"), shared);
    check("the folder is filled in", shown == QDir::toNativeSeparators(shared), shown);
    check("no file types for folders", !types);
    check("the folder shown is chosen", chosen == shared, chosen);
    next([&](QFileDialog *dialog) {
        dialog->setDirectory(shared + QStringLiteral("/inside"));
        emit dialog->directoryEntered(shared + QStringLiteral("/inside")); // as by a double-click
    });
    chosen = FileDialogs::existingDirectory(nullptr, QStringLiteral("Local Folder"), shared);
    check("a folder gone into is chosen", chosen == shared + QStringLiteral("/inside"), chosen);
    next([&](QFileDialog *dialog) {
        // A click on it.
        auto *list = dialog->findChild<QTreeView *>(QStringLiteral("treeView"));
        const QPointF at = list->visualRect(list->model()->index(0, 0, list->rootIndex())).center();
        QMouseEvent down(QEvent::MouseButtonPress, at, list->viewport()->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent up(QEvent::MouseButtonRelease, at, list->viewport()->mapToGlobal(at), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        list->setFocus(Qt::MouseFocusReason);
        QApplication::sendEvent(list->viewport(), &down);
        QApplication::sendEvent(list->viewport(), &up);
        shown = field(dialog)->text();
    });
    chosen = FileDialogs::existingDirectory(nullptr, QStringLiteral("Local Folder"), shared);
    check("a folder marked in the list is chosen", chosen == shared + QStringLiteral("/inside"), chosen + QStringLiteral(" field ") + shown);
    next([&](QFileDialog *dialog) { field(dialog)->setText(top); });
    chosen = FileDialogs::existingDirectory(nullptr, QStringLiteral("Local Folder"), shared);
    check("a folder typed is chosen", chosen == top, chosen);
    return failures == 0 ? 0 : 1;
}
