// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Thanos Athanasopoulos

#pragma once

#include <QStringList>

#include <functional>

class MainWindow;
struct Look;

// A change of look is one step (rule 2 of the UI rules, nos. 234, 240): once
// the windows are painted again, nothing in them looks different a moment
// later. Linux without a screen paints only when all is over, so every window
// is painted here at once, as macOS may do by itself.
namespace OneStepTest {
// Changes to the look and waits. ended: called when the change is complete,
// before anything else goes on. Returns what looked different afterwards, a
// line per window; empty: one step. folder: pictures of both moments, for the
// windows that did.
QStringList change(MainWindow *window, const Look &look, int wait, const QString &folder = QString(),
                   const std::function<void()> &ended = nullptr);
}
