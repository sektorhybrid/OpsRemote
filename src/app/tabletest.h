// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QEvent>
#include <QString>
#include <QStringList>
#include <QPoint>
#include <QWidget>

class MainWindow;
class TableBox;

// Test help for the tables in a TableBox, all over OpsRemote.
namespace TableTest {

// A mouse event as the user's hand would send it.
void mouse(QWidget *to, QEvent::Type type, const QPoint &where, Qt::MouseButton button, Qt::MouseButtons buttons,
           Qt::KeyboardModifiers keys = Qt::NoModifier);

// What is wrong with how a table on the screen is laid out: a scroll bar
// outside it or over its titles, columns out of sight, a menu over it, a line
// without its dot.
QStringList faults(const TableBox *box);

// OPSREMOTE_TEST_TABLES=what (testhooks.cpp): opens tunnels, keys, kube, run,
// sync[:FILES] (a made-up server with so many), session (a new SSH session's
// Automation) or a Preferences page, uses every table in sight by mouse and
// prints for each "table: titles", its lines, "FAULT …", "dragged: …",
// "line: …", "all: …", "right: …", "column: …" (copied) and "typing: yes|no"; pictures the window to
// OPSREMOTE_TEST_TABLES_PICTURE, then OpsRemote ends.
void run(MainWindow *window, const QString &what);

}
