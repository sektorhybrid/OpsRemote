// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

// The list at the left of Preferences: which rows show, and which page opens.

#include "settingsnavigation.h"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>

#include <cstdio>

namespace {

int failed = 0;

void check(bool good, const char *what)
{
    std::printf("%s %s\n", good ? "ok  " : "FAIL", what);
    failed += good ? 0 : 1;
}

// The rows that show, the page you are in with a star.
QString shown(const SettingsNavigation &list)
{
    QStringList rows;
    for (int row = 0; row < list.count(); ++row)
        if (!list.item(row)->isHidden())
            rows << list.item(row)->text() + (list.currentRow() == row ? QStringLiteral("*") : QString());
    return rows.join(QLatin1Char(' '));
}

QPoint middle(const SettingsNavigation &list, int row)
{
    return list.visualItemRect(list.item(row)).center();
}

void mouse(SettingsNavigation &list, QEvent::Type type, int row, Qt::MouseButton button = Qt::LeftButton)
{
    const QPoint place = middle(list, row);
    const bool up = type == QEvent::MouseButtonRelease;
    QMouseEvent event(type, place, list.viewport()->mapToGlobal(place), type == QEvent::MouseMove ? Qt::NoButton : button,
                      up ? Qt::MouseButtons() : Qt::MouseButtons(button), {});
    QApplication::sendEvent(list.viewport(), &event);
}

void key(SettingsNavigation &list, int code)
{
    for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
        QKeyEvent event(type, code, {});
        QApplication::sendEvent(&list, &event);
    }
}

void click(SettingsNavigation &list, int row, Qt::MouseButton button = Qt::LeftButton)
{
    mouse(list, QEvent::MouseButtonPress, row, button);
    mouse(list, QEvent::MouseButtonRelease, row, button);
}

}

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    SettingsNavigation list(nullptr);
    // Rows: 0 A, 1 a1, 2 a2, 3 B, 4 b1, 5 b2, 6 b3, 7 C, 8 c1.
    list.addCategory(QStringLiteral("appearance"), QStringLiteral("A"));
    list.addPage(QStringLiteral("appearance-looks"), QStringLiteral("a1"));
    list.addPage(QStringLiteral("appearance-effects"), QStringLiteral("a2"));
    list.addCategory(QStringLiteral("connections"), QStringLiteral("B"));
    list.addPage(QStringLiteral("ssh"), QStringLiteral("b1"));
    list.addPage(QStringLiteral("rdp"), QStringLiteral("b2"));
    list.addPage(QStringLiteral("vnc"), QStringLiteral("b3"));
    list.addCategory(QStringLiteral("about"), QStringLiteral("C"));
    list.addPage(QStringLiteral("components"), QStringLiteral("c1"));
    list.drawIcons();
    QList<int> opened;
    QObject::connect(&list, &SettingsNavigation::pageShown, &list, [&opened](int page) { opened << page; });
    list.resize(200, 400);
    list.show();

    list.showPage(0);
    check(shown(list) == QStringLiteral("A a1* a2 B C"), "the first category is open");
    check(list.item(0)->font().bold() && !list.item(3)->font().bold(), "only the open category is bold");
    click(list, 3);
    check(shown(list) == QStringLiteral("A B b1* b2 b3 C"), "a click opens a category at its first page and closes the other");
    check(opened == QList<int>({0, 2}), "each page is shown once");
    click(list, 5);
    check(shown(list) == QStringLiteral("A B b1 b2* b3 C"), "a click on a page");
    click(list, 3);
    check(list.currentPage() == 2, "a click on the open category leads to its first page");

    // Pressed on a category, let go elsewhere: nothing opens, nothing is chosen.
    mouse(list, QEvent::MouseButtonPress, 7);
    mouse(list, QEvent::MouseMove, 5);
    mouse(list, QEvent::MouseButtonRelease, 5);
    check(shown(list) == QStringLiteral("A B b1* b2 b3 C"), "a drag off a category does nothing");
    click(list, 7, Qt::RightButton);
    check(list.currentPage() == 2, "the right button opens nothing");

    // The arrow keys go through every page, both ways.
    list.showPage(0);
    QList<int> down{list.currentPage()}, up;
    for (int step = 0; step < 6; ++step) {
        key(list, Qt::Key_Down);
        down << list.currentPage();
    }
    check(down == QList<int>({0, 1, 2, 3, 4, 5, 5}), "Down goes through all pages");
    for (int step = 0; step < 6; ++step) {
        key(list, Qt::Key_Up);
        up << list.currentPage();
    }
    check(up == QList<int>({4, 3, 2, 1, 0, 0}), "Up goes back through all pages");

    // Searching: every category with a match is open, with its matches only.
    list.setMatches({false, true, false, true, true, false});
    check(shown(list) == QStringLiteral("A a2* B b2 b3"), "a search opens the categories with a match");
    click(list, 3);
    check(list.currentPage() == 3, "a category leads to its first match");
    list.setMatches({});
    check(shown(list) == QStringLiteral("A B b1 b2* b3 C"), "after the search only your category is open");
    list.setMatches({false, false, false, false, false, false});
    check(shown(list).isEmpty() && list.currentPage() == 3, "no match: an empty list, the page stays");
    list.setMatches({});

    for (int row = 0; row < list.count(); ++row)
        check(!list.item(row)->icon().isNull(), "an icon");
    list.startOver();
    check(list.count() == 0 && list.currentPage() == -1, "started over");
    return failed ? 1 : 0;
}
